// The view through the scope of a gun. While it is open the headset shows the scope's circle and black around it, and the game
// draws that circle alone: from just past the muzzle, along the barrel, in a narrow field. The gun and both hands stay behind.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/gun_hand.h"
#include "core/pose.h"
#include "core/projection.h"

namespace core::scope {

inline constexpr float kZoom = 4;
inline constexpr float kCircle = .36f;      // tangent of half of the circle as the headset shows it: 20 degrees to each side
inline constexpr float kPastMuzzle = .10f;  // metres

// Where the scope looks from, in the axes of the head that the game draws with: a bullet along the barrel stays on its centre.
// It keeps the head's upright, whatever the roll of the gun. Nothing for a barrel far off to the side of the head.
inline std::optional<Pose> From(const Pose& head, const Pose& right, const BarrelLine& barrel) {
    const auto length = Length(barrel.forward);
    if (!(std::abs(length - 1) < .003f && PointsAhead(barrel.forward) && Length(barrel.origin) < 2)) return {};
    const auto back = Conjugate(head.orientation);
    const auto forward = Rotate(back, Rotate(right.orientation, barrel.forward * (1 / length)));
    const auto muzzle = Rotate(back, right.position + Rotate(right.orientation, barrel.origin) - head.position);
    if (!(forward.z < -.3f) || !(Length(muzzle) < 3)) return {};
    // The shortest turn that takes the head's own forward, -Z, to the barrel's.
    const Quat turn{forward.y, -forward.x, 0, 1 - forward.z};
    const float size = std::sqrt(turn.x * turn.x + turn.y * turn.y + turn.w * turn.w);
    return Pose{{turn.x / size, turn.y / size, 0, turn.w / size}, muzzle + forward * kPastMuzzle};
}

// The same without a gun, from ahead of a hand that is held before the eyes. `gaze` is the head as it was steadied, so the way stays
// the head's own but for its tremor.
inline constexpr float kPastHand = .35f;  // metres
inline Pose Ahead(const Pose& head, Quat gaze) {
    const auto turn = Multiply(Conjugate(head.orientation), gaze);
    return {turn, Rotate(turn, {0, 0, -kPastHand})};
}

// The field to draw, in the proportion of the eye's own picture, so that the circle fits and nothing is stretched. The headset
// shows it kZoom times as wide.
inline Frustum Narrow(const Frustum& eye) {
    const float aspect = (eye.right - eye.left) / (eye.up - eye.down);
    const float up = kCircle * std::max(1.f, 1 / aspect) / kZoom;
    return {-up * aspect, up * aspect, -up, up};
}

// What is marked in the world, in the circle: right and up from its middle, 1 at its rim. In steps, so that a tremor draws nothing anew.
struct Marks {
    static constexpr std::size_t kMost = 12;
    static constexpr float kSteps = 128;
    std::size_t count = 0;
    std::array<std::array<float, 2>, kMost> at{};
    bool operator==(const Marks&) const = default;

    // `place` as the circle's own eye has it from `from`. What lies past the rim is not in the picture.
    void Add(const Pose& from, Vec3 place) {
        const auto v = Rotate(Conjugate(from.orientation), place - from.position);
        if (count == kMost || !(v.z < -.5f)) return;
        const float x = -v.x / v.z * kZoom / kCircle, y = -v.y / v.z * kZoom / kCircle;
        if (!(std::hypot(x, y) < .97f)) return;
        at[count++] = {std::round(x * kSteps) / kSteps, std::round(y * kSteps) / kSteps};
    }
};

// Open while the player holds the aim button of a gun with a scope. Once the game looks through a scope of its own it tells neither
// the aim nor the muzzle any more, so the last barrel stays good for as long as that gun is in the hand.
class Hold {
public:
    static constexpr std::uint64_t kMissMs = 120;  // a frame or two without the hands does not close it

    struct Gun {
        bool carried = false, aimed = false;  // in the tracked hand; and the game confirms its aim
        std::optional<BarrelLine> barrel{};
    };

    // `squeeze` and `trigger`: the right grip and the left trigger, 0 to 1, which are the two ways to aim. `native`: the game is in
    // its own scope still, so the circle stays until the world is whole again.
    bool Follow(const Gun& gun, float squeeze, float trigger, bool native, std::uint64_t now) {
        const float least = open_ ? .4f : .6f;
        const bool held = squeeze > least || trigger > least;
        if (gun.carried) seen_ = now;
        if (gun.carried && gun.barrel) line_ = gun.barrel;
        const bool here = line_ && now >= seen_ && now - seen_ <= kMissMs;
        open_ = here && (open_ ? held || native : held && gun.carried && gun.aimed && gun.barrel);
        if (!open_) line_.reset();
        return open_;
    }
    bool open() const { return open_; }
    const std::optional<BarrelLine>& line() const { return line_; }

private:
    std::optional<BarrelLine> line_;
    std::uint64_t seen_ = 0;
    bool open_ = false;
};

// The light of the first pictures after the view jumped into the scope or back out of it. The first one is black, so whoever makes
// frames between two pictures has nothing of the one view to mix into the other.
class Jump {
public:
    static constexpr std::uint64_t kLightMs = 120;

    // For each picture once, when it is taken. A `flat` one has a fade of its own.
    float Light(bool scoped, bool flat, std::uint64_t now) {
        if (flat) *this = {};
        if (flat || (scoped == scoped_ && !since_)) return 1;
        if (std::exchange(scoped_, scoped) != scoped) since_ = now;
        const auto light = std::min(1.f, static_cast<float>(now - *since_) / kLightMs);
        if (light == 1) since_.reset();
        return light;
    }

private:
    std::optional<std::uint64_t> since_;
    bool scoped_ = false;
};

}  // namespace core::scope
