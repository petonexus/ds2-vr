#include "xr/gap_head.h"
#include "xr/body_feed.h"
#include "core/body_request.h"

namespace xr {

std::optional<StereoFrame> HeadQuery::Read(XrTime last, std::uint64_t epoch, std::uint64_t& serial) const {
    LARGE_INTEGER now{};
    XrTime time = 0;
    if (!convert || !locate || !QueryPerformanceCounter(&now) || convert(instance, &now, &time) != XR_SUCCESS ||
        time <= last) return {};
    XrViewLocateInfo info{XR_TYPE_VIEW_LOCATE_INFO};
    info.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    info.displayTime = time;
    info.space = space;
    XrViewState state{XR_TYPE_VIEW_STATE};
    std::uint32_t count = 0;
    StereoFrame frame{nullptr, {{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}}, time};
    frame.view_tick = GetTickCount64();
    if (locate(session, &info, &state, 2, &count, frame.views.data()) != XR_SUCCESS || count != 2) return {};
    frame.view_flags = state.viewStateFlags;
    if (!Tracked(frame, true)) return {};
    frame.view_epoch = epoch;
    frame.view_serial = ++serial;
    return frame;
}

std::optional<StereoFrame> Session::FreshHead() {
    if (!running() || state_.state != XR_SESSION_STATE_FOCUSED || state_.loss_pending || exit_requested_ ||
        !can_repeat() || cycle_.phase != FramePhase::ReadyToWait || !reference_changes_.empty()) return {};
    auto frame = HeadQuery{clock_, xrLocateViews, instance_, session_, space_}.Read(cycle_.last_display_time, view_epoch_, view_serial_);
    if (frame) frame->reference_epoch = reference_epoch_;
    if (frame && looks_ahead_) frame->ahead = lead_.Eyes(frame->views, ahead_by_);
    return frame;
}

// Only advance the existing camera. A real frame owns the origin, sticks, grips, steps, crouch and all button edges.
bool BodyFeed::RefreshHead(const StereoFrame& frame) {
    if (returning_at_ || head_.id.empty() || held_ || !focused_ || frame.view_tick >= until_ || !frame.view_serial || !Tracked(frame, true)) return false;
    auto center = head_center_;
    auto head = SampleHeadFrame(center, frame, true, ToEyes(frame.views));
    if (!head.rotation || !head.position || !centred_ || center.centred() != centred_) return false;
    head.position = stance_.OverTheBody(core::Pose{*head.rotation, *head.position}).position;
    head.turned = stance_.degrees();
    head = CameraHead(frame, head);
    const auto reply = Give(head_, core::HeadRequest(head_.id, head));
    if (head_.id.empty()) {
        first_person_at_ = frame.view_tick + kMenuMs;
        first_person_since_ = 0;
    }
    return reply.starts_with("{\"ok\": true");
}

}  // namespace xr
