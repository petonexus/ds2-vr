// How long One eye may draw both eyes (own.relief, ds2/one_eye.h). With both it costs the card what Sharper all over costs, for the larger DLSS is the same,
// and with one 5.7 ms a pair less (MEASURED, S027, trial 1). So both eyes from the start, one after a run of late pairs on a full card, and both
// again once they would fit with room to spare, by what they cost last: one short try. Never to and fro: some seconds between two changes, and longer after each way back
// that did not hold. The drawn eye must not grow meanwhile (core/pair_share.h), or the room that this waits for would never come.
// Played over the fight of his test of 26 December (57 s): 29.6 pairs a second in place of 27.4 with both eyes, one change (CALCULATED). Over 21 minutes of that
// session 9 changes, 24 s apart at the least, and one eye for 86 % of the time, for his card has no room for both there: they fit in a third of the pairs.
// Where both only just fit they stay, but do not come back: open-ground at 90 Hz takes 28.0 ms of the 26.7 that kRoom allows, with no pair late (MEASURED,
// S020, trial 2). .82 for kRoom gave no more of both over that session, and changes 6 s apart.
#pragma once

#include <algorithm>
#include <cmath>
#include <utility>

namespace core {

class Relief {
public:
    // Judged by blocks of pairs of one kind, .8 seconds each. Pairs of the other kind in between say nothing, nor do the first after a change, nor those that
    // have both eyes for what he does.
    static constexpr unsigned kBlock = 24, kWarm = 4;
    static constexpr unsigned kLates = 2;                    // blocks in a row, so that one stop of the game counts for nothing
    static constexpr double kLate = .034, kOne = .5;         // of a pair's time: late in the mean of a block, and the most that one pair counts for (core/resting_arm.h)
    static constexpr float kFull = .78f;                     // Windows counts 82 to 84 % for a card that is full (core/pair_share.h). Below this it is not the card that is late
    static constexpr double kRoom = .80;                     // of a pair's time, by the same count: what both eyes may cost for the way back
    static constexpr double kBetween = 4;                    // seconds between two changes, at least
    static constexpr double kSettles = 1.5;                  // seconds of one kind until the card's work, a mean over one, is that of the new kind alone
    static constexpr double kLeast = .003, kMost = .008;     // seconds of the card that both eyes cost more: what is measured at the change is held between these
    static constexpr double kPatience = 4, kLongest = 60;    // seconds of room before the way back, and at most, after ways back that did not hold
    static constexpr double kHeld = 20;                      // seconds that a way back has to hold

    // Once for each pair that is shown. `now`: seconds; `turn`: those that a pair has, or 0 where nobody knows; `both`: this one is drawn with both eyes;
    // `counts`: not for a reason of its own, as a quick hand; `busy`: the part of the last second in which the card worked, below 0 where nobody knows (ds2/share_watch.h).
    void Pair(double now, double turn, bool both, bool counts, float busy) {
        const double took = now - std::exchange(last_, now);
        if (both != both_ || took > 1) both_ = both, run_ = 0, since_ = now, Clear();  // another kind, or a menu, a scene or a load between the two
        if (++run_ <= kWarm || !(turn > 0) || both == one_ || !counts) return;
        over_ += std::clamp(took / turn - 1, -kOne, kOne), all_ += took;
        if (++count_ < kBlock) return;
        const double mean = all_ / kBlock, cost = busy * mean;
        const bool late = std::min(over_ / kBlock, mean / turn - 1) > kLate;
        Clear();
        one_ ? AndBack(now, turn, busy < 0 ? -1 : cost) : AndAway(now, late && !(busy >= 0 && busy < kFull), cost);
    }

    bool one() const { return one_; }          // the next pairs are to be drawn with one eye
    unsigned changes() const { return changes_; }
    double patience() const { return patience_; }

private:
    void Clear() { count_ = 0, over_ = all_ = 0; }
    void Change(double now, bool one) { one_ = one, changed_ = now, ++changes_, lates_ = 0, calm_ = -1, saves_ = 0; }

    void AndAway(double now, bool late, double cost) {
        lates_ = late ? lates_ + 1 : 0;
        if (late) cost_ = cost;
        if (now - changed_ > kHeld) patience_ = kPatience;
        if (lates_ < kLates || now - changed_ < kBetween) return;
        if (changes_ && now - changed_ <= kHeld) patience_ = std::min(kLongest, 2 * patience_);
        Change(now, true);
    }

    void AndBack(double now, double turn, double cost) {
        if (now - since_ < kSettles) return;   // the work of the other kind is still in the count
        if (cost < 0) { calm_ = -1; return; }  // nobody knows what both would cost, so they are not tried
        if (!saves_) saves_ = cost_ > 0 ? std::clamp(cost_ - cost, kLeast, kMost) : kMost;
        if (cost + saves_ > kRoom * turn) { calm_ = -1; return; }
        if (calm_ < 0) calm_ = now;
        if (now - calm_ >= patience_ && now - changed_ >= kBetween) Change(now, false);
    }

    bool one_ = false, both_ = true;
    unsigned run_ = 0, count_ = 0, lates_ = 0, changes_ = 0;
    double last_ = -1e9, changed_ = -1e9, since_ = -1e9, calm_ = -1;  // since_: when this kind of pairs began, calm_: since when there is room, below 0: there is none
    double over_ = 0, all_ = 0;                        // of this block: what its pairs took too long, each clamped, in parts of a pair's time, and the seconds of all
    double cost_ = 0, saves_ = 0;                      // seconds of the card: a pair with both eyes when it was late last, 0 or less: not known, and what one eye saves
    double patience_ = kPatience;
};

}  // namespace core
