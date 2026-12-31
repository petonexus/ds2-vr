#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

#include "decima/render_settings.h"
#include "decima/view_source.h"
#include "ds2/pair_end.h"

namespace ds2 {

struct PairRequest {
    std::uint64_t duration_ms = 1500;
    float half_width = 0;  // tangent of half of each eye's width, or zero for the game's own height
};
// "[ms [tangent]]". Nothing for text that is not exactly that, or for a lens outside 0.3 to 1.6.
std::optional<PairRequest> ParsePairRequest(std::string_view arguments);

bool SameLens(const decima::ViewFrustum& a, const decima::ViewFrustum& b);
bool SamePairProjection(const decima::ViewFrustum& lens, const std::array<float, 16>& projection,
                        const decima::ViewFrustum& current, const std::array<float, 16>& current_projection);

// The main camera can follow a live head before the renderer starts drawing pairs.
enum class ViewHead { None, Fading, Tracked };

struct DualViewFrame {
    std::uintptr_t renderer;
    std::uint32_t thread;
    std::uint64_t sequence;
    std::array<std::int32_t, 4> viewport;
    ViewHead head = ViewHead::None;
    std::array<std::int32_t, 2> pico_output{};  // verified full output of a scaled PICO sample only
};

enum class LensCheck { Lost, Pending, Ready };
LensCheck CheckLens(const DualViewFrame& first, const DualViewFrame& latest, std::uint64_t verified);

class DualViewTrial {
public:
    // Single views before a pair: the first in a game, and each one after it. The single views are the slowest the game draws
    // at the headset's size, so every one of these is time with no eyes.
    static constexpr std::uint32_t kWarmFrames = 60, kResumeFrames = 30;
    static constexpr std::uint64_t kMaximumMs = 120'000, kKeepMs = 2000;

    // A pair is drawn with DLSS or without it. The host says which, through the profile it confirms first. With it, the pair
    // is drawn at `wanted` of its size, as SnapEyeScale snaps it for the picture the pair is built from. Another `wanted` goes to
    // the host with the next Confirm, and the run goes on: the frame of that call still has the size before, the next one the new.
    void Observe(const std::optional<DualViewFrame>& frame);
    // Optional Player diagnosis for this attempt alone. A warmup wait, a successful start or an unknown cause leaves it empty.
    std::string_view Start(const std::optional<DualViewFrame>& sample, const std::optional<decima::RenderSettings>& settings,
                           bool unjittered, std::uint64_t now, std::uint64_t duration_ms, std::uint32_t warm_frames = kWarmFrames,
                           float wanted = decima::kStandardEyeScale, bool headset = false, std::string_view* block = nullptr);
    bool Check(const std::optional<DualViewFrame>& frame, std::uint64_t now, float wanted = decima::kStandardEyeScale);
    bool Confirm(const DualViewFrame& frame, const std::optional<decima::RenderSettings>& profile, bool unjittered,
                 std::uint64_t now);
    bool Ready(std::uint64_t now);
    void Keep(std::uint64_t now) { if (requested()) deadline_ = now + kKeepMs; }
    void Cancel(std::string_view why);
    bool TakeRelease(std::uint64_t now);
    bool WaitingForRestore(std::uint64_t now);
    void ConfirmRestore(const DualViewFrame& frame, const std::optional<decima::RenderSettings>& profile);
    void Submitted() { ++submitted_; }

    bool requested() const { return deadline_ != 0; }
    bool headset() const { return headset_; }  // carried across a screen until a different trial starts
    bool leased() const { return release_; }
    bool releasing() const { return release_ || restore_until_ != 0; }
    bool Cold() const { return requested() && headset() && !releasing() && !submitted(); }
    bool restored() const { return restored_; }
    bool native_scale() const { return original_.scale == 1.0f; }
    const decima::RenderSettings& original_profile() const { return original_; }
    const decima::RenderSettings& stereo_profile() const { return stereo_; }
    float eye_scale() const { return scale_; }  // for the next call to the host while the pair runs, and for its release
    std::uint32_t rescaled() const { return rescaled_; }  // changes of size since the pair began
    bool dlss() const { return decima::UsesDlss(stereo_); }
    std::uint32_t warm() const { return warm_; }
    std::uint32_t settled() const { return settled_; }
    std::uint64_t submitted() const { return submitted_; }
    std::string_view state() const { return state_; }
    const CancelNote& ended() const { return ended_; }  // the last end, whatever the state has moved on to

private:
    float EyeScaleFor(float wanted) const;
    bool Accept(const std::optional<decima::RenderSettings>& profile, bool first);
    void Rescale(float scale, std::uint64_t now);
    // The size of a pair, or while the renderer still has to take another one, the size before.
    bool PairSize(const std::array<std::int32_t, 4>& viewport) const {
        return viewport == pair_.viewport || (resize_until_ && viewport == before_resize_);
    }

    std::optional<DualViewFrame> flat_;
    DualViewFrame base_{}, pair_{};  // before the pair, and with it
    decima::RenderSettings original_{}, stereo_{};
    std::array<std::int32_t, 2> picture_{};  // the size the pair is drawn at before DLSS: the whole picture
    std::array<std::int32_t, 4> before_resize_{};
    std::uint64_t resize_until_ = 0;  // while a frame may still come at the size before
    std::uint32_t rescaled_ = 0;
    float scale_ = decima::kStandardEyeScale;
    std::uint64_t deadline_ = 0, last_ = 0, transition_ = 0, submitted_ = 0, restore_until_ = 0;
    std::uint32_t warm_ = 0, settled_ = 0;
    bool release_ = false, restored_ = false, headset_ = false;
    std::string_view state_ = "idle";
    CancelNote ended_;
};

}  // namespace ds2
