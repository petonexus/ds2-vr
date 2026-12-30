// One VR session on a Direct3D 12 device: follows the runtime's states and shows one picture per eye each frame.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/frame_steps.h"
#include "core/subtitles.h"
#include "xr/border_need.h"
#include "xr/frame_cycle.h"
#include "xr/frame_observation.h"
#include "xr/frame_submission.h"
#include "xr/head_lead.h"
#include "xr/runtime.h"
#include "xr/session_plan.h"
#include "xr/session_state.h"

namespace xr {

struct StereoFrame {
    // Two slices, left then right. It arrives as a render target and must be left as one. Null in a frame that shows the
    // image given back last again: nothing may be drawn then.
    ID3D12Resource* image;
    std::array<XrView, 2> views;
    XrTime display_time;
    XrViewStateFlags view_flags = 0;
    std::uint64_t view_tick = 0;  // GetTickCount64 before locating the views
    std::uint64_t view_epoch = 0;  // Changes on tracking gaps and changes to the base space
    std::uint64_t view_serial = 0;  // Counts the frames whose views were located, from 1: it names their head
    std::optional<std::uint64_t> reference_epoch;  // Changes only when saved coordinates may no longer describe this space
    std::optional<std::array<XrPosef, 2>> ahead;  // the eyes to draw the next picture with, when a generator will show it late
    std::array<BorderPart, 2> border{};  // what the eyes can see past the picture until the next images come

    std::uint64_t ReferenceEpoch() const { return reference_epoch.value_or(view_epoch); }
    std::array<XrPosef, 2> DrawnFrom() const { return ahead.value_or(std::array{views[0].pose, views[1].pose}); }
};

// What the two pictures show, when that is not what the runtime asked for this frame.
struct DrawnEyes {
    std::array<XrFovf, 2> fov;
    std::optional<std::array<XrPosef, 2>> poses;  // where the eyes were, in the session's space
    std::optional<std::array<XrQuaternionf, 2>> projection_turn;  // submitted orientations, leaving the drawn poses intact
    std::optional<std::array<XrVector3f, 2>> projection_place;    // the same for where the eyes were
    const struct Overlay* under = nullptr;  // an opaque picture behind the eyes' own, seen only past its edges
    std::optional<std::array<XrFovf, 2>> window{};  // the part of `fov` that the image holds, when it is not all of it

    const std::array<XrFovf, 2>& Shown() const { return window ? *window : fov; }
};

// Draws both eyes and submits the work to the session's queue before returning. False shows nothing this frame.
using DrawStereo = std::function<bool(const StereoFrame&)>;

// Fills the overlay's image and submits the work to the session's queue before returning. It arrives as a render target and
// must be left as one. The picture holds premultiplied alpha. False shows no overlay this frame.
using DrawOverlay = std::function<bool(ID3D12Resource* image)>;

// A moving quad can reuse its last released image if the source pixels, crop and fade did not change.
struct OverlayPixels {
    std::uint64_t picture = 0;  // zero for dynamic content, e.g. the panel
    core::PixelRect crop;
    float light = 0;
    bool Reuses(const OverlayPixels& released) const {
        return picture && picture == released.picture && crop == released.crop && light == released.light;
    }
};

enum class OverlayAction { Reuse, Skip, Draw };

// A small flat picture over the world, drawn after the eyes in the same frame, from a swapchain of its own that is made the
// first time it is asked for and again when the size changes. Where the plane stands is up to the caller, every frame.
struct Overlay {
    QuadPlane plane;
    std::uint32_t width, height;
    DrawOverlay draw;  // none: nothing is shown, and the overlay keeps its place in the list
    std::uint32_t image_width = 0, image_height = 0;  // optional fixed backing for a top-left subimage
    OverlayPixels pixels{};
    std::function<bool()> can_draw;  // optional check before requesting a new image
    bool keep = false;  // when that check says no, the last image is shown again, if there is one
    std::function<void()> shown;  // an image was released or the last one can be used again
    DrawOverlay speck{};  // paints the speck that goes right before this one; none: nothing goes there
    bool as_sent = false;  // its picture is right only at this plane: see KeepAsSent
    std::optional<std::size_t> attached_to{};  // an optional label needs the image it names in an earlier slot

