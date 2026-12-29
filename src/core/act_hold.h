// A jump and a climb onto an edge fold the body of the game: its knees bend as it lands and as it pulls itself up, and its camera
// goes down with its head. In a headset the view fell for two to three seconds and the trunk came up into it (23 December 2026,
// voice 45:17 to 46:03). So the eyes stay as high over the body's root as they stood when the act began, until the body stands again.
#pragma once

#include <algorithm>
#include <optional>

namespace core {

class ActHold {
public:
    // Unknown is a frame that says nothing, as between a landing and the walk after it. Ends is a ride, a ladder or a rest.
    enum class Step { Unknown, Ends, Walks, Jumps, Climbs };

    // Once per frame, in metres over the root and in seconds. `native` is where the game has the eyes, if its camera is over the
    // body, and `stood` where they were on foot a moment ago, if he did not crouch. `crouches` says that the game has the player in
    // its crouched stance, which only he asks for: the view goes down with that at once. Gives the height to keep, if any.
    std::optional<double> Follow(Step step, std::optional<double> native, std::optional<double> stood, bool crouches, double now) {
        const double passed = std::clamp(now - last_, 0., .1);
        last_ = now;
        const bool acts = step == Step::Jumps || step == Step::Climbs;
        if (acts) {
            if (!level_ && stood && !crouches) level_ = stood, folded_ = false;
            acted_ = now;
            there_ = 0;
        }
        if (step == Step::Ends || crouches || now - acted_ > kSettles) level_.reset();
        if (!level_) return {};
        if (step == Step::Unknown) return {};
        // It can still stand as the feet touch the ground, and fold after that.
        there_ = !acts && native && *native >= *level_ - kThere ? there_ + passed : 0;
        if (there_ >= kStands) {
            level_.reset();
            return {};
        }
        folded_ = folded_ || step == Step::Climbs || !native || *native < *level_ - kFolds;
        return std::max(*level_, native.value_or(*level_));
    }
    bool on() const { return level_.has_value(); }
    // Whether the body has folded in this act, and has not stood up since. Only the hands are to be seen then.
    bool folded() const { return level_ && folded_; }

private:
    static constexpr double kThere = .05, kFolds = .12;    // metres
    static constexpr double kStands = .35, kSettles = 2.5;  // seconds that it stands, and the most after the act

    std::optional<double> level_;
    double last_ = -1, acted_ = -1e9, there_ = 0;
    bool folded_ = false;
};

}  // namespace core
