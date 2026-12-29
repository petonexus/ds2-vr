// The way of one hand to the side, on the truck's lever or on one handle of the motorcycle, as the left stick's.
#pragma once

#include <algorithm>
#include <cmath>

namespace xr {

// The game leaves this much of the stick at rest and steers in proportion after it. Measured in the truck: 14043, 20284, 21202
// and 32767 of 32767 steered .209, .473, .511 and 1. The motorcycle reads the same stick in the same place.
constexpr float kStickRests = .278f;

// `steer`: how far the wheels turn, from -1 to 1.
inline float StickFor(float steer) {
    return steer ? std::copysign(kStickRests + (1 - kStickRests) * std::min(std::abs(steer), 1.f), steer) : 0;
}

// Metres to the side from where the hand closed, and how much of a straight answer the curve has round the centre.
struct SideWay {
    float rests, lock, gentle;
};
// Gentle round the centre and steeper towards the lock: 5 cm turn a tenth of the way, 8 cm a quarter, 12 cm the half.
constexpr SideWay kLeverWay{.015f, .18f, .35f};
// One hand on the handlebar. On 2026-12-22 the player's went 16 cm to both sides within seconds and took the bike from lock to
// lock. Now 5 cm turn a thirtieth of the way, 12 cm a fifth, 17 cm two fifths.
constexpr SideWay kBarWay{.025f, .28f, .25f};

inline float HandSteer(float metres, const SideWay& by = kLeverWay) {
    const float way = std::clamp((std::abs(metres) - by.rests) / (by.lock - by.rests), 0.f, 1.f);
    return std::copysign(way * (by.gentle + (1 - by.gentle) * way), metres);
}

// The way of a hand that steers this much.
inline float HandWay(float steer, const SideWay& by = kLeverWay) {
    const float steep = 1 - by.gentle;
    const float way = (std::sqrt(by.gentle * by.gentle + 4 * steep * std::min(std::abs(steer), 1.f)) - by.gentle) / (2 * steep);
    return steer ? std::copysign(by.rests + way * (by.lock - by.rests), steer) : 0;
}

// Takes the tremble off a place, and nothing off a hand that really moves: the farther it is ahead, the faster this follows.
inline float FollowHand(float from, float to, float ms) {
    constexpr float kSlowMs = 50, kReal = .005f;
    const float ahead = (to - from) / kReal;
    return from + (to - from) * (1 - std::exp(-ms * (1 + ahead * ahead) / kSlowMs));
}

}  // namespace xr
