// What the hands feel of a gun: a kick for each shot, a click for a trigger pulled on an empty gun, a tick as the magazine
// comes out and another as it goes in. It reads one sample of the gun per frame and gives each hand a tick, to play over
// what the game's own vibration asks.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/rumble.h"

namespace core {

// The current physical trigger and the previous frame's accepted request are sampled before sending a new pad.
struct FireInput {
    bool usable = false;
    bool pressed = false;
    bool accepted = false;
};

class DryPull {
public:
    bool NeedsRounds(FireInput input) const {
        return input.usable && armed_ && input.pressed && !input.accepted;
    }
    bool Next(std::uint64_t now, FireInput input, std::optional<std::uint16_t> rounds);

private:
    bool armed_ = false;
    std::optional<std::uint64_t> empty_at_;
};

// What a gun feels like. The headset is where these are judged, and this is the one place to tune them.
inline constexpr Tick kShot{0.9f, 40};         // the hand that holds the gun
inline constexpr Tick kShotSupport{0.5f, 30};  // the other hand, while it holds the gun too
inline constexpr Tick kEmptyClick{0.25f, 12};  // a trigger pulled on an empty gun
inline constexpr Tick kBoltWaits{0.55f, 35, 130};  // a trigger pulled while the bolt waits for the hand: twice the same
inline constexpr Tick kLastShot{kShot.amplitude, kShot.ms, 100, 0.52f, 22};  // recoil and a shorter tap
inline constexpr Tick kMagazineOut{0.3f, 20};
inline constexpr Tick kMagazineIn{0.6f, 25};
inline constexpr Tick kChargeFull{0.6f, 45};  // a gun that charges is ready to fire as the finger lets go

// Ready, firing from ready, aiming, or firing while aiming.
constexpr bool GunCanShoot(std::uint8_t state) { return state == 2 || state == 3 || state == 4 || state == 6; }
// Gathering a charge: the maser and the bola guns do, for as long as the trigger is held and the aim is up.
constexpr bool GunCharging(std::uint8_t state) { return state == 5; }
constexpr bool GunHeld(std::uint8_t state) { return GunCanShoot(state) || GunCharging(state); }
constexpr bool GunAimed(std::uint8_t state) { return state >= 4 && state <= 6; }

// The gun at one frame of the game.
struct GunSample {
    // The state of the player's attack plugin: 0 not drawn, 1 drawing, 2 ready in the hand, 3 firing from ready, 4 aiming,
    // 5 charging while aiming, 6 firing while aiming, 7 guard while aiming, 8 reloading, 9 putting away, 10 hit by damage.
    std::uint8_t state = 0;
    std::uint8_t hand = 1;                // the hand that holds the gun: 0 left, 1 right
    bool both_hands = false;              // the other hand holds the gun too
    std::uint32_t shots = 0;              // the weapon's count of shots, going up
    // Fire went down in this frame. Unlike the rest it is felt in a first sample too, being of that frame alone.
    bool fire_pressed = false;
    bool charged = false;                 // its charge is full, and the trigger still held
    std::optional<std::uint16_t> rounds;  // at the observed shot or before a dry pull, if known
};

class GunFeel {
public:
    // Once per frame. The tick for each hand, left then right, or none.
    std::array<Tick, 2> Next(const GunSample& sample);

    // For when the gun is not the one that was followed: the next sample is a first one again.
    void Reset();

private:
    std::optional<std::uint8_t> state_;
    std::optional<std::uint32_t> shots_;
    bool charged_ = false;
};

}  // namespace core
