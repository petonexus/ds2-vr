// A single, explicit measurement in the VR panel. Use the same axes as OpenArms.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

#include "core/arm_reach.h"
#include "core/hand_signs.h"
#include "core/head_sample.h"
#include "core/made_frame.h"
#include "core/open_arms.h"

namespace core {

class MeasureArms {
public:
    enum class Step { Idle, Spread, Hold, Tracking, Expired, Done };
    Step step() const { return step_; }
    bool active() const { return step_ == Step::Spread || step_ == Step::Hold || step_ == Step::Tracking; }
    void Start(std::uint64_t now) {
        *this = {};
        step_ = Step::Spread;
        start_ = last_ = now;
    }

    // Let a player get into a comfortable pose first. A missing hand, a slow frame or
    // a hand still travelling restarts only the one-second sample, never the deadline.
    std::optional<ArmReach> Follow(std::uint64_t now, const std::optional<EyePair>& eyes, const Grips& hands, bool released) {
        if (!active()) return {};
        if (now < last_ || now - start_ >= 15'000) {
            step_ = Step::Expired;
            return {};
        }
        const bool gap = now - last_ > 125;
        const bool fresh = now != last_;
        last_ = now;
        const auto orientation = eyes ? HeadOrientation(*eyes) : std::nullopt;
        if (!orientation || !hands[0] || !hands[1]) {
            step_ = Step::Tracking;
            return {};
        }
        const Pose head{*orientation, (eyes->left.position + eyes->right.position) * .5f};
        const auto axes = FloorAxesOf(head);
        const bool holding = step_ == Step::Hold && !gap;
        step_ = Step::Spread;
        if (!axes || !released) return {};
        std::array<Vec3, 2> at;
        for (std::size_t i = 0; i != 2; ++i) {
            const auto p = PlaceOf(head, *axes, hands[i]->position, i);
            if (!(p.out >= ArmReach::kMin / 100.f - .001f && p.out <= ArmReach::kMax / 100.f + .001f &&
                  p.up >= -.45f && p.up <= .10f && std::abs(p.ahead) <= .30f)) return {};
            if (i == 1 && OpenArms::InListZone(p)) {
                step_ = Step::Tracking;  // The panel asks the player to bring the controllers slightly forward.
                return {};
            }
            at[i] = {p.out, p.up, p.ahead};
        }
        // Facing away from the panel, one controller comes forward and the other goes back.
        if (std::abs(at[0].z - at[1].z) > .25f || std::abs(at[0].y - at[1].y) > .25f) return {};
        step_ = Step::Hold;
        if (!holding || Length(at[0] - first_[0]) > .045f || Length(at[1] - first_[1]) > .045f) {
            first_ = at;
            since_ = now;
            count_ = 0;
            sum_ = {};
        } else if (!fresh) return {};
        ++count_;
        for (std::size_t i = 0; i != 2; ++i) sum_[i] += at[i].x;
        if (now - since_ < 1000) return {};
        ArmReach reach;
        for (std::size_t i = 0; i != 2; ++i) reach.cm[i] = static_cast<int>(std::lround(sum_[i] * 100 / count_));
        step_ = Step::Done;
        return reach;
    }

private:
    Step step_ = Step::Idle;
    std::uint64_t start_ = 0, since_ = 0, last_ = 0;
    std::array<Vec3, 2> first_{};
    std::array<double, 2> sum_{};
    unsigned count_ = 0;
};

}  // namespace core
