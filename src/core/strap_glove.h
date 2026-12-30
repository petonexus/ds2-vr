// The gloves that stay on the straps of the backpack. A hand that closes there keeps its strap wherever it goes, until it opens, so
// the player sees that he holds it. He asked for that on 23 December 2026 (voice, 16:55 to 17:08): the game had both his hands on
// the straps for 21 seconds, and the gloves went along with his controllers all the time.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/hand_signs.h"

namespace core {

class StrapGloves {
public:
    static constexpr float kClosed = .6f, kOpen = .4f;
    static constexpr std::uint64_t kKeepMs = 200;  // the game's word on a hand is missing for a frame or two now and then

    // Where a hand closes on its strap, from the eyes. His ten holds in the four recordings of 23 December closed 3 to 18 cm out,
    // 20 to 33 cm down, and from 10 cm behind the eyes to 6 cm ahead of them. In his fights both fists hold the straps for the
    // game as well: they closed lower or 12 cm and more ahead, and there the gloves have to stay on his hands. No other hand of
    // his closed in this box while it was empty, apart from one strap taken alone.
    static bool There(const FromEyes& at, float margin = 0) {
        return at.out >= .02f - margin && at.out <= .34f + margin && at.up >= -.35f - margin && at.up <= -.12f + margin &&
               at.ahead >= -.20f - margin && at.ahead <= .11f + margin;
    }

    // Once per frame. `straps` are the hands that the game has on a strap, and `taken` says that both are pulled off the
    // shoulders. `falls` is somebody off balance, who pulls the straps with whole fists and strikes nobody. The hands whose glove
    // stays there, the left one in bit 0.
    unsigned Follow(std::uint64_t now, const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHands& hands,
                    std::array<bool, 2> straps, bool allowed, bool taken, bool falls = false) {
        if (!allowed) {
            hands_ = {};
            return holding_ = 0;
        }
        if (axes) axes_ = axes;  // a look straight down says no heading, and the last one still holds
        holding_ = 0;
        for (std::size_t side = 0; side < hands.size(); ++side)
            if (Keeps(now, head, hands[side], straps[side] || hands[side].free, taken, falls, side)) holding_ |= 1u << side;
        return holding_;
    }
    unsigned holding() const { return holding_; }

private:
    // Lower on the chest a running hand is less precise. Keep the extra reach close to the body, clear of the
    // fists that closed 36 cm down and 6 cm ahead, or 43 cm down and 4 cm ahead.
    static bool LowGrip(const FromEyes& at, const HandCurl& curl) {
        return curl.index < kOpen && at.out >= .06f && at.out <= .28f && at.up >= -.41f && at.up < -.35f &&
               at.ahead >= -.10f && at.ahead <= .05f;
    }

    struct Hand {
        bool open = false, on = false;
        std::uint64_t known = 0;  // when the game last had it empty or on the strap
    };

    bool Keeps(std::uint64_t now, const std::optional<Pose>& head, const SignHand& sign, bool strap, bool taken, bool falls, std::size_t side) {
        constexpr float kFist = .6f, kStrikes = .08f;  // the last: how far from its place a closed fist strikes
        auto& hand = hands_[side];
        if (strap) hand.known = now;
        // The grip can report a release even out of sight. Only an opening in view arms the next catch.
        if (taken || now > hand.known + kKeepMs || sign.curl.grip <= kOpen) hand.on = false;
        if (!sign.grip || !head || !axes_) return hand.on;
        const auto at = PlaceOf(*head, *axes_, sign.grip->position, side);
        if (sign.curl.grip <= kOpen) hand.open = true;
        else if (hand.open && sign.curl.grip >= kClosed) {
            hand.open = false;
            hand.on = strap && !taken && (There(at) || LowGrip(at, sign.curl));
        }
        if (sign.curl.index >= kFist && !falls && !There(at, kStrikes)) hand.on = false;
        return hand.on;
    }

    std::array<Hand, 2> hands_{};
    std::optional<FloorAxes> axes_;
    unsigned holding_ = 0;
};

}  // namespace core
