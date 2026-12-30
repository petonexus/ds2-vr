#include "ds2/dual_view_trial.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <tuple>

namespace ds2 {
namespace {

bool SameThread(const DualViewFrame& a, const DualViewFrame& b) {
    return a.renderer == b.renderer && a.thread == b.thread;
}

bool SameRoute(const DualViewFrame& a, const DualViewFrame& b) {
    return SameThread(a, b) && a.viewport == b.viewport;
}

bool InitialViewport(const DualViewFrame& frame) {
    const auto [x, y, width, height] = frame.viewport;
    constexpr int max_half = (std::numeric_limits<std::int32_t>::max)() / 2;
    return frame.renderer && frame.thread && frame.sequence && x == 0 && y == 0 &&
           width > 128 && width % 8 == 0 && height > 64 && width <= max_half && height <= max_half;
}

constexpr std::uint32_t kSettled = 2;  // frames at the size of a pair before the first one is drawn

// The game's own picture in full, whatever the screen: Virtual Desktop gives the PC another one while the headset is on. Each
// eye gets half of the width, in whole blocks of eight pixels.
bool WholeScreen(const std::array<std::int32_t, 4>& viewport) {
    return viewport[0] == 0 && viewport[1] == 0 && viewport[2] >= 1280 && viewport[2] % 16 == 0 && viewport[3] >= 720;
}

}  // namespace

bool SameLens(const decima::ViewFrustum& a, const decima::ViewFrustum& b) {
    return std::tie(a.near_plane, a.far_plane, a.top, a.bottom, a.left, a.right, a.projection_mode) ==
           std::tie(b.near_plane, b.far_plane, b.top, b.bottom, b.left, b.right, b.projection_mode);
}

bool SamePairProjection(const decima::ViewFrustum& lens, const std::array<float, 16>& projection,
                        const decima::ViewFrustum& current, const std::array<float, 16>& current_projection) {
    return SameLens(lens, current) && projection == current_projection;
}

std::optional<PairRequest> ParsePairRequest(std::string_view arguments) {
    PairRequest request;
    if (arguments.empty()) return request;
    const auto* end = arguments.data() + arguments.size();
    const auto ms = std::from_chars(arguments.data(), end, request.duration_ms);
    if (ms.ec != std::errc{}) return {};
    if (ms.ptr == end) return request;
    const auto lens = std::from_chars(ms.ptr + 1, end, request.half_width);
    if (*ms.ptr != ' ' || lens.ec != std::errc{} || lens.ptr != end ||
        !(request.half_width >= 0.3f && request.half_width <= 1.6f)) return {};
    return request;
}

LensCheck CheckLens(const DualViewFrame& first, const DualViewFrame& latest, std::uint64_t verified) {
    if (!verified || !SameThread(first, latest) || latest.sequence < verified) return LensCheck::Lost;
    return latest.sequence > verified ? LensCheck::Ready : LensCheck::Pending;
}

void DualViewTrial::Observe(const std::optional<DualViewFrame>& frame) {
    if (requested() || releasing()) return;
    if (!frame || !InitialViewport(*frame)) {
        flat_.reset();
        warm_ = 0;
        return;
    }
    if (!flat_ || !SameRoute(*frame, *flat_) || frame->sequence < flat_->sequence) {
        warm_ = 1;
    } else if (frame->sequence > flat_->sequence && warm_ < kWarmFrames) {
        ++warm_;
    }
    flat_ = frame;
}

std::string_view DualViewTrial::Start(const std::optional<DualViewFrame>& sample,
                                     const std::optional<decima::RenderSettings>& settings, bool unjittered, std::uint64_t now,
                                     std::uint64_t duration_ms, std::uint32_t warm_frames, float wanted, bool headset, std::string_view* block) {
    if (block) *block = {};
    const auto refuse = [block](std::string_view code, std::string_view why) {
        if (block) *block = code;
        return why;
    };
    if (!duration_ms || duration_ms > kMaximumMs) return "ask for 1 to 120000 milliseconds";
    if (requested() || releasing()) return "the previous pulse is still active or restoring";
    if (!sample) return refuse("sample", "run view pair sample to completion first");
    if (!flat_ || warm_ < warm_frames) return "waiting for matching native single views";
    if (headset && flat_->head != ViewHead::Tracked) return "waiting for the camera to take a tracked head";
    if (!SameRoute(*flat_, *sample) || sample->sequence > flat_->sequence) return refuse("sample", "the sampled route changed");
    constexpr std::string_view invalid = "no valid sample for the original renderer profile";
    if (!settings) return refuse("sample", invalid);
    const auto fits = [&](const decima::RenderSettings& profile) {
        return profile.scale != 1.0f || (WholeScreen(sample->viewport) && (unjittered || profile == decima::kNativePico));
    };
    const bool pico = decima::ScaledPico(*settings);
    if (pico) {
        // The size of the original view has already been rounded to blocks of eight.
        // It cannot be inverted to recover the size at which the game will show the pair.
        const auto [width, height] = sample->pico_output;
        if (!headset || width > 16384 || height > 16384 || !WholeScreen({0, 0, width, height}) ||
            sample->viewport[2] != decima::DrawnLength(width, settings->scale) ||
            sample->viewport[3] != decima::DrawnLength(height, settings->scale))
            return refuse("pico_scale", invalid);
    }
    const auto stereo = decima::StereoRenderSettings(*settings, pico, decima::kStandardEyeScale);
    if (!stereo) {
        // Only name dynamic resolution if disabling it alone would pass both checks on this sample.
        if (block && settings->dynamic_resolution) {
            auto fixed = *settings;
            fixed.dynamic_resolution = false;
            if (decima::StereoRenderSettings(fixed) && fits(fixed)) return refuse("dynamic", invalid);
        } else if (block && settings->scale > 0 && settings->scale != 1.0f) {
            auto native = *settings;
            native.scale = 1.0f;
            // The sampled viewport is already scaled. Only a new native frame can
            // tell us whether the full-size viewport will pass its own check.
            if (native == decima::kNativePico) return refuse("pico_scale", invalid);
            // This is the game's input before the mod asks for a per-eye scale.
            // The renderer alone cannot identify the menu option that produced it.
            if (settings->scale < 1.0f && decima::UsesDlss(*settings)) {
                auto half = *settings;
                half.scale = 0.5f;
                if (decima::StereoRenderSettings(half)) return refuse("input_scale", invalid);
            }
        }
        return refuse("profile", invalid);
    }
    if (!fits(*settings)) return refuse("viewport", "full-scale stereo needs the whole picture of the game");
    original_ = *settings;
    headset_ = headset;
    stereo_ = *stereo;
    base_ = *flat_;
    pair_ = base_;
    if (pico) {
        pair_.viewport[2] = sample->pico_output[0];
        pair_.viewport[3] = sample->pico_output[1];
    } else if (!native_scale()) {
        pair_.viewport[2] *= 2;
        pair_.viewport[3] *= 2;
    }
    picture_ = {pair_.viewport[2], pair_.viewport[3]};
    scale_ = EyeScaleFor(wanted);
    if (pico) {
        stereo_.scale = scale_;
        for (const std::size_t side : {2, 3}) pair_.viewport[side] = decima::DrawnLength(picture_[side - 2], scale_);
    }
    deadline_ = now + duration_ms;
    transition_ = 0;
    last_ = base_.sequence;
    settled_ = 0;
    submitted_ = 0;
    resize_until_ = 0;
    rescaled_ = 0;
    restored_ = false;
    state_ = "waiting for renderer";
    return {};
}

float DualViewTrial::EyeScaleFor(float wanted) const {
    // PICO's input textures are smaller than the swapchain. A bigger pair corrupts both eyes.
    if (decima::ScaledPico(original_)) wanted = (std::min)(wanted, decima::kStandardEyeScale);
    return decima::SnapEyeScale(wanted, picture_[0], picture_[1]);
}

bool DualViewTrial::Check(const std::optional<DualViewFrame>& frame, std::uint64_t now, float wanted) {
    if (!Ready(now)) return false;
    if (frame && SameRoute(*frame, base_) && frame->sequence == last_ && !release_) return false;
    if (!frame || !SameThread(*frame, base_) || frame->sequence <= last_) Cancel("the native route changed");
    else if (headset_ && frame->head == ViewHead::None) Cancel("the camera no longer takes the headset's head");
    else if (!PairSize(frame->viewport) && (settled_ || frame->viewport != base_.viewport)) {
        Cancel("the viewport changed unexpectedly");
    } else if (frame->viewport == pair_.viewport) {
        resize_until_ = 0;
        // One size after the other, and none before the pair has its first.
        const float scale = EyeScaleFor(wanted);
        if (dlss() && settled_ >= kSettled && scale != scale_) Rescale(scale, now);
    } else if (resize_until_ && now >= resize_until_) {
        Cancel("the viewport did not follow the eye scale");
    }
    if (!requested()) return false;
    last_ = frame->sequence;
    return true;
}

void DualViewTrial::Rescale(float scale, std::uint64_t now) {
    before_resize_ = pair_.viewport;
    resize_until_ = now + 250;
    scale_ = stereo_.scale = scale;
    for (const std::size_t side : {2, 3}) pair_.viewport[side] = decima::DrawnLength(picture_[side - 2], scale);
    ++rescaled_;
}

bool DualViewTrial::Accept(const std::optional<decima::RenderSettings>& profile, bool first) {
    if (profile == stereo_) return true;
    if (!first || !profile || profile != decima::StereoRenderSettings(original_, true, scale_)) return false;
    stereo_ = *profile;
    for (const std::size_t side : {2, 3}) pair_.viewport[side] = decima::DrawnLength(pair_.viewport[side], stereo_.scale);
    return true;
}

bool DualViewTrial::Confirm(const DualViewFrame& frame, const std::optional<decima::RenderSettings>& profile,
                            bool unjittered, std::uint64_t now) {
    if (!requested()) return false;
    // Even a rejected acquisition must be followed by one release request.
    const bool first = !release_;
    release_ = true;
    if (!Ready(now)) return false;
    const bool accepted = Accept(profile, first);
    unjittered |= dlss();  // the eyes get their jitter from the mod, whatever the native view has
    if (!accepted) {
        Cancel("the host did not confirm the renderer profile");
    } else if (!PairSize(frame.viewport)) {
        if (!transition_) transition_ = now + 250;
        if (now >= transition_) Cancel("the viewport did not reach the size of a pair");
        else state_ = "waiting for the viewport of a pair";
    } else if (!unjittered && original_ == decima::kNativePico && !settled_) {
        if (!transition_) transition_ = now + 250;
        if (now >= transition_) Cancel("the projection retains PICO jitter");
        else state_ = "waiting for PICO to settle";
    } else if (!unjittered) {
        Cancel("the projection retains temporal jitter");
    } else if (settled_ < kSettled) {
        ++settled_;
        state_ = "settling at the size of a pair";
    } else {
        state_ = "submitting stereo pairs";
        return true;
    }
    return false;
}

bool DualViewTrial::Ready(std::uint64_t now) {
    if (requested() && now >= deadline_) Cancel("pulse expired");
    return requested();
}

void DualViewTrial::Cancel(std::string_view why) {
    if (!requested()) return;
    ended_.Set(why);
    deadline_ = 0;
    warm_ = 0;
    flat_.reset();
    state_ = why;
}

bool DualViewTrial::TakeRelease(std::uint64_t now) {
    if (requested() || !release_) return false;
    release_ = false;
    restore_until_ = now + 500;
    return true;
}

bool DualViewTrial::WaitingForRestore(std::uint64_t now) {
    if (restore_until_ && now >= restore_until_) restore_until_ = 0;
    return restore_until_ != 0;
}

void DualViewTrial::ConfirmRestore(const DualViewFrame& frame, const std::optional<decima::RenderSettings>& profile) {
    if (!restore_until_ || profile != original_ || !SameRoute(frame, base_)) return;
    restore_until_ = 0;
    restored_ = true;
}

}  // namespace ds2
