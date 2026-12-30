// The list of his cargo behind his back (issue 148): the open right hand rests low behind the middle of the back and the list
// opens before him, the right stick goes through it, the grip takes the lit piece, and the hand that comes to the front closes it.
//
// Where: in his fourteen recordings up to 24 December 2026, 270 minutes on foot, a hand that rests here for 0.3 s would have opened
// it 7 times unasked. With 15 cm behind the eyes in place of 20 it is 10 times: bent forward in a crouch, his hand on the other
// thigh was 15 to 19 cm behind them. The quick grab is higher, at the shoulder blade, and the holster is farther out and beside
// him. Both close the hand sooner than this opens.
//
// On 25 December 2026 he reached 14 to 36 cm out to the right and got no list. A hand that hangs beside him as he walks comes by
// there too: with the place alone made wider it opened 88 times unasked in 235.8 minutes. What tells them apart is the hand itself.
// As he reached behind him, his fingers pointed back by 22 to 37 degrees; a hand that hangs points down or forward. With that the
// wide place adds 2 to the 8 of the narrow one, and takes all of his attempts.
//
// The cameras of the headset do not see a hand there, so its place can drift. Only a hand that they see can close the list.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "core/hand_signs.h"
#include "core/head_moves.h"
#include "core/hip_draw.h"
#include "core/pose.h"

namespace core {

struct ListHand {
    std::optional<Vec3> at;       // the right controller, in the same space as the head
    bool tracked = false;         // and the cameras see it, never without a place
    float grip = 0, index = 0;    // the pressures, from 0 to 1
    bool free = false;            // the game has nothing in this hand, and nothing is near to take
    std::optional<Vec3> fingers;  // the way that they point, of length 1, or nothing without the place on the right side
};

class CargoListHand {
public:
    static constexpr std::uint64_t kRestMs = 300, kGapMs = 250;
    static constexpr std::uint64_t kBlindMs = 1000;  // out of sight for no longer than this, its place still opens the list
    static constexpr std::uint64_t kWaitMs = 2000;   // a hand that closed out of sight may come into it within this
    static constexpr float kSpeed = .35f, kOpen = .35f, kClosed = .7f;
    static constexpr float kBehind = .20f, kFront = .05f;  // metres behind the eyes: farther than the first opens, nearer than the second closes

    static constexpr float kMiddle = .14f, kSide = .40f;   // metres out to the right that are behind his back, and behind his side
    static constexpr float kPointsBack = .30f;             // of the fingers' length, for the side: 17 degrees back from straight down

    static bool LowBehind(const FromEyes& at, float out = kMiddle) {
        return at.ahead <= -kBehind && at.out >= -.30f && at.out <= out && at.up >= -.80f && at.up <= -.33f;
    }
    // The same, and the right side of the back for a hand that reaches there.
    static bool Reaches(const FromEyes& at, const FloorAxes& axes, const std::optional<Vec3>& fingers) {
        return LowBehind(at) || (LowBehind(at, kSide) && fingers && Dot(*fingers, axes.forward) <= -kPointsBack);
    }

    // `Takes` once for each closing. The list stays until Took() says that the lit piece goes into the hand: one that does not
    // fit leaves everything as it was.
    enum class Step : std::uint8_t { None, Opens, Takes, Closes };

