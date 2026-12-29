#include "core/gun_feel.h"

#include <cstddef>
#include <utility>

namespace core {
namespace {

constexpr std::uint8_t kNotDrawn = 0, kReloading = 8, kPuttingAway = 9, kHurt = 10;

// A reload that ends in a gun put away or knocked out of the hand did not put a magazine in. Not drawn is left out above.
bool HoldsGun(std::uint8_t state) { return state != kPuttingAway && state != kHurt; }

}  // namespace

bool DryPull::Next(std::uint64_t now, FireInput input, std::optional<std::uint16_t> rounds) {
    // A last live round may already be gone by the time the game acknowledges the pull.
    if (NeedsRounds(input) && rounds == 0) empty_at_ = now;
    const bool fresh = empty_at_ && now >= *empty_at_ && now - *empty_at_ <= 100;
    const bool click = input.usable && input.accepted && fresh;
    if (!input.usable || input.accepted || !input.pressed || !fresh) empty_at_.reset();
    armed_ = input.usable && !input.pressed && !input.accepted;
    return click;
}

std::array<Tick, 2> GunFeel::Next(const GunSample& sample) {
    // Both baselines follow every sample, also those that tick nothing. A gun that was just drawn, or whose count fell,
    // starts from where it is and never reads as shots made.
    const auto before = std::exchange(state_, sample.state);
    const auto shots = std::exchange(shots_, sample.shots);
    const bool charged = std::exchange(charged_, sample.charged);

    std::array<Tick, 2> ticks{};
    if (sample.state == kNotDrawn) return ticks;

    // A hand number that is neither is the right one, so no sample can reach past the two hands.
    const std::size_t gun = sample.hand == 0 ? 0 : 1, other = 1 - gun;
    const auto give = [&](std::size_t hand, Tick tick) { ticks[hand] = StrongerTick(ticks[hand], tick); };

    // One tick however many shots were added: a frame that is long enough for three is no stronger than one for a single.
    if (shots && sample.shots > *shots) {
        // The next sample may already be reloading. A simultaneous dry request cannot identify this shot.
        give(gun, !sample.fire_pressed && sample.rounds == 0 ? kLastShot : kShot);
        if (sample.both_hands) give(other, kShotSupport);
    }
    if (before && *before != kReloading && sample.state == kReloading) give(gun, kMagazineOut);
    if (before == kReloading && sample.state != kReloading && HoldsGun(sample.state)) give(gun, kMagazineIn);
    if (before && sample.charged && !charged) give(gun, kChargeFull);
    // With the rounds unknown there is no click: a click on a gun that is not empty is worse than none.
    if (sample.fire_pressed && GunCanShoot(sample.state) && sample.rounds && *sample.rounds == 0) give(gun, kEmptyClick);
    return ticks;
}

void GunFeel::Reset() {
    state_.reset();
    shots_.reset();
    charged_ = false;
}

}  // namespace core
