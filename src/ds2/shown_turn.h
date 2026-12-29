// The stick turn as the headset gets it: evened out for the mod's own frames, counted, and written to the log one turn at a time.
#pragma once

#include <openxr/openxr.h>

#include <mutex>
#include <optional>
#include <string>

#include "core/even_turn.h"
#include "core/json.h"
#include "core/turn_steps.h"

namespace ds2 {

class ShownTurn {
public:
    void Reset() {
        const std::lock_guard lock(lock_);
        turn_ = {}, steps_ = {}, look_ = {};
    }
    // Once for each head that is sent while his turns are smooth.
    void Turned(XrTime display, float heading) {
        const std::lock_guard lock(lock_);
        turn_.Turned(display, heading);
    }
    // Degrees that the picture seen at `seen` lacks for an even turn.
    float Of(XrTime seen, const core::EvenTurn::Moment& picture) {
        const std::lock_guard lock(lock_);
        look_ = turn_.At(seen, picture);
        return look_ ? look_->turn : 0;
    }
    // That picture goes to the headset, turned by `given`. With OFXR that is one picture of each pair, and it makes the others.
    // Gives the log's line of a turn that is over.
    std::string Shown(XrTime seen, XrDuration refresh, float given) {
        const std::lock_guard lock(lock_);
        if (!look_) return {};
        look_->turn = given;
        return steps_.Shown(seen, refresh, *look_);
    }

    std::string Text() const {
        const std::lock_guard lock(lock_);
        const auto& sums = steps_.sums();
        std::string cycles;
        for (const auto count : sums.cycles) cycles += (cycles.empty() ? "[" : ", ") + std::to_string(count);
        return core::Json().Add("pictures", sums.pictures).Add("stood", sums.stood).Add("uneven", sums.uneven)
            .Add("drawn_stood", sums.drawn_stood).Add("drawn_uneven", sums.drawn_uneven)
            .Add("turned_millidegrees", sums.turned).Raw("refreshes", cycles + "]").Add("delay_ms", turn_.delay() * 1000).Text();
    }

private:
    mutable std::mutex lock_;
    core::EvenTurn turn_;
    core::TurnSteps steps_;
    std::optional<core::EvenTurn::Look> look_;
};

}  // namespace ds2
