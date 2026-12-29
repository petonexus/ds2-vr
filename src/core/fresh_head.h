// One camera for each head, while a frame generator takes the pairs. Its headset loop runs once in three pulses, about 30 times
// a second, and sends one head each time. The game drew 40 pairs in that second: some with the head of the loop before last, and
// one in four for nothing. A steady turn then moved by no step, one or two, and the walk with it. Seconds of one clock.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace core {

// When the next head should have come. The headset loop runs only for a new pair, so a camera that waited for its head longer
// than the usual loop would hold that loop too: a pair that is ready just too late would keep both at four pulses in place of three.
class UsualLoop {
public:
    static constexpr double kLongest = .050, kLate = .004;

    // A head goes out now. Zero while no loop was measured: nothing waits then.
    double Next(double now, double pulse) {
        const double loop = now - last_;
        last_ = now;
        seconds_ = 0;
        if (!(pulse > 0) || !(loop > 0) || loop > .2) return 0;
        loops_[count_++ % loops_.size()] = std::max(1, static_cast<int>(std::lround(loop / pulse)));
        seconds_ = Usual() * pulse;
        return now + std::min(kLongest, seconds_ + kLate);
    }

    double seconds() const { return seconds_; }  // of the usual loop, or zero

private:
    // The shortest fifth of the last second does not count: after a late loop OFXR makes a short one, and a head expected that early
    // never comes. No more than a fifth, so that a loop this rule held up itself does not become the usual one.
    int Usual() const {
        auto sorted = loops_;
        const auto known = std::min(count_, sorted.size());
        const auto pick = known / 5;
        std::nth_element(sorted.begin(), sorted.begin() + pick, sorted.begin() + known);
        return sorted[pick];
    }

    double last_ = 0, seconds_ = 0;
    std::array<int, 30> loops_{};
    std::size_t count_ = 0;
};

class FreshHead {
public:
    // A wait that ends with no new head costs a pair. Some do, after a hitch. Many together say that a pair takes just about one
    // loop, or that the game cannot finish a picture until its next camera has run: then the game waits for no head for a while.
    // A second at first, since a handful of hitches looks the same, and twice as long each time that nothing got better. A loaded PC
    // finishes some pictures in time and others just too late: more than one wait in nine in vain is too many.
    static constexpr int kInVain = 8, kMost = 20, kGood = 90;
    static constexpr double kRest = 1, kLongestRest = 10;
    // Even then no more pairs than loops, or hardly more: what the game draws ahead takes the card from the frame generator, whose
    // loops come late, so that every new try ends in vain. On 22 December 2026 that lasted 66 seconds: 38 pairs for 24 loops.
    static constexpr double kPace = .94;

    // How much longer the camera should wait: for a head other than the one it drew last, and for its turn, one usual `loop` after
    // the last camera. Zero: draw now.
    double Left(double now, std::uint64_t head, double until, double loop = 0) const {
        if (!head) return 0;
        const double turn = now >= at_ ? std::max(0., at_ + kPace * std::min(loop, UsualLoop::kLongest) - now) : 0;
        if (now < rest_until_) return turn;
        if (head != drawn_) return 0;
        const double left = until - now;
        return left > 0 && left <= UsualLoop::kLongest ? std::max(left, turn) : turn;
    }

    // The camera draws with this head. `waited`: it had stood still for it.
    void Draw(double now, std::uint64_t head, bool waited) {
        waited = waited && now >= rest_until_;
        if (waited && head == drawn_) vain_ += kInVain;
        if (waited && head != drawn_) {
            vain_ = std::max(0, vain_ - 1);
            if (++good_ >= kGood) rest_ = kRest;
        }
        if (vain_ >= kMost) {
            vain_ = kMost - kInVain;  // the first wait in vain ends the new try
            good_ = 0;
            rest_until_ = now + rest_;
            rest_ = std::min(2 * rest_, kLongestRest);
        }
        drawn_ = head;
        at_ = now;
    }

private:
    std::uint64_t drawn_ = 0;
    int vain_ = 0, good_ = 0;
    double at_ = 0, rest_ = kRest, rest_until_ = 0;
};

}  // namespace core
