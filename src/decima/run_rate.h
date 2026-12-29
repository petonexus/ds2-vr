// How fast the ground, the load and the rest let the player go: one rate for each pace, which the game works out once per update
// (0xE46980), eases, and turns into metres a second as rate times 6 for its mover and its animation.
#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "decima/signatures.h"

namespace decima {

using RunRateUpdate = void(void* parameters, float seconds);
inline constexpr Signature kRunRate{"player parameters, the rate of each pace",
                                    "48 8B C4 56 48 81 EC D0 00 00 00 C5 F8 29 70 D8 C5 78 29 40 B8 C5 78 29 48 A8"};

using StickWish = std::array<float, 4>;
using MoveWish = StickWish*(void* request, StickWish* result, bool alternate);
inline constexpr Signature kMoveWish{"player's wish to move", "40 53 57 48 83 EC 58 83 B9 48 02 00 00 00 48 8B DA 48 8B F9"};
bool OrdinaryStick(const StickWish& input, StickWish& output) noexcept;
bool CrouchedWish(const void* request, const void* player, StickWish& output) noexcept;

using MovementLimit = void(void* parameters, int slot, float part, float rise, float hold, float fall, float step);
inline constexpr Signature kMovementLimit{"player parameters, movement limit request",
                                          "48 81 EC 88 00 00 00 C5 FA 10 84 24 B0 00 00 00 C5 FA 10 8C 24 B8 00 00 00"};
bool HasBreathLimitCall(const void* entry) noexcept;
bool IsBreathLimitCaller(std::uintptr_t module, std::span<void* const> stack) noexcept;
float BreathLimit(void* parameters, const void* player, int slot, float part) noexcept;
float BreathLimit(void* parameters, const void* player, int slot, float part, std::uintptr_t module, std::span<void* const> stack) noexcept;

// Raises the rate of the pace he has after that update, and puts the game's own back before the next one, which eases from it. So
// the factor never builds up, and without a call to `Raise` the game is as it was.
class RunRate {
public:
    void Restore(void* parameters) noexcept;
    static constexpr float kMost = 1.65f;  // of a factor: the menu goes up to 60 %
    // False when these are not the parameters of this player, he is not running, or the rate makes no sense.
    bool Raise(void* parameters, const void* player, float factor) noexcept;
    struct Speeds { float made = 0, moved = 0; };  // m/s: what the game makes of the pace that stands now, and what its mover had last
    static Speeds Read(void* parameters, const void* player) noexcept;  // zeros when they are not this player's

private:
    static constexpr std::size_t kNowRate = 0x56C;
    static constexpr std::array<std::size_t, 2> kRates{0x564, kNowRate};
    void* owner_ = nullptr;
    std::array<float, 2> own_{}, raised_{};
};

}  // namespace decima
