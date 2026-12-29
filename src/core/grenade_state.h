// The way of a hand grenade from the player's hand into the game, whose own throw comes about 0.4 s after the fire press.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>

#include "core/gun_feel.h"
#include "core/throw_motion.h"

namespace core {

// Fire takes an aimed grenade from state 4 to 5 while the trigger is down, and to 6 as it comes up. The states are those of
// GunSample. An aim that ends in 5 takes it back to 2 with nothing thrown. The game lets go of the grenade within 6, and
// there too it can ask for the aim.
constexpr bool GrenadeThrowing(std::uint8_t state) { return state == 5 || state == 6; }
constexpr bool GrenadeInHand(std::uint8_t state) { return GunCanShoot(state) || GrenadeThrowing(state); }

// The last one is thrown. The game goes from 6 straight to 2 then and stays "ready" with nothing in the hand, while another
// that follows is drawn through 0 (his session of 22 December 2026). Only its count tells the two apart: between a throw and the
// next grenade nothing is loaded, but the reserve still has one. A throw goes on to its end, whatever is left.
// So the hand is empty when a throw came before and the count stays at none. One look at an empty count is not enough: whoever
// believes it puts away a grenade that the game is just drawing.
// A grenade can also come empty into the hand, chosen when its last one was long gone. The game holds it like any other, in 2 and in 4,
// and on 23 December 2026 the mod called it a weapon for three minutes. Its count in use is none from the start, as that of one being
// drawn is. What tells them apart is what the game keeps for it outside the hand, from which it fills the count in use.
class LastGrenade {
public:
    static constexpr std::uint64_t kSureMs = 150;

