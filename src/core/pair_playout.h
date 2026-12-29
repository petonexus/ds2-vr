// Which moment each refresh of the headset shows, while the mod makes the frames between the game's pairs.
//
// A pair can be shown once the card is done with it. At 28 pairs a second that came two, three or four refreshes after the last
// one in 9, 65 and 26 % of them (the headset session of 22 December 2026), although the game drew them nearly evenly: 35 ms do not
// go into refreshes of 11. Frames placed by the last pair's arrival then stood still 7.5 times a second and jumped as often.
// So a clock of its own goes from pair to pair at the headset's pace, just so far behind that the next one is nearly always there.
// Where it is not, everything goes on for one refresh more as it went. In his sessions of 23 and 24 December 2026 the world stood still
// 0.6 to 0.8 times a second, for a pair that came a refresh too late, and leapt with the next. With that refresh 0.05 to 0.2 are left.
//
// All times are in seconds. A pair's `drawn` is when its camera was taken, a `display` when a refresh is seen. The two clocks run
// alike and may start anywhere.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numeric>

namespace core {

class PairPlayout {
public:
    struct Moment {
        float part = 1;     // of the way from the pair before to the newer one. Over 1: on beyond it, by a refresh at most
        bool plain = true;  // the newer pair's own picture, as it is
    };

    // The card is done with the next pair, in time for the refresh at `display`. `usual`: from one pair to the next at the pace that
    // the game is held to.
    void Came(double drawn, double display, double refresh, double usual) {
        const double span = drawn - last_;
        const bool joined = last_ > 0 && span > 0 && span <= kLongest;
        if (joined && refresh > 0) {
            // How far behind the clock had to be to have had the pair before until now, and how late the card was.
            const auto at = count_++ % kPairs;
            behind_[at] = display - refresh - last_;
            late_[at] = display - drawn;
            spans_[at] = span;
            const auto known = std::min(count_, kPairs);
            // A hitch or two in the last second are not waited for. Nor is a game that is much too slow: that would only add delay.
            const double late = Usual(late_, known), even = late + Ranked(spans_, known, known / 2) - refresh;
            aim_ = std::min({Ranked(behind_, known, known - 1 - 2 * known / kPairs), late + usual, even + kWait});
            if (count_ == 1) delay_ = aim_;
        }
        last_ = drawn;
        if (!joined) at_ = drawn;  // a stop, a cut or a loading screen: nothing moved from one to the other
    }

    // Without it nothing goes on past the newest pair, and the clock comes round at up to 2.5 times its pace, as until 25 December 2026.
    void GoOn(bool on) { goes_on_ = on; }

    // On to the refresh at `display`. The same one again changes nothing.
    void Turn(double display, double refresh) {
        const double passed = display - display_;
        if (passed < 0) display_ = display;  // it was told too late a time once: go on from here
        if (!(refresh > 0) || !(passed > 0)) return;
        display_ = display;
        refresh_ = refresh;
        if (!count_ || passed > kLongest) {
            at_ = std::min(std::max(at_, display - delay_), last_);
            return;
        }
        // More than a refresh too far behind is left from a slow stretch, not kept for uneven pairs: that comes back sooner.
        delay_ += std::clamp(aim_ - delay_, (delay_ - aim_ > refresh ? -.15 : -.02) * passed, .1 * passed);
        // Never back and never standing: what is out of step comes round at a pace that is not noticed. A quicker one after a late pair
        // (2.5 until 25 December 2026) was out of pairs again at once: in his roughest session that made twice as many stops.
        const double off = display - delay_ - at_ - passed;
        constexpr double slowest = .6;
        const double next = at_ + passed * std::clamp(1 + .3 * off / refresh, slowest, goes_on_ ? 1.3 : 2.5);
        // A camera within 1/20 of a refresh still counts as on the same tick (PairPhase). If the first prediction
        // would reach the one-tick limit to that precision, keep the rest for a second late tick. Shorter predictions
        // keep their pace. The wider snap window in Between is for showing the actual pair, not for slowing down.
        const double phase = refresh / 20;
        const bool split = at_ < last_ + kPlain * refresh && next >= last_ + refresh - phase - 1e-9;
        const double ahead = split ? slowest * refresh : refresh;
        at_ = std::min(next, std::max(at_, last_ + (goes_on_ ? ahead : 0)));
    }

