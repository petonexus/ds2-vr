// A choice may play out at the table or send the player walking. Keep only the former, starting
// with the same body at a place already shown in first person. Once lost, wait for choices again.
#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

#include "decima/arm_pose.h"
#include "decima/private_room.h"

namespace ds2 {

class RoomAction {
public:
    std::optional<std::uint8_t> Follow(const std::optional<decima::RoomFields>& fields, std::optional<std::uint8_t> shown,
                                       const void* player, const std::optional<decima::BodyFrame>& body, std::uint64_t now) {
        if (!shown || !fields || fields->Place(shown) != shown || !player || !body) return Drop();
        if (!fields->chosen) {
            place_ = shown;
            player_ = player;
            anchor_ = *body;
            began_ = seen_ = now;
            return {};
        }
        // Measure from before the choice, not the previous step. Slow travel is still travel.
        constexpr std::uint64_t kFreshMs = 250, kLimitMs = 45'000;
        const auto& a = anchor_.position;
        const auto& b = body->position;
        if (place_ != shown || player != player_ || now < seen_ || now - seen_ > kFreshMs || now - began_ > kLimitMs ||
            !(std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) <= .12 && core::Dot(anchor_.forward, body->forward) > .96f))
            return Drop();
        seen_ = now;
        return place_;
    }

private:
    std::optional<std::uint8_t> Drop() {
        place_.reset();
        player_ = nullptr;
        return {};
    }

    std::optional<std::uint8_t> place_;
    const void* player_ = nullptr;
    decima::BodyFrame anchor_{};
    std::uint64_t began_ = 0, seen_ = 0;
};

}  // namespace ds2
