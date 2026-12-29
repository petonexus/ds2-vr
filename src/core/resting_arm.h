// Whether an arm that rests in view may still ask for both eyes (own.near, ds2/one_eye.h). A pair with both costs the card 5.7 ms more than one with one eye
// and 2.1 more than the crisper middle (MEASURED, S027, trial 1). Where that makes the pairs late for a while, the arm gives way, once, and until
// it has really gone. Not until the pairs are in time again: one eye alone makes them so, and the two kinds would take turns before his eyes.
#pragma once

#include <algorithm>
#include <utility>

namespace core {

class RestingArm {
public:
    // Two blocks in a row, 1.6 seconds, so that a new arm has its clean outline first and one stop of the game counts for nothing. In the fight of his test
    // of 26 December, 7 to 26 s of arms with .1 to .6 s between them, that leaves 11 % of the pairs with both eyes instead of 47 (CALCULATED from its motion log).
    static constexpr unsigned kBlock = 24, kBlocks = 2;
    static constexpr unsigned kWarm = 4;     // pairs after a change of the kind that say nothing: another size, and work of the pairs before
    static constexpr double kLate = .034;    // of a pair's time, in the mean of a block: 29 pairs a second where there should be 30. Over a fight with an arm in view
                                             // half of the time that is half a pair, and less is not worth its outline
    static constexpr double kOne = .5;       // the most that one pair counts for. One refresh too late is a third
    static constexpr double kGone = 1;       // seconds out of view, in one go

    // Once for each pair. `now`: seconds; `turn`: those that a pair has, or 0 where nobody knows; `seen`: an arm is in view; `both`: this pair is drawn with
    // both eyes, and for nothing else.
    void Pair(double now, double turn, bool seen, bool both) {
        const double took = now - std::exchange(last_, now);
        if (seen) seen_at_ = now;
        else if (now - seen_at_ >= kGone) run_ = count_ = late_ = 0, over_ = all_ = 0, gives_way_ = false;
        run_ = both ? run_ + 1 : 0;
        if (run_ <= kWarm || !(turn > 0)) return;
        over_ += std::clamp(took / turn - 1, -kOne, kOne), all_ += took / turn - 1;
        if (++count_ < kBlock) return;
        // Both: one stop makes the whole time long, and pairs that come unevenly, one early and two late, only the clamped one.
        late_ = std::min(over_, all_) > kLate * kBlock ? late_ + 1 : 0;
        count_ = 0, over_ = all_ = 0;
        gives_way_ |= late_ >= kBlocks;
    }

    bool gives_way() const { return gives_way_; }

private:
    double last_ = -1e9, seen_at_ = -1e9;
    double over_ = 0, all_ = 0;  // what the pairs of this block took too long, in parts of a pair's time: each clamped, and all of it
    unsigned run_ = 0, count_ = 0, late_ = 0;
    bool gives_way_ = false;
};

}  // namespace core
