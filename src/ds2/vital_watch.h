#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/vitals.h"
#include "decima/vitals.h"
#include "ds2/battery_watch.h"
#include "ds2/suit_watch.h"

namespace ds2 {

std::optional<decima::LifeGauges> PlayerVitals(const void* player);
std::string VitalsJson(const std::optional<decima::LifeGauges>& values);
std::string LevelsJson(core::Vitals levels);

class VitalWatch {
public:
    core::Vitals Follow(std::uint64_t now, const void* player, auto read) {
        if (!player) {
            *this = {};
        } else if (player != player_ || now < at_ || now - at_ >= 100) {
            player_ = player;
            at_ = now;
            levels_ = read(player);
        }
        return levels_;
    }
    std::optional<std::uint64_t> Age(std::uint64_t now) const {
        return player_ && now >= at_ ? std::optional(now - at_) : std::nullopt;
    }

private:
    const void* player_ = nullptr;
    std::uint64_t at_ = 0;
    core::Vitals levels_;
};

}  // namespace ds2
