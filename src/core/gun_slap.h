// A slap of the open hand on what the other one holds as cargo (issue 148): with a gun in it, that draws the gun.
//
// On 25 December 2026 he slapped a gun that he had taken from the list twice, at 2.5 and 2.3 metres a second. In 235.8 minutes of his
// play on foot, 11.7 of them with cargo in one hand, a stroke like that came 11 times more, counted with any cargo and with a
// place fixed to the hand for the box, which the recordings do not have. With a gun in the hand it is fewer.
//
//   - A hand that comes to take the piece too closes on it, so the hand has to stay open for a moment after the touch.
//   - A piece that has just come into the hand is no target yet: the other hand may still be on its way from there.
#pragma once

#include <cstdint>
#include <optional>

#include "core/hand_grab.h"
#include "core/pose.h"

namespace core {

class GunSlap {
public:
    static constexpr float kFast = 1.5f, kToward = 1.05f;       // metres a second: from hand to hand, and of that toward the piece
    static constexpr float kTouch = kGloveTouch, kAway = .20f;  // metres from its surface: a touch, and where the stroke begins at least
    static constexpr std::uint64_t kGapMs = 100, kSpanMs = 20, kStopMs = 150, kHeldMs = 400, kOpenMs = 100;

    struct Near {
        Vec3 from;          // from the hand that holds to the other one, so that a turn or a step of his is no stroke
        float gap = 0;      // metres from the other hand to the surface of the piece, zero inside it
        bool open = false;  // the other hand
    };

    // Once per update of the hands. Nothing without a piece in one hand and the other one free. True once for each slap.
    bool Follow(std::uint64_t now, std::uint64_t piece, const std::optional<Near>& near) {
        if (!near || !last_ || piece != piece_ || now < last_ || now - last_ > kGapMs) {
            *this = {};
            if (near) piece_ = piece, last_ = since_ = now, mark_ = *near, mark_at_ = now;
            return false;
        }
        last_ = now;
        if (!near->open) {
            armed_ = false;
            fast_.reset(), hit_.reset();
            mark_ = *near, mark_at_ = now;
            return false;
        }
        if (near->gap >= kAway) armed_ = true;
        if (now - mark_at_ >= kSpanMs) {
            const float a_second = 1000 / static_cast<float>(now - mark_at_);
            const float speed = Length(near->from - mark_.from) * a_second, toward = (mark_.gap - near->gap) * a_second;
            if (armed_ && speed >= kFast && toward >= kToward && now - since_ >= kHeldMs) fast_ = now, speed_ = speed;
            mark_ = *near, mark_at_ = now;
        }
        if (fast_ && now - *fast_ > kStopMs) fast_.reset();
        if (fast_ && near->gap <= kTouch) {
            hit_ = now;
            fast_.reset();
        }
        if (near->gap <= kTouch) armed_ = false;  // a hand that came slowly has to go back out before it can strike
        if (!hit_ || now - *hit_ < kOpenMs) return false;
        hit_.reset();
        return true;
    }
    float speed() const { return speed_; }  // of the last stroke

private:
    std::uint64_t piece_ = 0, last_ = 0, since_ = 0, mark_at_ = 0;
    Near mark_{};
    std::optional<std::uint64_t> fast_, hit_;
    float speed_ = 0;
    bool armed_ = false;
};

}  // namespace core
