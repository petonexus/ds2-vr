// Short, continuous motion of a tracked hand. Only a deliberate swing can turn a put-down into a throw.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

struct Swing {
    std::uint64_t tick;
    Vec3 velocity;
    Vec3 spin{};  // angular velocity in radians per second, in the same axes as velocity
    static constexpr float kMaxSpin = 78.54f;  // a half turn over the minimum 40 ms gesture
    static constexpr float kMostSpeed = 12;    // metres a second. A hand that seems faster was a jump of the tracking.
    static constexpr std::uint64_t kOpeningMs = 140, kReleaseMs = 1200;
    bool Fresh(std::uint64_t now) const { return now >= tick && now - tick <= kOpeningMs; }
    bool Pending(std::uint64_t now) const { return now >= tick && now - tick <= kReleaseMs; }
};

// How the arm's throw becomes the flight of a piece of cargo. Factor and limit are a first choice, for the player to try. His
// throws of 5.9 to 7.8 m/s (session S006) fell short of what he meant, so they fly at 11 to 14. Up to a toss of
// 2 m/s a piece keeps the hand's own speed, and from there the factor grows steadily.
struct CargoFlight {
    static constexpr float kGentle = 2, kFirm = 5, kScale = 1.8f;
    static constexpr float kMostSpeed = 16;  // about the game's own throw of a grenade, 15.4
    static constexpr float Speed(float hand) {
        const float firm = std::clamp((hand - kGentle) / (kFirm - kGentle), 0.f, 1.f);
        return std::min(hand * (1 + firm * (kScale - 1)), kMostSpeed);
    }
    static Vec3 Of(Vec3 hand) {
        const float speed = Length(hand);
        return speed > 0 ? hand * (Speed(speed) / speed) : hand;
    }
};

class ThrowMotion {
public:
    // For a grenade the fastest stretch of the stroke, whatever the hand does after it. For cargo the fastest stretch just
    // before the opening.
    enum class Velocity { Stroke, AtOpening };

    // Whether this pressure still holds. After an opening only a real squeeze closes the hand again, as in HandGrab.
    bool Closed(float pressure);

    // The game clock dates a release. Located poses can be several distinct samples within one game tick.
    void Sample(std::uint64_t now, const std::optional<Pose>& hand, bool closed,
                std::optional<std::uint64_t> located_ms = {}, std::optional<Vec3> head = {},
                Velocity source = Velocity::Stroke);
    std::optional<Vec3> Release(std::uint64_t now) const;
    std::optional<Swing> Pending(std::uint64_t now) const;

private:
    std::optional<Vec3> Late(std::uint64_t tick, Vec3 at, std::optional<Vec3> head) const;
    std::optional<Vec3> Thrown(std::uint64_t tick, Vec3 at, std::optional<Vec3> head) const;

    struct Point { std::uint64_t tick; Pose hand; std::optional<Vec3> head; };
    std::array<Point, 32> points_{};
    std::size_t count_ = 0;
    std::optional<Swing> release_;
    bool open_ = false;
    struct Time { std::uint64_t game, pose; };
    std::optional<Time> previous_;
};

}  // namespace core