    // A pair that is shown as it is, or that the next frames start from: the clock is not before it. `pushed`: only because another
    // pair waits behind the next one. The clock was too far behind for them, and the world has made its leap: the clock stays where
    // the leap brought it, or the next pair would push it again, and so on for seconds after a loading screen.
    void Reach(double drawn, bool pushed = false) {
        if (drawn <= at_) return;
        at_ = drawn;
        if (pushed) delay_ = std::min(delay_, std::max(display_ - drawn, aim_ - kLongest));  // a wrong display time costs no more
    }
    // Frames are made towards a pair once it and the one before it each lead on from the pair before them.
    static constexpr unsigned kJoined = 2;
    // Whether the next of the `waiting` pairs takes the place of the one drawn at `shown`, the last of `joined` in a row. While frames
    // are made, that is once the clock has gone past the shown one. Without them nothing moves until the next real picture, so it
    // comes at once: after a pair that was lost, a wait for the clock stood still for two or three refreshes more. Two that wait are
    // one too many, after a hitch.
    bool Next(double shown, std::size_t waiting, unsigned joined = kJoined) const {
        return waiting > 1 || (waiting && (joined < kJoined || at_ > shown + kPlain * refresh_));
    }

    Moment Between(double before, double newer) const {
        const double span = newer - before, left = newer - at_, least = kPlain * refresh_;
        if (!(span > 0) || span > kLongest || (left < least && !(goes_on_ && left <= -least))) return {};
        return {static_cast<float>(std::clamp(1 - left / span, least / span, kFurthest)), false};
    }

    double delay() const { return delay_; }

private:
    static constexpr std::size_t kPairs = 32;  // about a second
    static constexpr double kLongest = .15;
    static constexpr double kPlain = .25;  // Snap to a real pair equally far before and after it to keep neighbouring steps even.
    static constexpr double kFurthest = 1.5;  // parts: a refresh beyond pairs that come every second one
    // The most that the clock waits beyond what pairs without any unevenness need. The hands are as much later. With 3 ms fewer than
    // 2 % of the refreshes are shown again in his session and in every part of the trials of 23 December. 6 ms left fewer still, but
    // the hands were 2 ms later in his session.
    static constexpr double kWait = .003;

    // The mean of the middle half. A refresh is long: where the card is done just at the edge of one, half of the pairs count as a whole
    // refresh later, and the middle one alone jumps by as much for a pair more or less. Of all pairs the slow ones of a loading screen
    // would count for a second.
    static double Usual(std::array<double, kPairs> values, std::size_t known) {
        const auto left_out = static_cast<std::ptrdiff_t>(known / 4), kept = static_cast<std::ptrdiff_t>(known) - 2 * left_out;
        std::sort(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(known));
        return std::accumulate(values.begin() + left_out, values.begin() + left_out + kept, 0.) / static_cast<double>(kept);
    }
    static double Ranked(std::array<double, kPairs> values, std::size_t known, std::size_t rank) {
        std::nth_element(values.begin(), values.begin() + rank, values.begin() + known);
        return values[rank];
    }

    double last_ = 0;                    // the newest pair that the card is done with
    double at_ = 0;                      // the moment shown, on the clock of `drawn`
    double delay_ = 0, aim_ = 0;         // of `at_` behind the display, and what the last pairs ask for
    double display_ = 0, refresh_ = 0;
    std::array<double, kPairs> behind_{}, late_{}, spans_{};
    std::size_t count_ = 0;
    bool goes_on_ = true;
};

// How old the head of a pair is when a refresh shows that pair or a picture made towards it, on the average of the last second: from
// the time the head was asked for. The camera looks that far ahead (xr::HeadLead).
class ShownAge {
public:
    // `age` in seconds, once for each such refresh. A stop is no age.
    void Saw(double age) {
        if (age > 0 && age < .15) mean_ += (age - mean_) / 64;
    }
    double seconds() const { return mean_; }

private:
    double mean_ = .078;  // of his session of 22 December, whose pairs stood for 5 to 8 refreshes of 90 Hz
};

}  // namespace core
