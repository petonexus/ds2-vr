// The coating spray in the right hand (his words of 26 December 2026: Grip holds it, the trigger sprays, on the body and on the cargo in
// the hand). The game has two ways of it, and its button for an action changes between them while he aims: ahead, as a gun shoots, and
// on himself, which mends what he carries. Here the hand says which: a can that points at his body, his back or the case in his other
// hand is for himself.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

#include "core/head_moves.h"
#include "core/pose.h"

namespace core {

// What the can points at: nothing of his, his body with what is on his back, or the case in his other hand.
enum class SprayAt : std::uint8_t { Ahead, Himself, Case };

// A single headset sample. A lowered can is still in the hand. No aim is distinct from pointing ahead.
struct SprayState {
    int at = -1;
    bool held = false, self = false, grip = false, points = false, pulls = false, fire = false, change = false;
};

class SprayHand {
public:
    static constexpr std::uint64_t kSteadyMs = 150;  // he points there for so long before the game is asked to change
    static constexpr std::uint64_t kAimMs = 250;     // the game brings the can up
    static constexpr std::uint64_t kPressMs = 100, kAnswerMs = 700;
    static constexpr int kTries = 3;  // after that the game has refused, and the next pull of the trigger sprays as it stands

    struct Keys {
        bool aim = false, change = false, fire = false;
        bool shut = false;  // this pull of the trigger waits for a change of the way, so it is not the game's, aimed or not
    };

    // `can` looks along its -Z, `other` is the case in his left hand. All in one space. `lost`: the game says that he has a case there, and
    // the headset does not see that hand. A can that pointed at the case then says nothing until the hand is back, or it points at his body:
    // a pull that waits for the change would else spray ahead (R41-58 of the review). In one and the same pull that holds also after the
    // can went over his body.
    std::optional<SprayAt> At(const Pose& head, const FloorAxes& axes, const Pose& can, const std::optional<Vec3>& other, bool lost = false) {
        constexpr float kReach = .8f, kStep = .05f, kBody = .20f, kPack = .24f, kPackBehind = .28f, kCase = .25f, kLeast = .03f;
        const float more = at_ != SprayAt::Ahead ? .08f : 0;  // so that it does not change to and fro at the edge
        const auto neck = NeckUnder(head, axes), pack = neck - axes.forward * kPackBehind, way = Rotate(can.orientation, {0, 0, -1});
        const auto beside = [&](Vec3 at, Vec3 of) {  // from an upright line between the shoulders and the hips
            const auto off = at - of;
            return Length(Vec3{off.x, off.y - std::clamp(off.y, -.80f, -.15f), off.z});
        };
        through_ = lost && (through_ || at_ == SprayAt::Case);
        auto hit = SprayAt::Ahead;
        for (float along = kLeast; along <= kReach && hit != SprayAt::Case; along += kStep) {
            const auto at = can.position + way * along;
            if (other && Length(at - *other) <= kCase + more) hit = SprayAt::Case;  // held before his chest, it is the case that he means
            else if (beside(at, neck) <= kBody + more || beside(at, pack) <= kPack + more) hit = SprayAt::Himself;
        }
        if (hit == SprayAt::Ahead && through_) return {};
        return at_ = hit;
    }

    SprayAt last() const { return at_; }  // that was known

    // Once per frame. `on_self`: the game's way now, nothing while it is not known. `wants`: whether it is to be on himself, nothing to
    // leave it as it is. `pulls`: the trigger, nothing while its controller does not say: that lets go of nothing.
    //
    // Once he has pulled for the other way, that pull sprays only after the game has changed, or he points the game's own way. A can that
    // the headset loses meanwhile opens nothing (R41-10 of the review).
    Keys Follow(std::uint64_t now, bool aims, std::optional<bool> pulls, std::optional<bool> on_self, std::optional<bool> wants) {
        const bool down = pulls.value_or(pulled_), fresh = down && !pulled_;
        pulled_ = down;
        if (!down) shut_.reset(), anyway_ = through_ = false;
        if (!aims || (since_ && now < *since_)) {
            since_.reset(), wanted_.reset(), request_.reset();
            return {.shut = shut_.has_value()};
        }
        if (!since_) since_ = now;
        if (wants != wanted_) wanted_ = wants, wanted_at_ = now;
        const bool agrees = wants && on_self && *wants == *on_self, other_way = wants && on_self && *wants != *on_self;
        const auto over = [&](bool way) { return (on_self && *on_self == way) || (wants && *wants != way); };  // changed, or no more wanted
        if (request_ && over(request_->way)) request_.reset();
        if (shut_ && over(*shut_)) shut_.reset();
        if (refused_ && over(*refused_)) refused_.reset();
        if (agrees) anyway_ = false;

        if (fresh && refused_) anyway_ = true;
        if (down && other_way && !anyway_) shut_ = *wants;
        if (other_way && !anyway_ && now - *since_ >= kAimMs && now - wanted_at_ >= kSteadyMs &&
            (!request_ || (now - request_->at >= kAnswerMs && request_->tries < kTries)))
            request_ = Request{*wants, now, request_ ? request_->tries + 1 : 1};
        if (request_ && request_->tries >= kTries && now - request_->at >= kAnswerMs) refused_ = request_->way;
        return {true, request_ && now - request_->at < kPressMs, pulls.value_or(false) && !shut_, shut_.has_value()};
    }
    // The can is out of reach of the hand for a while, but still his: a pull that waits goes on waiting.
    void Rest(std::uint64_t now) { Follow(now, false, {}, {}, {}); }

private:
    struct Request {
        bool way;
        std::uint64_t at;
        int tries;
    };
    SprayAt at_ = SprayAt::Ahead;
    std::optional<std::uint64_t> since_;
    std::optional<bool> wanted_;
    std::uint64_t wanted_at_ = 0;
    std::optional<Request> request_;           // the change that the game was asked for
    std::optional<bool> shut_, refused_;       // the way that this pull waits for, and the one that the game did not take
    bool pulled_ = false, anyway_ = false;     // a pull after a refusal sprays the way that there is
    bool through_ = false;                     // the case that he meant is out of sight since then, in this pull
};

}  // namespace core
