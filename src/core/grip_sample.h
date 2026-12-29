#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/eyes.h"
#include "core/hand_curl.h"
#include "core/ladder_hold.h"
#include "core/throw_motion.h"

namespace core {

struct GripSample {
    std::uint64_t time;
    std::array<std::optional<Pose>, 2> grips{};  // left, right, in the heading of the neutral headset
    std::array<HandCurl, 2> curls{};
    std::optional<Pose> head{};  // from where it was in neutral
    std::array<std::uint64_t, 2> losses{};
    std::array<std::optional<Swing>, 2> swings{};
    std::optional<float> floor{};  // metres from the neutral eyes down to the real floor, where the headset knows it
    unsigned paused = 0;  // useful pose, unavailable grip pressure for cargo (left bit 0, right bit 1)
    std::optional<Pose> aim_right{};  // OpenXR aim, centred in the same frame as the grips
    bool lever = false;  // the right hand holds the truck's lever, and is drawn on it
    unsigned bars = 0;   // hands drawn on what they hold: the motorcycle's handlebar, or an edge to climb (left bit 0, right bit 1)
    unsigned straps = 0;  // hands drawn on their strap of the backpack, wherever they are (left bit 0, right bit 1)
    unsigned raised = 0;    // hands whose thumb is up for a like (left bit 0, right bit 1)
    bool magazine = false;  // the left hand carries a magazine
    LadderHolds ladder{};   // hands that hold a ladder and are drawn on it
};

class GripCenter {
public:
    void SetReference(const Pose& reference, std::uint64_t time, std::uint64_t epoch);
    void KeepReference() { calibrated_ = basis_.has_value(); }
    void InterruptTracking();
    std::optional<Pose> Relative(const Pose& pose) const;
    GripSample Sample(std::uint64_t time, bool head_tracked, const EyePair& eyes, std::uint64_t epoch,
                      const std::array<std::optional<Pose>, 2>& world_grips, std::optional<Pose> world_aim_right = {});

private:
    struct Basis { Vec3 origin, forward; };
    std::optional<Basis> basis_;
    bool calibrated_ = false;
    std::uint64_t last_ = 0, epoch_ = 0;
    std::array<bool, 2> valid_{};
    std::array<std::uint64_t, 2> losses_{};
};

}  // namespace core