    // While a grenade is out, once per look at the game. True when the game holds up nothing. `kept`: the game keeps some of it
    // outside the hand, or does not say.
    bool Spent(std::uint64_t now, std::uintptr_t weapon, std::uint8_t state, std::uint32_t loaded, std::uint32_t reserve, bool kept) {
        if (std::exchange(weapon_, weapon) != weapon) thrown_ = false, since_ = 0;
        if (GrenadeThrowing(state)) thrown_ = true;
        else if (loaded || reserve) thrown_ = false;
        if (loaded || reserve || GrenadeThrowing(state)) {
            since_ = 0;
            return false;
        }
        if (!since_ || now < since_) {
            since_ = now;
            if (!thrown_ && kept) ++empty_looks_;
        }
        return (thrown_ || !kept) && now - since_ >= kSureMs;
    }
    // How often the count was none although nothing had been thrown and the game kept some.
    unsigned empty_looks() const { return empty_looks_; }

private:
    std::uintptr_t weapon_ = 0;
    std::uint64_t since_ = 0;
    unsigned empty_looks_ = 0;
    bool thrown_ = false;
};

// How the stroke of the arm becomes the flight of a grenade. The arm's speed is taken times the strength that the player has set
// (FitKey::ThrowStrength), and never past the game's own throw. It was 2.7 for all at first: his slowest firm swing, 5.7 m/s, went as far
// as the game's own already, so nearly every throw did, and that was too strong for him. At 2.1, the standard, it takes 7.3 m/s.
inline constexpr float kGameThrowSpeed = 15.4f;  // simulator run S018 and his session of 2026-12-21
// The part of the way that the heading goes from the arm's to the look's. He throws at what he looks at, but in ten of
// ten swings his arm went to the left of it, by 27 degrees on average.
inline constexpr float kLookShare = .5f;

constexpr float ThrownSpeed(float hand, float strength) { return std::min(hand * strength, kGameThrowSpeed); }
inline Vec3 ThrownVelocity(Vec3 hand, float strength) {
    const float speed = Length(hand);
    return speed > 0 && std::isfinite(speed) ? hand * (ThrownSpeed(speed, strength) / speed) : Vec3{};
}

// The stroke with its heading drawn towards the look. Up to 45 degrees apart the look has its share. From there it lets go
// steadily until 90, so a throw to the side or behind is the arm's alone. Height and speed stay the arm's.
inline Vec3 TowardsLook(Vec3 hand, Quat look) {
    constexpr float kSide = 1.570796f;
    const auto ahead = Rotate(look, {0, 0, -1});
    const float flat = std::hypot(hand.x, hand.z);
    if (!(std::hypot(ahead.x, ahead.z) > .1f) || !(flat > 0)) return hand;  // straight up or down has no heading
    const float aside = std::atan2(hand.z * ahead.x - hand.x * ahead.z, hand.x * ahead.x + hand.z * ahead.z);  // to the right
    const float apart = std::abs(aside), drawn = kLookShare * std::min(apart, std::max(0.f, kSide - apart));
    const float way = std::atan2(ahead.x, -ahead.z) + aside - std::copysign(drawn, aside);
    return {flat * std::sin(way), hand.y, -flat * std::cos(way)};
}

// Which updates of the game's throw preview an immersive hand leaves out: the arm decides where the grenade goes, and the arc
// would follow the camera. The game hides the arc in every state before the aim, so it stays hidden while the updates that draw
// are left out. An arc on show when the mode comes on has to be hidden by the game itself, at the end of that aim. The updates
// stop with the grenade, so one drawn longer ago is no longer on show. In the session of 22 December 2026 the arc of a throw
// made before the mode came on counted as shown for the rest of the evening.
class HiddenArc {
public:
    bool Skips(std::uint64_t now, bool draws, bool immersive) {
        constexpr std::uint64_t kShownMs = 100;
        if (immersive && draws && !(drawn_ && now >= *drawn_ && now - *drawn_ <= kShownMs)) return true;
        drawn_ = draws ? std::optional{now} : std::nullopt;
        return false;
    }

private:
    std::optional<std::uint64_t> drawn_;  // when the game last drew it
};

// How far the game's aim stands from the front of the player's body, in degrees. Past its limits the game takes no fire and
// takes back a throw it has begun.
struct AimFromBody {
    float yaw = 0, pitch = 0;
    bool refused = false;
};
struct AimReach { float yaw = 0, pitch = 0; };
// The times the game refused, with where the aim was in the last one.
class AimRefusals {
public:
    void See(std::uint64_t now, AimFromBody aim, AimReach reach) {
        if (aim.refused) {
            count_ += !last_.refused;
            tick_ = now;
            refused_ = aim;
            reach_ = reach;
        }
        last_ = aim;
    }
    std::string Text() const {
        if (!count_) return "null";
        char text[160];
        std::snprintf(text, sizeof text, R"({"count":%llu,"tick":%llu,"yaw":%.1f,"pitch":%.1f,"yaw_limit":%.1f,"pitch_limit":%.1f})",
                      static_cast<unsigned long long>(count_), static_cast<unsigned long long>(tick_), double(refused_.yaw),
                      double(refused_.pitch), double(reach_.yaw), double(reach_.pitch));
        return text;
    }

private:
    std::uint64_t count_ = 0, tick_ = 0;
    AimFromBody last_, refused_;
    AimReach reach_;
};

// Where a grenade appears that the hand let go `ms` ago: on its way already, by what it would have flown since. The game takes three of
// its frames from the opening to the grenade (78 to 125 ms over fourteen throws of 23 December 2026), and the hand is long past the
// place by then. Nothing here knows of a wall in between, so it is never further than a hand reaches.
inline Vec3 FlownSince(Vec3 velocity, std::uint64_t ms) {
    constexpr float kMost = .3f;
    const auto way = velocity * (static_cast<float>(std::min<std::uint64_t>(ms, 1000)) / 1000);
    const float gone = Length(way);
    return gone > kMost ? way * (kMost / gone) : way;
}

// The velocity one opening of the hand gave, kept for the game's own throw, and the place of the hand. Between the two the hand may
// turn, press a button or leave the cameras, and none of that changes where it threw.
class HandThrow {
public:
    struct Owner {
        std::uintptr_t player = 0, weapon = 0;
        bool operator==(const Owner&) const = default;
    };
    struct Thrown {
        Vec3 velocity;
        std::optional<Vec3> from;  // from the player's eyes, in the axes of the world
        std::uint64_t at = 0;      // when it was there
    };
    void Give(Owner owner, std::uint64_t opened, Thrown thrown) {
        if (opened <= taken_ || (given_ && given_->owner == owner && given_->opened == opened)) return;
        given_ = Given{owner, opened, thrown};
    }
    bool Waiting(Owner owner, std::uint64_t now) const {
        return given_ && given_->owner == owner && Swing{given_->opened, {}}.Pending(now);
    }
    // Once for each opening.
    std::optional<Thrown> Take(Owner owner, std::uint64_t now) {
        if (!Waiting(owner, now)) return {};
        const auto thrown = given_->thrown;
        taken_ = given_->opened;
        given_.reset();
        return thrown;
    }
    void Clear() { given_.reset(); }
    std::uint64_t taken() const { return taken_; }  // when the hand of the last one opened

private:
    struct Given {
        Owner owner;
        std::uint64_t opened;
        Thrown thrown;
    };
    std::optional<Given> given_;
    std::uint64_t taken_ = 0;
};

// The last states the game had the grenade in, oldest first as [tick, state], with 0 for samples that had no grenade.
class GrenadeTrace {
public:
    void See(std::uint64_t now, std::uint8_t state) {
        if (count_ ? At(count_ - 1).state == state : !state) return;
        if (count_ == steps_.size()) first_ = (first_ + 1) % steps_.size();
        else ++count_;
        steps_[(first_ + count_ - 1) % steps_.size()] = {now, state};
    }
    std::string Text() const {
        std::string text = "[";
        for (std::size_t i = 0; i < count_; ++i)
            text += (i ? ",[" : "[") + std::to_string(At(i).tick) + "," + std::to_string(At(i).state) + "]";
        return text + "]";
    }

private:
    struct Step {
        std::uint64_t tick;
        std::uint8_t state;
    };
    const Step& At(std::size_t i) const { return steps_[(first_ + i) % steps_.size()]; }
    std::array<Step, 24> steps_{};
    std::size_t first_ = 0, count_ = 0;
};

}  // namespace core
