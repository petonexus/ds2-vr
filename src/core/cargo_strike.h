// A swing with a held crate becomes melee only before an enemy in reach. There are two of them. A stroke like a punch counts with the
// hand still closed as it ends, slows or has gone on for a while. A crate swung like a club, any way and out of any place, counts as
// soon as it has gone far and fast enough, also when the hand is about to open: the game's own blow flings the crate at the enemy,
// while a crate that only leaves the hand does nothing to him. So with nobody there, or nothing known about enemies, every swing
// keeps the crate, and every throw is a plain throw.
#pragma once

#include <algorithm>

#include "core/body_request.h"
#include "core/punch_motion.h"

namespace core {

// The hand as it goes past the eyes. In the headset session S011 he swung crates at 7 to 12 m/s over 1.3 to 2.1 m, from
// beside the head, back across the body and over the shoulder. In 121 s with a crate in one hand, over four recordings, nothing else
// went faster than 2.8 m/s.
class ClubSwing {
public:
    void Cancel() { *this = {}; }
    float fastest() const { return fastest_; }  // of the swing that goes on, in metres a second

    // `at` from the eyes. True from where a swing is one, until it has come to rest.
    bool Track(std::uint64_t now, Vec3 at) {
        if (!last_) last_ = at, time_ = now;
        const auto ms = now - time_;
        if (ms < 4) return Swung();  // too close together for a speed
        const float step = Length(at - *last_), speed = 1000 * step / static_cast<float>(ms);
        last_ = at;
        time_ = now;
        if (!(speed >= kRests && speed <= kLost)) way_ = fastest_ = 0;
        else way_ += step, fastest_ = std::max(fastest_, speed);
        return Swung();
    }

private:
    static constexpr float kRests = 1.2f, kFast = 4.0f, kLost = 20;  // metres a second; no arm is faster than the last
    static constexpr float kFar = .40f;
    bool Swung() const { return way_ >= kFar && fastest_ >= kFast; }
    std::optional<Vec3> last_;
    std::uint64_t time_ = 0;
    float way_ = 0, fastest_ = 0;
};

class CargoStrike {
public:
    void Cancel() {
        punch_.Cancel();
        club_.Cancel();
        pending_.reset();
        until_ = 0;
        spent_ = false;
    }

    // A swing that may still become a blow, or the blow itself.
    bool Swinging() const { return pending_ || until_; }

    // `reachable`: whether the game's blow can reach an enemy, or nothing when it cannot tell.
    bool Press(std::uint64_t now, const Pose& eyes, const GripSample& hands, CargoHold held, std::optional<bool> reachable) {
        if (held != piece_ || (last_ && (now <= last_ || now - last_ > 70))) {
            Cancel();
            piece_ = held;
        }
        last_ = now;
        const auto& palm = hands.grips[held.side];
        const auto& curl = hands.curls[held.side];
        const auto other = 1 - held.side;
        if (!palm || !hands.grips[other] || !Holds(curl) || !std::isfinite(Length(palm->position - eyes.position))) {
            Cancel();
            return false;
        }
        const auto at = palm->position - eyes.position;
        const bool swung = club_.Track(now, at);
        spent_ &= swung;
        if (until_) {
            if (now < until_) return true;
            pending_.reset();
            punch_.Cancel();
            until_ = 0;
            return false;
        }
        if (swung && !spent_ && reachable == true) {
            spent_ = true;  // one swing, one blow
            return Ask(now);
        }
        if (pending_) {
            auto& end = *pending_;
            const float speed = Length(at - end.last) / static_cast<float>(now - end.time);  // metres per ms
            end.peak = std::max(end.peak, speed);
            end.last = at;
            end.time = now;
            if (now - end.began > 250) pending_.reset(), punch_.Cancel();
            else if (reachable == true && !spent_ && (speed <= .5f * end.peak || now - end.began >= 120)) return Ask(now);
            return false;
        }
        auto fists = hands;
        fists.curls[held.side].grip = std::max(curl.grip, curl.index);
        if (punch_.Press(now, eyes, fists) && punch_.side() == held.side) {
            pending_ = Finish{now, now, at, .0014f};
            punch_.Cancel();
        }
        return false;
    }

    // The grip holds a crate, and so does the trigger alone: it is the game's own button for the hand.
    static bool Holds(const HandCurl& curl) {
        const float most = std::max(curl.grip, curl.index);
        return most >= .6f && most <= 1;
    }

private:
    bool Ask(std::uint64_t now) {
        pending_.reset();
        until_ = now + 90;
        return true;
    }

    // Where the swing has got to, and the fastest it went: a closed hand still there after it slows is a blow.
    struct Finish { std::uint64_t began, time; Vec3 last; float peak; };
    PunchMotion punch_;
    ClubSwing club_;
    CargoHold piece_{};
    std::optional<Finish> pending_;
    std::uint64_t last_ = 0, until_ = 0;
    bool spent_ = false;
};

}  // namespace core
