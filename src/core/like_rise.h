// A like that the game took, seen: a small thumb that rises from the hand that gave it (issue 157). His words of 26 December 2026: a
// drawing near the hand, and nothing to feel.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

#include "core/panel_place.h"

namespace core {

class LikeRise {
public:
    static constexpr std::uint64_t kLastsMs = 1400;
    static constexpr float kOverGrip = .11f, kRises = .25f, kSize = .09f;  // metres: it starts over the raised thumb

    // Once per frame. `given` counts the likes that the game took. `hand` is the grip of the one that showed the thumb, with `head` in
    // the headset's space. Where it stands and how large, while it is there.
    std::optional<PanelPlane> Follow(unsigned given, const std::optional<Vec3>& hand, const Pose& head, bool may, std::uint64_t now) {
        const bool another = given_ && given != *given_;
        given_ = given;
        if (another && hand) began_ = now, from_ = *hand + Vec3{0, kOverGrip, 0};
        if (!may || !began_ || now < *began_ || now - *began_ >= kLastsMs) {
            began_.reset();
            return {};
        }
        const float part = static_cast<float>(now - *began_) / kLastsMs, left = 1 - part;
        const auto at = from_ + Vec3{0, kRises * (1 - left * left), 0};  // quick at first, as something let go
        const float size = kSize * std::min({1.f, .3f + part * 7, .3f + left * 2.3f});
        const auto back = head.position - at;
        auto right = Cross({0, 1, 0}, back);
        const float across = Length(right), away = Length(back);
        if (!(across > .05f)) return {};  // straight over or under the eyes
        right = right * (1 / across);
        const auto front = back * (1 / away);
        return PanelPlane{{FromAxes(right, Cross(front, right), front), at}, size, size};
    }

private:
    std::optional<unsigned> given_;
    std::optional<std::uint64_t> began_;
    Vec3 from_{};
};

}  // namespace core