    // Once per frame, on the clock of the headset's frames. `allowed` is that nothing else has the hands or the view.
    Step Follow(std::uint64_t now, const std::optional<Pose>& head, const ListHand& hand, bool allowed) {
        if (!allowed || now < last_ || now - last_ > kGapMs) {
            const bool was = open_;
            *this = {};
            last_ = now;
            return was ? Step::Closes : Step::None;
        }
        if (now - last_ > 100) path_.reset();
        last_ = now;
        const auto axes = head ? FloorAxesOf(*head) : std::nullopt;
        if (!axes || !hand.at) {
            path_.reset();
            rests_ = mark_at_ = std::nullopt;
            return open_ ? Close(now, hand) : Step::None;
        }
        if (hand.tracked) seen_ = now;
        const auto place = PlaceOf(*head, *axes, *hand.at, 1);
        if (open_) {
            // A grip begun out of sight can still finish on return. A new grip at the
            // holster belongs to the draw, even if it closes on the first frame there.
            const bool at_hip = hand.tracked && HipDraw::AtHip(*head, *hand.at);
            if (!at_hip || closing_) {
                if (const auto step = Close(now, hand); step != Step::None) return step;
                if (closing_ || !hand.tracked || (!at_hip && place.ahead <= -kFront)) return Step::None;
            }
            open_ = false;
            return Step::Closes;
        }
        // A hand that brought something here and let it go comes to the front first. So a piece stowed low on the back, or a gun
        // put away beside it, is not followed by a list.
        if (!hand.free) came_empty_ = false;
        else if (hand.tracked && place.ahead > -kFront) came_empty_ = true;
        MeasureSpeed(now, *hand.at - head->position);
        const bool empty = came_empty_ && hand.grip <= kOpen && hand.index <= kOpen;
        const bool short_reach = ShortReach(now, hand, place, *axes, empty);
        if (!empty || !(speed_ < kSpeed) || !seen_ || now - *seen_ > kBlindMs || !Reaches(place, *axes, hand.fingers)) {
            rests_.reset();
        } else if (!rests_) rests_ = now;
        if (!short_reach && (!rests_ || now - *rests_ < kRestMs)) return Step::None;
        path_.reset();
        rests_.reset();
        open_ = opened_hand_ = true;
        return Step::Opens;
    }
    void Took() { open_ = came_empty_ = false; }
    bool open() const { return open_; }

private:
    // Only a tracked stroke earns the shorter reach. Check travel in the room too, so leaning over a hand or
    // turning the head cannot substitute for moving it back. Leave the old deep reach available out of sight.
    static constexpr std::uint64_t kSpeedWindowMs = 20;
    struct Pause {
        std::uint64_t since;
        float from, farthest;
        bool moving = false;
    };
    struct Path {
        std::uint64_t start;
        Vec3 hand, forward;
        bool crossed = false;
        std::optional<Pause> rest;
    };
    bool ShortReach(std::uint64_t now, const ListHand& hand, FromEyes at, const FloorAxes& axes, bool empty) {
        constexpr float kShort = .16f;  // clear of the holster, which ends at 14 cm
        constexpr float kStill = .15f;  // a slow arm swing can spend 200 ms below the old speed limit at its far end
        constexpr std::uint64_t kPauseMs = 200, kStrokeMs = 900;
        if (!empty || !hand.tracked || !hand.fingers) {
            path_.reset();
            return false;
        }
        if (at.ahead >= 0) path_ = Path{now, *hand.at, axes.forward, false, {}};
        if (!path_) return false;
        if (at.ahead > -kFront) {
            if (path_->crossed) path_.reset();
            return false;
        }
        if (now - path_->start > kStrokeMs || !(Dot(*hand.fingers, axes.forward) <= -kPointsBack)) {
            path_.reset();
            return false;
        }
        if (at.ahead > -kShort) path_->crossed = true;
        const float back = Dot(path_->hand - *hand.at, path_->forward);
        if (!(speed_ < kStill) || !path_->crossed || !(at.ahead <= -kShort && at.out >= .10f && at.out <= kSide &&
            at.up >= -.73f && at.up <= -.40f && back >= .14f)) {
            path_->rest.reset();
            return false;
        }
        // A slow walking swing can stay below the speed limit while it rounds the back of its arc.
        // Ignore the speed sample that brought the hand here. Count travel along the stroke only.
        constexpr float kMoving = .08f, kSwing = .010f, kReturn = .003f;
        if (!path_->rest) path_->rest = Pause{now, back, back};
        auto& pause = *path_->rest;
        const auto elapsed = now - pause.since;
        pause.farthest = std::max(pause.farthest, back);
        if (elapsed >= kSpeedWindowMs && speed_ > kMoving) pause.moving = true;
        if (elapsed < kPauseMs) return false;
        const float returning = pause.farthest - back;
        if (!pause.moving || returning <= kReturn || pause.farthest - pause.from + returning <= kSwing) return true;
        pause = {now, back, back};
        return false;
    }

    // A closing asks once, and only while the cameras see the hand: the game gives nothing to one that it has lost.
    Step Close(std::uint64_t now, const ListHand& hand) {
        if (hand.grip <= kOpen) {
            opened_hand_ = true;
            closing_.reset();
        } else if (hand.grip >= kClosed && opened_hand_) {
            opened_hand_ = false;
            closing_ = now;
        }
        if (closing_ && now - *closing_ > kWaitMs) closing_.reset();
        if (!closing_ || !hand.tracked) return Step::None;
        closing_.reset();
        return Step::Takes;
    }
    // Over a few frames, so that two poses close together do not make a speed out of the noise of one.
    void MeasureSpeed(std::uint64_t now, Vec3 from_head) {
        if (!mark_at_) {
            mark_ = from_head;
            mark_at_ = now;
            speed_ = kSpeed;
        } else if (now - *mark_at_ >= kSpeedWindowMs) {
            speed_ = Length(from_head - mark_) * 1000 / static_cast<float>(now - *mark_at_);
            mark_ = from_head;
            mark_at_ = now;
        }
    }

    std::uint64_t last_ = 0;
    std::optional<Path> path_;
    std::optional<std::uint64_t> seen_, rests_, mark_at_, closing_;
    Vec3 mark_{};
    float speed_ = kSpeed;
    bool open_ = false, opened_hand_ = false, came_empty_ = false;
};

// The right stick on the list. It is the list's from the opening until it has been centred after the closing, so that the push of
// the last row turns nobody. A push that was already there when the list opened moves nothing.
class ListStick {
public:
    static constexpr float kCentre = .3f, kPush = .65f;
    static constexpr std::uint64_t kAgainMs = 400, kEveryMs = 150;

    // Rows to go, down positive. Up and down only: a push to the side is nothing here.
    int Follow(std::uint64_t now, float x, float y, bool open, bool available) {
        // An inactive action reports zero even when the thumb is still on the last row.
        const bool valid = available && std::isfinite(x) && std::isfinite(y);
        const bool centred = valid && std::hypot(x, y) <= kCentre;
        if (!valid || (open && !open_)) armed_ = false;
        open_ = open;
        if (centred) armed_ = true, next_.reset();
        owns_ = open || (owns_ && !centred);
        if (!open || !armed_) return 0;
        const int way = std::abs(y) >= kPush && std::abs(y) > std::abs(x) ? (y > 0 ? -1 : 1) : 0;
        if (!way) return 0;
        if (next_ && way == way_ && now < *next_) return 0;
        next_ = now + (next_ && way == way_ ? kEveryMs : kAgainMs);
        way_ = way;
        return way;
    }
    bool owns() const { return owns_; }

private:
    std::optional<std::uint64_t> next_;
    int way_ = 0;
    bool open_ = false, armed_ = false, owns_ = false;
};

// The lit row after a step: no farther than the first and the last, and still there when the list has become shorter.
inline unsigned ListRow(unsigned lit, int step, unsigned total) {
    if (!total) return 0;
    const auto to = static_cast<long long>(std::min(lit, total - 1)) + step;
    return static_cast<unsigned>(std::clamp<long long>(to, 0, total - 1));
}

}  // namespace core