    // The size of the swapchain that it needs. Another size destroys the old one and makes a new one.
    std::pair<std::uint32_t, std::uint32_t> Image() const {
        return {image_width ? image_width : width, image_height ? image_height : height};
    }
    OverlayAction Next(bool same_image_size, const OverlayPixels& released) const {
        if (same_image_size && pixels.Reuses(released)) return OverlayAction::Reuse;
        if (can_draw && !can_draw()) return keep && same_image_size && released.picture ? OverlayAction::Reuse : OverlayAction::Skip;
        return OverlayAction::Draw;
    }
};

// The top layer gets the first available command list. Optional labels draw last so that they cannot
// take a command list from the original. Keep the original indices for composition.
inline auto DrawOverlayStack(std::span<const Overlay> overlays, const auto& draw) {
    auto count = overlays.size();
    std::array<bool, MaximumOverlays> ready{};
    if (count > ready.size()) count = ready.size();
    for (auto i = count; i > 0; --i) if (!overlays[i - 1].attached_to) ready[i - 1] = draw(i - 1);
    for (auto i = count; i > 0; --i) {
        const auto base = overlays[i - 1].attached_to;
        if (base && *base < i - 1 && ready[*base]) ready[i - 1] = draw(i - 1);
    }
    return ready;
}

// OFXR makes up the picture of the first two quads of a frame and holds card memory for them by their size. The backdrop is the
// first. This speck, clear and too small to be seen, takes the second place from a big overlay. It is drawn once and then used again.
inline Overlay SpeckBefore(const Overlay& overlay) {
    constexpr std::uint32_t kPixels = 16;
    Overlay speck{overlay.plane, kPixels, kPixels, overlay.speck};
    speck.plane.width = speck.plane.height = .001f;
    speck.pixels = {1, {0, 0, kPixels, kPixels}, 0};
    speck.can_draw = overlay.can_draw;
    return speck;
}

// The overlays that are ready, in list order. A speck goes along only where a place is free, so it never costs an overlay.
inline std::size_t ListOverlays(std::span<const Overlay> overlays, const std::array<bool, MaximumOverlays>& ready,
                                const auto& swapchain, const auto& draw_speck, std::array<OverlayLayer, MaximumOverlays>& shown) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < overlays.size() && i < ready.size(); ++i) {
        if (!ready[i]) continue;
        const auto& overlay = overlays[i];
        const auto base = overlay.attached_to;
        if (base && (*base >= i || !ready[*base])) continue;
        if (overlay.speck && count < i) {
            const auto speck = SpeckBefore(overlay);
            if (const XrSwapchain made = draw_speck(speck)) shown[count++] = {made, speck.plane, speck.width, speck.height};
        }
        const bool as_sent = base ? overlays[*base].as_sent : overlay.as_sent;
        shown[count++] = {swapchain(i), overlay.plane, overlay.width, overlay.height, as_sent};
        if (overlay.shown) overlay.shown();
    }
    return count;
}

// In the frames that it makes up, OFXR shows the new picture of a quad on its way from the quad's last place to the new one. That
// is right for a panel in the room or on a hand. The game's interface is drawn for one look, and there its markings stand off by
// two thirds of what the head turned, then one third, then nothing, 30 times a second. OFXR takes two quads for the same one only
// in the same space, so `space` is one place with another name in every second frame, and such a quad stays where it was sent.
// `turn` is what the eyes' own picture was turned by after it was drawn, which what lies over it has to share.
inline void KeepAsSent(std::span<OverlayLayer> shown, XrSpace space, const std::optional<core::Pose>& turn) {
    for (auto& layer : shown) {
        if (!layer.as_sent) continue;
        layer.space = space;
        if (!turn) continue;
        const auto [q, p] = core::Placed(*turn, ToCore(layer.plane.pose));
        layer.plane.pose = {{q.x, q.y, q.z, q.w}, {p.x, p.y, p.z}};
    }
}

// From the eyes as a picture was drawn to the eyes as it is sent: a turn about the middle between them.
inline core::Pose TurnBetweenEyes(const std::array<XrPosef, 2>& drawn, const XrQuaternionf& sent) {
    const auto turn = core::Multiply({sent.x, sent.y, sent.z, sent.w}, core::Conjugate(ToCore(drawn[0]).orientation));
    const auto middle = (ToCore(drawn[0]).position + ToCore(drawn[1]).position) * .5f;
    return {turn, middle - core::Rotate(turn, middle)};
}

class Session {
public:
    // Null, with the reason in `error`, when the session cannot be used. `runtime` must outlive the session, and the
    // queue must be idle when the session is destroyed. `eye_width` and `eye_height` are the size the game draws each eye
    // at, or zero for the headset's own (see BuildSessionPlan). With `border` the images go on past the picture, by a quarter of its
    // width and a sixteenth of its height on each side, if the headset takes images of that size.
    static std::unique_ptr<Session> Open(const Runtime& runtime, ID3D12Device* device, ID3D12CommandQueue* queue,
                                         std::string& error, std::uint32_t eye_width = 0, std::uint32_t eye_height = 0,
                                         bool border = false, float density = 1);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    const SessionPlan& plan() const { return plan_; }
    XrSession handle() const { return session_; }
    XrSpace space() const { return space_; }
    std::uint64_t frames() const { return cycle_.completed_frame_count; }

