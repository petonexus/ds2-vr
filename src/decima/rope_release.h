#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "decima/hand_state.h"
#include "decima/signatures.h"

namespace decima {

// Whether the player holds a rope that a tap of the game's action button lets go now: attached to it, in the state that reads
// that button (0x1150720), and with the button not locked.
bool RopeLetsGo(std::uintptr_t player, const RopeTables& tables) noexcept;

inline constexpr Signature kRopeUp{"RopePlay state, whether the stick goes up",
                                   "40 53 48 83 EC 30 48 8B D9 E8 ?? ?? ?? ?? 84 C0 75 06 48 83 C4 30 5B C3 8B 83 40 02 00 00"};
// The left stick of this player on the rope that he holds, and the mode of that rope. Empty for another state, or while the game
// does not read the stick.
struct RopeStick {
    int mode = 0;
    float across = 0, ahead = 0;
};
std::optional<RopeStick> ReadRopeStick(const void* state, const void* player, const RopeTables& tables) noexcept;

// What the rope looks for around the player at every update, in every mode, in the world: a point of it and which way it faces.
struct RopeFace {
    std::array<double, 3> point;
    core::Vec3 normal;
};
struct RopeFaces {
    // Under him, by a ray (0x1161350). It starts out straight down, so it does not see a steep wall that he has just begun to climb,
    // and never one of 80 degrees or more. The point moves to where a sphere at his feet touches, if one does.
    std::optional<RopeFace> ground;
    // Ahead, by two spheres that go up to a metre the way he faces (0x115EE00). From this the game itself tells a wall.
    std::optional<RopeFace> wall;
};
RopeFaces ReadRopeFaces(std::uintptr_t player, const RopeTables& tables) noexcept;

// Up or down a rope against a wall or hanging free. The game turns the stick by its camera there (0x1154160), which from inside
// the head can take up for down, so the stick alone decides. One that is still pushed the way it was on the ground keeps going
// the way it went there: he can walk down over an edge with his face to the valley.
class RopeWay {
public:
    bool Up(const std::optional<RopeStick>& stick, bool game, std::uint64_t now) noexcept;

private:
    struct Walk {
        bool pushed = false, up = false;
    };
    std::optional<Walk> walk_;
    std::uint64_t seen_ = 0;
};

// The left stick, across and ahead, that the game turns by this camera into the way the body faces. On the ground a rope turns
// the body to where it is tied. Empty when either of them points up or down.
std::optional<std::array<float, 2>> StickAhead(core::Vec3 body, core::Vec3 camera) noexcept;

}  // namespace decima
