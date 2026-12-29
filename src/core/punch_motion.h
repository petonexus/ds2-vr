// A closed hand going out from in front of the chest. Any fist counts: the index may be closed too, the other hand may be
// closed, and nothing has to wait first. Where the eyes look decides only when nobody is known to be near. At an enemy
// within an arm's length of the fist a stroke counts whichever way it goes: a hook, an uppercut, one across the body, or down
// at his belly.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/grip_sample.h"

namespace core {

class PunchMotion {
public:
    using Gaps = std::array<std::optional<float>, 2>;  // metres from each fist to the nearest enemy, as far as the game knows
    // Poses are in the same neutral headset space, before the stick can turn the body.
    // Reset the detector as soon as the player is no longer on foot with free hands.
    // With an enemy in reach the first part of a fast stroke is enough, so the game's blow starts while the fist travels.
    // Without one the whole stroke is asked for. `walks`: the stick is pushed, so the arms may swing with the steps. `swings`: they
    // go as in a run right now, and only an arm stretched out strikes.
    bool Press(std::uint64_t located_ms, const Pose& eyes, const GripSample& hands, bool enemy_near = false, const Gaps& gaps = {},
               bool walks = false, bool swings = false);
    void Cancel();  // lose the path and the pulse, never the cooldown
    // Whether a fist has, in the last sample, just begun to go out from the chest. Most of these become no punch.
    bool Leaving(std::uint64_t located_ms) const;
    std::size_t side() const { return side_; }  // the hand of the last stroke

    // Where a hand was, from the head, in the last few samples of one closed hand.
    struct Trail {
        static constexpr std::size_t kSamples = 36;  // 0.3 s at 120 poses a second: where a stroke comes from
        struct Point {
            std::uint64_t time;
            Vec3 world, from_head, head, forward;
            bool closed;
            std::optional<float> gap{};
        };
        std::array<Point, kSamples> points;
        std::size_t count = 0;
        void Push(const Point& point);
    };

    // What a stroke straight ahead takes at least.
    struct Stroke {
        float travel, world, other;  // metres: of the fist from the head, of the fist in the room, and of the other hand at most
        float lowest;                // where it may begin, from the eyes
        float speed;                 // metres ahead per millisecond
        unsigned advances;
    };

private:
    bool Struck(std::size_t side, std::uint64_t now, bool enemy_near) const;
    bool Struck(std::size_t side, std::uint64_t now, const Stroke& least) const;
    bool Swung(std::size_t side, std::uint64_t now) const;
    bool OtherAlong(std::size_t side, std::uint64_t since, const Vec3& way, float most) const;
    bool Pumps(std::size_t side, std::uint64_t since) const;
    bool Stretched(std::size_t side) const;
    std::array<Trail, 2> trails_;
    std::optional<std::uint64_t> last_;
    std::size_t side_ = 0;
    std::uint64_t pressed_until_ = 0, quiet_until_ = 0;
    // A stroke that came while the arms swung against each other. It may still turn out a punch.
    struct Held {
        std::uint64_t at;
        std::size_t side;
        std::uint64_t other_until;
    };
    std::optional<Held> held_;
    bool walks_ = false;
    std::array<std::uint64_t, 2> next_{};  // when each hand may strike again
};

}  // namespace core
