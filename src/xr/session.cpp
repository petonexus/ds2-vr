#include "xr/session.h"

#include "xr/end_watch.h"
#include "xr/frame_submission.h"
#include "xr/projection_layer.h"

namespace xr {
namespace {

// A wait for the runtime's picture is bounded, so a stuck runtime ends VR instead of freezing the game.
constexpr XrDuration kImageWait = 100'000'000;  // 100 ms
constexpr int kImageWaits = 20;
constexpr float kImageShown = .034f;  // seconds that an image may stay on: its own refresh and two that got none
// An overlay waits much less: the eyes' picture is already drawn and waits for it. One that fails tries again later.
constexpr XrDuration kOverlayWait = 10'000'000;  // 10 ms
constexpr int kOverlayWaits = 3;
constexpr std::uint64_t kOverlayRetryMs = 1000;

bool Same(LUID a, LUID b) { return a.LowPart == b.LowPart && a.HighPart == b.HighPart; }

template <typename T, std::size_t N, typename Enumerate>
XrResult Fill(std::array<T, N>& items, std::uint32_t& count, Enumerate enumerate) {
    XrResult result = enumerate(0, &count, nullptr);
    if (XR_FAILED(result)) return result;
    if (count > N) return XR_ERROR_SIZE_INSUFFICIENT;
    return enumerate(count, &count, items.data());
}

// A swapchain of one slice for the overlay, with the images the runtime made for it. Null when it cannot be made.
XrSwapchain MakeOverlaySwapchain(XrSession session, std::int64_t format, std::uint32_t width, std::uint32_t height,
                                 std::vector<ID3D12Resource*>& images) {
    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    info.format = format;
    info.sampleCount = 1;
    info.width = width;
    info.height = height;
    info.faceCount = 1;
    info.arraySize = 1;
    info.mipCount = 1;
    XrSwapchain swapchain = XR_NULL_HANDLE;
    if (XR_FAILED(xrCreateSwapchain(session, &info, &swapchain))) return XR_NULL_HANDLE;
    std::uint32_t count = 0;
    if (XR_SUCCEEDED(xrEnumerateSwapchainImages(swapchain, 0, &count, nullptr)) && count > 0) {
        std::vector<XrSwapchainImageD3D12KHR> found(count, {XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
        if (XR_SUCCEEDED(xrEnumerateSwapchainImages(swapchain, count, &count,
                                                    reinterpret_cast<XrSwapchainImageBaseHeader*>(found.data())))) {
            for (const XrSwapchainImageD3D12KHR& image : found) images.push_back(image.texture);
            return swapchain;
        }
    }
    xrDestroySwapchain(swapchain);
    return XR_NULL_HANDLE;
}

core::FrameStep StepOf(FrameAction action) {
    using core::FrameStep;
    switch (action) {
    case FrameAction::WaitFrame: return FrameStep::WaitFrame;
    case FrameAction::BeginFrame: return FrameStep::BeginFrame;
    case FrameAction::AcquireImage: return FrameStep::AcquireImage;
    case FrameAction::WaitImage: return FrameStep::WaitImage;
    case FrameAction::LocateViews: return FrameStep::LocateViews;
    case FrameAction::RenderStereo: return FrameStep::Draw;
    case FrameAction::ReleaseImage: return FrameStep::ReleaseImage;
    case FrameAction::EndFrameWithProjection:
    case FrameAction::EndFrameWithoutLayers: return FrameStep::EndFrame;
    case FrameAction::Terminate: break;
    }
    return FrameStep::Between;
}

}  // namespace

std::unique_ptr<Session> Session::Open(const Runtime& runtime, ID3D12Device* device, ID3D12CommandQueue* queue,
                                       std::string& error, std::uint32_t eye_width, std::uint32_t eye_height, bool border,
                                       float density) {
    if (!Same(runtime.adapter(), {}) && !Same(runtime.adapter(), device->GetAdapterLuid())) {
        error = "the headset is connected to another graphics card";
        return nullptr;
    }
    std::unique_ptr<Session> self(new Session);
    self->instance_ = runtime.instance();
    self->clock_ = runtime.clock();
    const auto failed = [&](const char* call, XrResult result) {
        if (XR_SUCCEEDED(result)) return false;
        error = Describe(call, result);
        return true;
    };

    XrGraphicsBindingD3D12KHR binding{XR_TYPE_GRAPHICS_BINDING_D3D12_KHR};
    binding.device = device;
    binding.queue = queue;
    XrSessionCreateInfo create{XR_TYPE_SESSION_CREATE_INFO};
    create.next = &binding;
    create.systemId = runtime.system();
    if (failed("xrCreateSession", xrCreateSession(runtime.instance(), &create, &self->session_))) return nullptr;

    SessionCapability offer;
    if (failed("xrEnumerateReferenceSpaces",
               Fill(offer.reference_spaces, offer.reference_space_count,
                    [&](std::uint32_t capacity, std::uint32_t* count, XrReferenceSpaceType* types) {
                        return xrEnumerateReferenceSpaces(self->session_, capacity, count, types);
                    })) ||
        failed("xrEnumerateSwapchainFormats",
               Fill(offer.swapchain_formats, offer.swapchain_format_count,
                    [&](std::uint32_t capacity, std::uint32_t* count, std::int64_t* formats) {
                        return xrEnumerateSwapchainFormats(self->session_, capacity, count, formats);
                    }))) {
        return nullptr;
    }
    const XrSystemGraphicsProperties& limits = runtime.properties().graphicsProperties;
    self->plan_ = BuildSessionPlan(runtime.views(), offer, limits.maxSwapchainImageWidth, limits.maxSwapchainImageHeight,
                                   eye_width, eye_height);
    if (self->plan_.status != SessionPlanStatus::Complete) {
        error = std::string("the headset's offer cannot be used: ") + SessionPlanStatusName(self->plan_.status);
        return nullptr;
    }

    if (auto& plan = self->plan_; border) {
        const auto x = plan.eye_width / 4, y = plan.eye_height / 16;
        const auto fits = [&](std::uint32_t width, std::uint32_t height) { return plan.eye_width + 2 * x <= width && plan.eye_height + 2 * y <= height; };
        const auto& eyes = runtime.views().views;
        if (fits(limits.maxSwapchainImageWidth, limits.maxSwapchainImageHeight) && fits(eyes[0].maxImageRectWidth, eyes[0].maxImageRectHeight) &&
            fits(eyes[1].maxImageRectWidth, eyes[1].maxImageRectHeight)) plan.border_x = x, plan.border_y = y;
    }

    if (auto& plan = self->plan_; density > 1) {
        const auto& eyes = runtime.views().views;
        const auto wide = static_cast<float>(ImageWidth(plan)), high = static_cast<float>(ImageHeight(plan));
        const auto most_wide = static_cast<float>(std::min({limits.maxSwapchainImageWidth, eyes[0].maxImageRectWidth, eyes[1].maxImageRectWidth})),
                   most_high = static_cast<float>(std::min({limits.maxSwapchainImageHeight, eyes[0].maxImageRectHeight, eyes[1].maxImageRectHeight}));
        const float grown = std::min({density, most_wide / wide, most_high / high});
        if (grown > 1) plan.image_width = static_cast<std::uint32_t>(wide * grown), plan.image_height = static_cast<std::uint32_t>(high * grown);
    }

    XrReferenceSpaceCreateInfo space{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    space.referenceSpaceType = self->plan_.base_space;
    space.poseInReferenceSpace.orientation.w = 1;
    if (failed("xrCreateReferenceSpace", xrCreateReferenceSpace(self->session_, &space, &self->space_)) ||
        failed("xrCreateReferenceSpace", xrCreateReferenceSpace(self->session_, &space, &self->twin_))) return nullptr;

    XrSwapchainCreateInfo swapchain{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    swapchain.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
    swapchain.format = self->plan_.color_format;
    swapchain.sampleCount = self->plan_.sample_count;
    swapchain.width = ImageWidth(self->plan_);
    swapchain.height = ImageHeight(self->plan_);
    swapchain.faceCount = 1;
    swapchain.arraySize = self->plan_.array_size;
    swapchain.mipCount = 1;
    auto made = xrCreateSwapchain(self->session_, &swapchain, &self->swapchain_);
    if (XR_FAILED(made) && self->plan_.image_width) {  // nor for more pixels than the picture has
        self->plan_.image_width = self->plan_.image_height = 0;
        swapchain.width = ImageWidth(self->plan_);
        swapchain.height = ImageHeight(self->plan_);
        made = xrCreateSwapchain(self->session_, &swapchain, &self->swapchain_);
    }
    if (XR_FAILED(made) && swapchain.width != self->plan_.eye_width) {  // the headset has no room for a border: go without one
        self->plan_.border_x = self->plan_.border_y = 0;
        swapchain.width = self->plan_.eye_width;
        swapchain.height = self->plan_.eye_height;
        made = xrCreateSwapchain(self->session_, &swapchain, &self->swapchain_);
    }
    if (failed("xrCreateSwapchain", made)) return nullptr;

    std::uint32_t count = 0;
    if (failed("xrEnumerateSwapchainImages", xrEnumerateSwapchainImages(self->swapchain_, 0, &count, nullptr))) {
        return nullptr;
    }
    std::vector<XrSwapchainImageD3D12KHR> images(count, {XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
    if (failed("xrEnumerateSwapchainImages",
               xrEnumerateSwapchainImages(self->swapchain_, count, &count,
                                          reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data())))) {
        return nullptr;
    }
    for (const XrSwapchainImageD3D12KHR& image : images) self->images_.push_back(image.texture);
    return self;
}

Session::~Session() {
    for (const OverlaySwapchain& place : overlay_swapchains_) {
        if (place.handle != XR_NULL_HANDLE) xrDestroySwapchain(place.handle);
    }
    if (under_swapchain_.handle != XR_NULL_HANDLE) xrDestroySwapchain(under_swapchain_.handle);
    if (speck_swapchain_.handle != XR_NULL_HANDLE) xrDestroySwapchain(speck_swapchain_.handle);
    if (swapchain_ != XR_NULL_HANDLE) xrDestroySwapchain(swapchain_);
    for (const auto space : {twin_, space_}) if (space != XR_NULL_HANDLE) xrDestroySpace(space);
    if (session_ != XR_NULL_HANDLE) xrDestroySession(session_);
}

bool Session::Poll(std::string& error) {
    error.clear();
    for (;;) {
        if (state_.terminal) {
            if (state_.loss_pending) error = "the runtime is closing the connection to the headset";
            return false;
        }
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        const XrResult polled = xrPollEvent(instance_, &event);
        if (polled == XR_EVENT_UNAVAILABLE) return true;
        if (XR_FAILED(polled)) {
            error = Describe("xrPollEvent", polled);
            return false;
        }
        if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            const auto& change = reinterpret_cast<const XrEventDataReferenceSpaceChangePending&>(event);
            if (change.session == session_ && change.referenceSpaceType == plan_.base_space) {
                reference_changes_.push_back(change.changeTime);
            }
            continue;
        }
        if (event.type == XR_TYPE_EVENT_DATA_EVENTS_LOST) {
            ++view_epoch_;
            ++reference_epoch_;  // the lost event could have moved the reference space
        }
        if (event.type != XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) continue;
        const auto& change = reinterpret_cast<const XrEventDataSessionStateChanged&>(event);
        if (change.session != session_) continue;

        SessionStateDecision decision = ObserveSessionState(state_, change.state, change.time);
        if (decision.status != SessionStatePolicyStatus::Complete) {
            error = std::string("unexpected session state: ") + SessionStatePolicyStatusName(decision.status);
            return false;
        }
        if (state_.state == XR_SESSION_STATE_FOCUSED && change.state != XR_SESSION_STATE_FOCUSED) ++view_epoch_;
        state_ = decision.policy;
        XrResult result = XR_SUCCESS;
        if (decision.action == SessionStateAction::BeginPrimaryStereo) {
            XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
            begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            result = xrBeginSession(session_, &begin);
            cycle_ = {};
        } else if (decision.action == SessionStateAction::EndSession) {
            result = xrEndSession(session_);
        } else {
            continue;
        }
        state_ = CompleteSessionStateAction(state_, decision.action, result).policy;
        if (XR_FAILED(result)) {
            error = Describe(SessionStateActionName(decision.action), result);
            return false;
        }
        // We asked to leave and the session has stopped. Do not wait for the runtime to say so: one that offers the
        // session again would keep us in VR.
        if (exit_requested_ && !state_.session_running) return false;
    }
}

bool Session::RunFrame(const DrawStereo& draw, std::string& error, const DrawnEyes* drawn, bool again,
                       std::span<const Overlay> overlays, const std::function<bool()>& try_newer, FrameObservation* observed) {
    return Run(draw, nullptr, drawn, overlays, error, again, try_newer, observed);
}

bool Session::RunQuadFrame(const DrawStereo& draw, const QuadPlane& plane, std::string& error,
                           std::span<const Overlay> overlays, bool again, FrameObservation* observed, bool each) {
    return Run(draw, &plane, nullptr, overlays, error, again, {}, observed, each);
}

std::size_t Session::DrawOverlays(std::span<const Overlay> overlays, std::array<OverlayLayer, MaximumOverlays>& shown) {
    const auto ready = DrawOverlayStack(overlays.size(), [&](std::size_t i) {
        return DrawOverlayImage(overlays[i], overlay_swapchains_[i]);
    });
    return ListOverlays(overlays, ready, [&](std::size_t i) { return overlay_swapchains_[i].handle; }, [&](const Overlay& speck) {
        return DrawOverlayImage(speck, speck_swapchain_) ? speck_swapchain_.handle : XR_NULL_HANDLE;
    }, shown);
}

bool Session::DrawOverlayImage(const Overlay& overlay, OverlaySwapchain& place) {
    if (!overlay.draw || !IsValidOverlay(overlay.plane, overlay.width, overlay.height)) return false;
    const auto [width, height] = overlay.Image();
    if (width < overlay.width || height < overlay.height) return false;
    const bool same_size = width == place.width && height == place.height;
    // Creation can fail for just one size. With no swapchain there is nothing in flight, so a different
    // backing may be tried immediately. After acquire/wait/release failures keep the full GPU cooldown.
    if ((same_size || place.handle != XR_NULL_HANDLE) && GetTickCount64() < place.retry_at) return false;
    // A busy command queue is temporary. Do not acquire an image, discard a released one or start the failure cooldown.
    const auto action = overlay.Next(same_size && !place.images.empty(), place.released);
    if (action == OverlayAction::Reuse) return true;
    if (action == OverlayAction::Skip) return false;
    if (!same_size || place.images.empty()) {
        place.released = {};
        if (place.handle != XR_NULL_HANDLE) xrDestroySwapchain(place.handle);
        place.images.clear();
        place.retry_at = 0;
        place.width = width;
        place.height = height;
        place.handle = MakeOverlaySwapchain(session_, plan_.color_format, width, height, place.images);
    }
    // A step that fails rests the overlay for a while, and then it starts again with a new swapchain, since the old one may
    // hold an image it can no longer give back. By then the GPU is long done with it.
    const auto fail = [&] {
        place.images.clear();
        place.retry_at = GetTickCount64() + kOverlayRetryMs;
        return false;
    };
    if (place.images.empty()) return fail();
    // Any unsuccessful acquire, draw or release invalidates the previous content.
    place.released = {};

    XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    std::uint32_t index = 0;
    if (XR_FAILED(xrAcquireSwapchainImage(place.handle, &acquire, &index)) || index >= place.images.size()) return fail();
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = kOverlayWait;
    XrResult waited = XR_TIMEOUT_EXPIRED;
    for (int tries = 0; tries < kOverlayWaits && waited == XR_TIMEOUT_EXPIRED; ++tries) {
        waited = xrWaitSwapchainImage(place.handle, &wait);
    }
    if (waited != XR_SUCCESS) return fail();

    const bool drawn = overlay.draw(place.images[index]);
    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    if (XR_FAILED(xrReleaseSwapchainImage(place.handle, &release))) return fail();
    if (drawn) place.released = overlay.pixels;
    return drawn;
}

bool Session::Run(const DrawStereo& draw, const QuadPlane* plane, const DrawnEyes* drawn, std::span<const Overlay> overlays,
                  std::string& error, bool again, const std::function<bool()>& try_newer, FrameObservation* observed, bool each) {
    const auto stamp = [](std::int64_t& tick) {
        LARGE_INTEGER now{};
        if (QueryPerformanceCounter(&now)) tick = now.QuadPart;
    };
    if (cycle_.phase == FramePhase::ReadyToWait) cycle_.reuse_image = again;
    std::array<XrView, 2> views{{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}};
    ProjectionLayerStorage layer;
    std::array<OverlayLayer, MaximumOverlays> overlaid{};
    std::size_t overlays_drawn = 0;
    std::optional<OverlayLayer> behind;
    XrViewStateFlags view_flags = 0;
    std::uint64_t view_tick = 0;
    int waits = 0;
    for (;;) {
        FramePolicyDecision decision;
        const char* call = "";
        bool last = false;
        const auto action = NextFrameAction(cycle_);
        std::int64_t now = 0;
        stamp(now);
        steps_.Enter(StepOf(action), now);
        switch (action) {
        case FrameAction::WaitFrame: {
            call = "xrWaitFrame";
            XrFrameWaitInfo info{XR_TYPE_FRAME_WAIT_INFO};
            XrFrameState frame{XR_TYPE_FRAME_STATE};
            if (observed) stamp(observed->wait_in);
            const XrResult result = xrWaitFrame(session_, &info, &frame);
            if (observed) {
                stamp(observed->wait_out);
                observed->wait_result = result;
            }
            decision = ObserveWaitFrame(cycle_, result, frame, static_cast<std::uint32_t>(images_.size()));
            auto& ready = decision.policy;
            const bool late = ready.phase == FramePhase::ReadyToBegin && ready.should_render &&
                              ready.has_released_image && try_newer;
            if (observed) observed->late_selection = late;
            if (late && try_newer()) ready.reuse_image = false;
            break;
        }
        case FrameAction::BeginFrame: {
            call = "xrBeginFrame";
            XrFrameBeginInfo info{XR_TYPE_FRAME_BEGIN_INFO};
            const XrResult result = xrBeginFrame(session_, &info);
            if (observed) observed->begin_result = result;
            decision = ObserveBeginFrame(cycle_, result);
            break;
        }
        case FrameAction::AcquireImage: {
            call = "xrAcquireSwapchainImage";
            XrSwapchainImageAcquireInfo info{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            std::uint32_t index = 0;
            const XrResult result = xrAcquireSwapchainImage(swapchain_, &info, &index);
            decision = ObserveAcquireImage(cycle_, result, index);
            break;
        }
        case FrameAction::WaitImage: {
            call = "xrWaitSwapchainImage";
            XrSwapchainImageWaitInfo info{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            info.timeout = kImageWait;
            decision = ObserveWaitImage(cycle_, xrWaitSwapchainImage(swapchain_, &info));
            if (decision.status == FramePolicyStatus::RetryImageWait && ++waits == kImageWaits) {
                error = "the runtime did not hand over a picture to draw on";
                return false;
            }
            break;
        }
        case FrameAction::LocateViews: {
            call = "xrLocateViews";
            XrViewLocateInfo info{XR_TYPE_VIEW_LOCATE_INFO};
            info.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            info.displayTime = cycle_.display_time;
            info.space = space_;
            XrViewState located{XR_TYPE_VIEW_STATE};
            std::uint32_t count = 0;
            view_tick = GetTickCount64();
            ++view_serial_;
            const XrResult result = xrLocateViews(session_, &info, &located, 2, &count, views.data());
            view_flags = located.viewStateFlags;
            decision = ObserveLocateViews(cycle_, result, view_flags, count);
            if (decision.status != FramePolicyStatus::Complete) ++view_epoch_;
            break;
        }
        case FrameAction::RenderStereo: {
            if (std::erase_if(reference_changes_, [&](XrTime time) { return time <= cycle_.display_time; })) {
                ++view_epoch_;
                ++reference_epoch_;
            }
            auto shown = views;
            for (std::size_t eye = 0; drawn && eye < shown.size(); ++eye) {
                shown[eye].fov = drawn->Shown()[eye];
                if (drawn->poses) shown[eye].pose = (*drawn->poses)[eye];
            }
            lead_.Follow(views, cycle_.display_time, view_epoch_, (view_flags & XR_VIEW_STATE_ORIENTATION_TRACKED_BIT) != 0);
            auto border = NeededBorder(shown, views, lead_.Eyes(views, kImageShown), lead_.speed(), plan_.eye_width, plan_.eye_height,
                                       plan_.border_x, plan_.border_y);
            if (cycle_.reusing) shown_border_.Stay(border);
            else border = shown_border_.Draw(border, {plan_.border_x, plan_.border_y, plan_.border_x, plan_.border_y});
            for (auto& view : shown) view.fov = WithBorder(view.fov, plan_.eye_width, plan_.eye_height, plan_.border_x, plan_.border_y);
            const auto ahead = looks_ahead_ ? std::optional(lead_.Eyes(views, ahead_by_)) : std::nullopt;
            const bool rendered =
                (plane || BuildStereoProjectionLayer(space_, swapchain_, ImageWidth(plan_), ImageHeight(plan_), shown, &layer) ==
                    ProjectionLayerStatus::Success) &&
                draw({cycle_.reusing ? nullptr : images_[cycle_.image_index], views, cycle_.display_time, view_flags, view_tick,
                      view_epoch_, view_serial_, reference_epoch_, ahead, border});
            std::optional<core::Pose> turn;
            if (rendered && drawn && drawn->projection_turn) {
                for (std::size_t eye = 0; eye < shown.size(); ++eye)
                    shown[eye].pose.orientation = (*drawn->projection_turn)[eye];
                if (IsPlaced(shown[0].pose) && IsPlaced(shown[1].pose)) {
                    for (std::size_t eye = 0; eye < shown.size(); ++eye)
                        layer.views[eye].pose.orientation = shown[eye].pose.orientation;
                    if (drawn->poses) turn = TurnBetweenEyes(*drawn->poses, shown[0].pose.orientation);
                }
            }
            for (std::size_t eye = 0; rendered && drawn && drawn->projection_place && eye < shown.size(); ++eye)
                layer.views[eye].pose.position = (*drawn->projection_place)[eye];
            // After the eyes, so that what goes wrong here costs the overlay of this frame and nothing else.
            if (rendered) overlays_drawn = DrawOverlays(overlays, overlaid);
            use_twin_ = !use_twin_;
            KeepAsSent({overlaid.data(), overlays_drawn}, use_twin_ ? twin_ : space_, turn);
            if (const auto* under = rendered && drawn ? drawn->under : nullptr; under && DrawOverlayImage(*under, under_swapchain_)) {
                behind = {under_swapchain_.handle, under->plane, under->width, under->height};
                if (under->shown) under->shown();
            }
            decision = CompleteStereoRender(cycle_, rendered);
            break;
        }
        case FrameAction::ReleaseImage: {
            call = "xrReleaseSwapchainImage";
            XrSwapchainImageReleaseInfo info{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            decision = ObserveReleaseImage(cycle_, xrReleaseSwapchainImage(swapchain_, &info));
            break;
        }
        case FrameAction::EndFrameWithProjection:
        case FrameAction::EndFrameWithoutLayers: {
            call = "xrEndFrame";
            last = true;
            FrameSubmissionStorage submission;
            XrCompositionLayerQuad quad{};
            const auto status = plane ? BuildQuadSubmission(plan_, cycle_, space_, swapchain_, *plane, quad, submission,
                                                            {overlaid.data(), overlays_drawn}, each)
                                      : BuildFrameSubmission(plan_, cycle_, &layer, &submission, {overlaid.data(), overlays_drawn},
                                                             behind ? &*behind : nullptr);
            if (status != FrameSubmissionStatus::Success) {
                error = std::string("the frame cannot be shown: ") + FrameSubmissionStatusName(status);
                return false;
            }
            if (observed) stamp(observed->end_in);
            auto* const watch = EndWatch::current;
            if (watch) watch->Begin();
            const XrResult result = xrEndFrame(session_, &submission.end_info);
            if (watch) watch->End();
            if (observed) {
                stamp(observed->end_out);
                observed->end_result = result;
            }
            decision = ObserveEndFrame(cycle_, result);
            break;
        }
        case FrameAction::Terminate:
            error = "the session already broke";
            return false;
        }

        cycle_ = decision.policy;
        if (cycle_.phase == FramePhase::Terminal) {
            error = std::string(call) + ": " + FramePolicyStatusName(decision.status) + " (" +
                    Describe(call, decision.xr_result) + ")";
            return false;
        }
        if (last) {
            stamp(now);
            steps_.Enter(core::FrameStep::Between, now);
            return true;
        }
    }
}

void Session::RequestExit() {
    exit_requested_ = true;
    xrRequestExitSession(session_);
}

}  // namespace xr
