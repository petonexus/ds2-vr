// The part of its size at which the game draws each eye, from how much of the time the card works. More of it is a sharper picture,
// and too much of it is a pair that comes late, which the eye sees far sooner. So it goes up one step after seconds of room, only when
// the next step would still leave room, and comes down at once, as far as it has to, while the pairs are still in time.
// Its square is the part of a whole eye's pixels. Past 1 it goes on for an eye that can be wider than its tile (ds2/one_eye.h, LoneSize).
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace core {

class PairShare {
public:
    PairShare() = default;
    static constexpr float kLeast = .8f, kStep = .025f;  // minimum scale and adjustment step
    static constexpr float kMost = 1.2248f;               // half as many pixels again
    // Of the time between two pairs. A step up costs at most 6.5 % of the card's work, so one that is taken below kRoom ends well
    // below kFull: nothing goes up and down in turn. Windows counts 82 to 84 % for a card that is full (MEASURED, his session of 25 December:
    // 660 seconds of it, one above), so the room ends before that.
    static constexpr float kRoom = .79f, kFull = .88f;
    // One pair's work is up to a fifth more than the next one's, and one late pair has many causes. In that session six of seven steps down came
    // from one late pair while the card had worked 71 to 78 % of that second. So the work is weighed over a while, and late pairs count in a row.
    static constexpr double kWeighs = .25;                 // seconds
    static constexpr unsigned kLateOnes = 3;
    static constexpr double kPatience = 3, kLongest = 30;  // seconds of room before a step up, and at most, after steps that had to be taken back
    static constexpr double kSettles = .2;                 // seconds until the card's work shows the last change
    static constexpr double kGap = .5;                     // nothing seen for as long: a menu, a scene or a stop

    // What the player chose is the least. The most is all of it; below the least there is nothing to find, and the share is that.
    void Limit(float most, float least = kLeast) {
        most_ = std::clamp(most, .5f, kMost), least_ = std::clamp(least, .5f, most_);
        share_ = std::clamp(share_, Least(), most_);
    }
    // At `from`, or at the least: what held before is the best guess, and each step on the way there would be a change that he sees.
    void Begin(float most, float least, float from = 0) { *this = PairShare(leaps_), Limit(most, least), share_ = std::clamp(from, Least(), most_); }  // (also for a card that he gave less)

    // A way up in one go: after the same seconds of room, to the largest share whose work would leave some, were all of the work to go with the pixels.
    // Part of it does not, so that is never too much. In his 19 seconds of 26 December it got from 80 to 85 % in steps, with the card at 60 % (his log).
    void Leaps(bool on) { leaps_ = on; }

    // After each pair, or a few times a second. `work` is the part of the time since the last call in which the card worked, `late`
    // whether a pair took longer than its turn. Returns the share for the next pairs. Not called while nothing or something else
    // than pairs is drawn: the share stays.
    float See(double now, float work, bool late) {
        if (!(now > last_)) return share_;
        if (now - last_ > kGap) quick_.reset(), late_ones_ = 0, Wait(now);
        const double since = now - std::exchange(last_, now);
        if (!std::isfinite(work)) return share_;
        work = std::clamp(work, 0.f, 1.f);
        quick_ = quick_ ? *quick_ + (work - *quick_) * static_cast<float>(1 - std::exp(-since / kWeighs)) : work;
        late_ones_ = late && work >= kRoom ? late_ones_ + 1 : 0;
        peak_ = std::max(peak_, *quick_);
        if (now - changed_ < kSettles) {
            peak_ = 0;  // still the work of the size before
            return share_;
        }
        // Late pairs in a row count by themselves, unless the card rested in one: then it has another cause. One alone counts on a full card.
        const float load = late_ones_ >= kLateOnes ? std::max(work, *quick_) : *quick_;
        if (load >= (late ? kRoom : kFull) && share_ > Least()) {
            // Down to where there is room, for the work grows with the pixels. Never by less than a step.
            // More than a whole eye's pixels go at once with a late pair: a full card does not say by how much it is too full.
            const float fits = std::min(share_ * std::sqrt(kRoom / load), late && share_ > 1 ? 1.f : share_);
            share_ = std::max(Least(), std::min(share_ - kStep, fits));
            patience_ = now - rose_ < 2 * kPatience ? std::min(kLongest, 2 * patience_) : patience_;
            Changed(now);
            return share_;
        }
        if (*quick_ >= kRoom) Wait(now);
        if (now - calm_ < patience_ || share_ >= most_) return share_;
        const auto after = [&](float share) { return std::min(most_, share + kStep); };
        const auto fits = [&](float share) { return peak_ * (share / share_) * (share / share_) < kRoom + .02f; };
        float next = after(share_);
        if (!fits(next)) {
            Wait(now);
            return share_;
        }
        while (leaps_ && next < most_ && fits(after(next))) next = after(next);
        if (now - rose_ > 2 * kLongest) patience_ = kPatience;
        share_ = next;
        rose_ = now;
        Changed(now);
        return share_;
    }

    float share() const { return share_; }

private:
    explicit PairShare(bool leaps) : leaps_(leaps) {}
    float Least() const { return std::min(least_, most_); }
    void Wait(double now) { calm_ = now, peak_ = 0; }
    void Changed(double now) { changed_ = now, Wait(now); }

    float share_ = kLeast, least_ = kLeast, most_ = 1;
    double last_ = -1e9, changed_ = -1e9, rose_ = -1e9, calm_ = -1e9;
    double patience_ = kPatience;
    std::optional<float> quick_;
    float peak_ = 0;  // of quick_, since calm_
    unsigned late_ones_ = 0;
    bool leaps_ = false;
};

}  // namespace core