    // Follows the runtime's state changes. False once the session is over; `error` is empty after a normal end.
    bool Poll(std::string& error);
    // Whether the runtime wants frames now.
    bool running() const { return state_.session_running; }
    // Only between completed frames, after Poll, on the session thread. Never acquires or submits an image.
    std::optional<StereoFrame> FreshHead();
    // Not when the eyes are about to look past the border of the image that is on: it has to be drawn once more.
    bool can_repeat() const { return cycle_.has_released_image && !shown_border_.runs_out(); }
    XrDuration display_period() const { return cycle_.display_period; }
    // Whether the next frames say where the head will look when a generator shows their picture, and in how many seconds that is
    // if the caller measures it (HeadLead::Eyes).
    void LookAhead(bool on, float seconds = 0) { looks_ahead_ = on, ahead_by_ = seconds; }
    // One whole frame, waiting for the runtime's pace. Call it only while running(). False when the session broke. With
    // `again`, the frame shows the image given back last, once there is one, and `draw` gets no image.
    // `overlays` are shown over the eyes, in list order and each over the ones before, up to MaximumOverlays. Each has the
    // swapchain of its place in the list, so keep a picture at its place. What goes wrong with one costs that overlay, for
    // that frame or for a second, and neither the others nor the eyes' picture.
    // When supplied, try_newer may update *drawn after the runtime wait. True always requests
    // a new image. False preserves the scheduled draw or repeat. Never called for skipped frames.
    bool RunFrame(const DrawStereo& draw, std::string& error, const DrawnEyes* drawn = nullptr, bool again = false,
                  std::span<const Overlay> overlays = {}, const std::function<bool()>& try_newer = {},
                  FrameObservation* observed = nullptr);
    // The same for one flat picture that stands in the room. The callback fills slice zero, which both eyes see, and may
    // still move the plane. The overlays are shown over it as over the eyes, in the same space. `each`: the callback fills both
    // slices, and each eye sees its own on that same plane.
    bool RunQuadFrame(const DrawStereo& draw, const QuadPlane& plane, std::string& error,
                      std::span<const Overlay> overlays = {}, bool again = false, FrameObservation* observed = nullptr, bool each = false);
    // The step that took longest before the last frame got its display time, since the last call. In ticks of QueryPerformanceCounter.
    core::LongestStep TakeLongestStep() { return steps_.Take(); }
    std::int64_t last_end() const { return steps_.last_end(); }  // how long the last xrEndFrame took, in the same ticks
    // Asks the runtime to end the session; keep calling Poll, and RunFrame while running(), until Poll returns false.
    void RequestExit();

private:
    Session() = default;
    // What one place in the list of overlays has: the swapchain and its images, and the size that was asked for last, made or not.
    struct OverlaySwapchain {
        XrSwapchain handle = XR_NULL_HANDLE;
        std::vector<ID3D12Resource*> images;  // owned by the runtime
        std::uint32_t width = 0, height = 0;
        std::uint64_t retry_at = 0;  // GetTickCount64 before which a place that failed rests
        OverlayPixels released{};
    };

    bool Run(const DrawStereo& draw, const QuadPlane* plane, const DrawnEyes* drawn, std::span<const Overlay> overlays,
             std::string& error, bool again, const std::function<bool()>& try_newer, FrameObservation* observed, bool each = false);
    // Draws the overlays that can be drawn and says which of them to show.
    std::size_t DrawOverlays(std::span<const Overlay> overlays, std::array<OverlayLayer, MaximumOverlays>& shown);
    // Draws one overlay on an image of its swapchain. False leaves it out of this frame.
    bool DrawOverlayImage(const Overlay& overlay, OverlaySwapchain& place);

    PFN_xrConvertWin32PerformanceCounterToTimeKHR clock_ = nullptr;
    XrInstance instance_ = XR_NULL_HANDLE;
    XrSession session_ = XR_NULL_HANDLE;
    XrSpace space_ = XR_NULL_HANDLE;
    XrSpace twin_ = XR_NULL_HANDLE;  // the same place as `space_`, for every second frame of a quad that stays as sent
    bool use_twin_ = false;
    XrSwapchain swapchain_ = XR_NULL_HANDLE;
    std::vector<ID3D12Resource*> images_;  // owned by the runtime
    std::array<OverlaySwapchain, MaximumOverlays> overlay_swapchains_;
    OverlaySwapchain under_swapchain_, speck_swapchain_;
    SessionPlan plan_;
    SessionStatePolicy state_;
    FrameCyclePolicy cycle_;
    std::vector<XrTime> reference_changes_;
    std::uint64_t view_epoch_ = 0, view_serial_ = 0, reference_epoch_ = 0;
    bool exit_requested_ = false, looks_ahead_ = false;
    float ahead_by_ = 0;
    HeadLead lead_;
    core::FrameSteps steps_;
    ShownBorder shown_border_;
};

}  // namespace xr
