#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>

#include <openxr/openxr.h>

#include "core/pose.h"

namespace ds2 {

inline core::Quat TurnYaw(float degrees) {
    const float half = degrees * (std::numbers::pi_v<float> / 360);
    return {0, std::sin(half), 0, std::cos(half)};
}

inline core::Quat ProjectionRotation(const XrQuaternionf& q) { return {q.x, q.y, q.z, q.w}; }

// The heading a picture is shown with, and the oldest picture that still takes it.
struct TurnTarget {
    float heading;
    XrDuration oldest;
    bool partly = false;  // over a limit it takes the part that the limit allows, not nothing
};

// OFXR takes about 30 pairs/s from a game that draws 41, so a pair carries the head of one cycle ago or of two, and a steady turn
// advances by nothing and then by twice its step. Show both with the heading of one cycle ago: the first needs no change and the
// second one step, which the lens margin covers. At 20 to 25 pairs/s two cycles take 80 to 110 ms. Refused there, the picture would
// jump by its whole lag. It may also go past the lens margin: a late pair is one of 25, and a jump of the whole world is seen where a
// thin side is not.
// Without a generator, and with the mod's own frames, every refresh passes here and takes core::EvenTurn's heading. Until R30 a picture
// took the newest one if it was at most 55 ms old. The fifth refresh of 90 Hz is 55.6, so the world went back by three degrees there.
inline TurnTarget TurnTargetFor(bool generated, float previous, float even) {
    return generated ? TurnTarget{previous, 120'000'000, true} : TurnTarget{even, 200'000'000, true};
}

// The heading of one usual cycle ago, by the headset's clock. The heading of the cycle before is as old as that cycle was long, so
// cycles of two, three, four and five pulses gave a steady turn steps of the wrong size. Called once in each cycle.
class SteadyHeading {
public:
    float Of(XrTime now, float heading) {
        const auto cycle = now - past_[0].at;
        const float step = std::remainder(heading - past_[0].heading, 360.f);
        if (!past_[0].at || cycle <= 0 || cycle > 200'000'000 || std::abs(step) > 12) {  // begins, a pause, a snap
            past_.fill({now, heading});
            usual_ = 0;
            return heading;
        }
        usual_ = usual_ ? usual_ + (cycle - usual_) / 8 : cycle;
        std::shift_right(past_.begin(), past_.end(), 1);
        past_[0] = {now, heading};
        const auto then = now - usual_;
        for (std::size_t i = 1; i < past_.size(); ++i) {
            const auto &a = past_[i], &b = past_[i - 1];
            if (a.at > then) continue;
            const auto part = static_cast<float>(static_cast<double>(then - a.at) / static_cast<double>(b.at - a.at));
            return std::remainder(a.heading + std::remainder(b.heading - a.heading, 360.f) * part, 360.f);
        }
        return past_.back().heading;
    }

private:
    struct Sample {
        XrTime at = 0;
        float heading = 0;
    };
    std::array<Sample, 8> past_{};
    XrDuration usual_ = 0;
};

// Treat the old picture as looking the opposite way to the virtual turn.
// The compositor can then show the new heading without changing physical eye positions.
inline std::optional<std::array<XrQuaternionf, 2>> SmoothProjection(
    const std::array<XrPosef, 2>& poses, const std::array<XrFovf, 2>& drawn,
    const std::array<XrView, 2>& current, float from, float to, XrDuration age, XrDuration oldest = 55'000'000,
    bool partly = false) {
    constexpr float minimum = .05f, most = 6;
    float turn = std::remainder(to - from, 360.f);
    // The smallest snap is 15 degrees: a jump like that is no late step of a smooth turn.
    if (partly && age > 0 && std::abs(turn) <= 2 * most) {
        if (age > oldest) turn *= static_cast<float>(static_cast<double>(oldest) / static_cast<double>(age));
        turn = std::clamp(turn, -most, most);
        age = std::min(age, oldest);
    }
    if (age <= 0 || age > oldest || !(std::abs(turn) >= minimum && std::abs(turn) <= most)) return {};

    const auto covered = [&](float degrees) {
        const auto yaw = TurnYaw(degrees);
        for (std::size_t eye = 0; eye < poses.size(); ++eye) {
            const auto source = core::Multiply(yaw, ProjectionRotation(poses[eye].orientation));
            const auto ray_space = core::Multiply(core::Conjugate(source), ProjectionRotation(current[eye].pose.orientation));
            const auto& f = current[eye].fov;
            const auto& d = drawn[eye];
            constexpr float tolerance = .00001f;
            const float left = std::tan(d.angleLeft) - tolerance, right = std::tan(d.angleRight) + tolerance;
            const float down = std::tan(d.angleDown) - tolerance, up = std::tan(d.angleUp) + tolerance;
            for (const auto x : {std::tan(f.angleLeft), std::tan(f.angleRight)}) {
                for (const auto y : {std::tan(f.angleDown), std::tan(f.angleUp)}) {
                    const auto ray = core::Rotate(ray_space, {x, y, -1});
                    if (!(ray.z < -.1f && left <= ray.x / -ray.z && ray.x / -ray.z <= right &&
                          down <= ray.y / -ray.z && ray.y / -ray.z <= up)) return false;
                }
            }
        }
        return true;
    };

    // Without a generator use only guard pixels that both eyes contain. A real head movement may already have used the guard.
    float fraction = 1;
    if (!partly && !covered(turn)) {
        fraction = 0;
        if (!covered(0)) {
            // Both ends can miss while a partial correction aligns the old picture with a physical turn.
            // Start near the physical yaw and check that the same correction actually covers both eyes.
            const auto relative = core::Multiply(ProjectionRotation(current[0].pose.orientation),
                                                 core::Conjugate(ProjectionRotation(poses[0].orientation)));
            const float yaw = std::remainder(std::atan2(relative.y, relative.w) * (360 / std::numbers::pi_v<float>), 360.f);
            fraction = std::clamp(yaw / turn, 0.f, 1.f);
            if (!covered(turn * fraction)) return {};
        }
        float limit = 1;
        for (int i = 0; i < 6; ++i) {
            const auto mid = (fraction + limit) * .5f;
            if (covered(turn * mid)) fraction = mid;
            else limit = mid;
        }
    }
    if (std::abs(turn * fraction) < minimum) return {};

    std::array<XrQuaternionf, 2> adjusted{};
    const auto yaw = TurnYaw(turn * fraction);
    for (std::size_t eye = 0; eye < poses.size(); ++eye) {
        const auto q = core::Multiply(yaw, ProjectionRotation(poses[eye].orientation));
        adjusted[eye] = {q.x, q.y, q.z, q.w};
    }
    return adjusted;
}

}  // namespace ds2
