#include "xr/body_feed.h"

#include "core/body_request.h"

namespace xr {

void BodyFeed::ClearWalkingHands() {
    straps_ = {};
    forearms_ = {};
    shielding_ = {};
    strike_piece_.reset();
    cargo_strike_.Cancel();
    hand_uses_ = {};
    backpack_ = false;
    walking_ticks_ = {};
    correction_.reset();
    lean_ = {};
    water_ = {};
    water_tick_ = 0;
}

void BodyFeed::FeelWalking(std::string_view arms, const std::array<bool, 2>& tracked, std::uint64_t now) {
    const auto side = core::BalanceCorrection(arms);
    lean_.Follow(now, core::BalanceLean(arms));
    correction_ = side && tracked[*side] ? side : std::nullopt;
    const auto water = tracked[0] && tracked[1] ? core::WaterEffort(arms) : core::WaterLevels{};
    if (!side && !lean_.side() && water.FellFrom(water_) && (!water_tick_ || now - water_tick_ >= 500)) {
        walking_ticks_ = {core::Tick{.28f, 35}, core::Tick{.28f, 35}};
        ++water_cues_;
        water_tick_ = now;
    }
    water_ = water;
}

}  // namespace xr
