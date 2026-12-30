// Short-lived world bearing of the observer. Never infer a sighting from damage or melee reach.
#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

namespace core {

class Spotter {
public:
    // A Dev sample is a bearing clockwise from north. Clear it before repeating the same bearing.
    // Until the observer in a game event is verified, this is the only source.
    bool Sample(std::uint64_t now, double bearing, bool world) {
        if (!world || !(bearing >= 0 && bearing < 360) || std::floor(bearing) != bearing) {
            *this = {};
            if (!world && bearing >= 0 && bearing < 360) previous_ = bearing;
            return false;
        }
        if (bearing != previous_) {
            previous_ = bearing;
            at_ = now;
        }
        if (at_ && (now < *at_ || now - *at_ >= 1400)) at_.reset();
        return at_.has_value();
    }

    // 24 sectors, clockwise, zero straight ahead. The head may turn while the sign is on screen.
    std::optional<unsigned> Direction(unsigned heading) const {
        if (!at_ || heading >= 360) return {};
        const auto delta = static_cast<unsigned>(previous_) + 360 - heading;
        return ((delta + 7) / 15) % 24;
    }

private:
    double previous_ = -1;
    std::optional<std::uint64_t> at_;
};

}  // namespace core
