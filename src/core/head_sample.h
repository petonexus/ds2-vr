#pragma once

#include <cstdint>
#include <optional>

#include "core/eyes.h"

namespace core {

// Midpoint orientation of two tracked, unit eye poses.
std::optional<Quat> HeadOrientation(const EyePair& eyes);

// Forward on the horizontal plane. At vertical gaze, take the heading from the horizontal right axis.
Vec3 HeadForward(Quat orientation);

enum class CalibrationPosture { Unknown, Walking, Board, Truck, Motorcycle, Room, Count };

struct RecenterRequest {
    std::uint64_t id;
    CalibrationPosture posture;
};

struct RecenterResult {
    std::uint64_t id;
    bool applied;
};

std::optional<Pose> TrackedHeadReference(const EyePair& eyes);

struct HeadSample {
    std::uint64_t time;
    std::optional<Quat> rotation;
    std::optional<Vec3> position{};  // absent for rotation-only and neutral packets
    float turned = 0;  // degrees to the right that the stick has turned the player, and the neutral frame with them
    std::uint64_t serial = 0;  // names the head among those of one session, counting up from 1
};

// A headset that was away this long was taken off, and whoever puts it on starts anew. Anything shorter is a hitch of the
// game or of the tracking: a new centre then would turn the world for a player who looked aside at that moment.
inline constexpr std::uint64_t kHeadsetAwayMs = 5000;

// Both components share the place and the heading of the first focused, tracked pose, or of the first one after the
// headset was away or the reference space changed. A head that looks down then keeps looking down, so the horizon stays
// level. GripCenter follows the same rule, so the hands stay where they are from the head.
class HeadCenter {
public:
    explicit HeadCenter(bool send_position = true) : send_position_(send_position) {}
    bool position_enabled() const { return send_position_; }
    const std::optional<Pose>& reference() const { return neutral_; }
    // Keep an explicit calibration across tracking interruptions within the same reference space.
    void SetReference(const Pose& reference, std::uint64_t time, std::uint64_t epoch);
    void KeepReference() { calibrated_ = neutral_.has_value(); }
    std::uint64_t centred() const { return centred_; }  // how many times it took a new neutral pose
    HeadSample Sample(std::uint64_t time, bool tracked, const EyePair& eyes, std::uint64_t epoch = 0);

private:
    const bool send_position_;
    std::optional<Pose> neutral_;
    bool calibrated_ = false;
    std::uint64_t last_ = 0, epoch_ = 0, centred_ = 0;
};

}  // namespace core
