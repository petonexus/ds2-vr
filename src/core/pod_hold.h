// The pod in both hands while the player rocks it. The game's animation rocks it in hands of its own, so those say how the two
// hands lie on it: the player's gloves take that hold, and the pod goes where they are. It stands as the animation has it, upright,
// and turns from there as his hands turn. He closes them at his belly, nearer than the pod can come: it stays ahead of them then,
// moves as they move, and comes into them as they go ahead. Metres, in axes that stay with the room, so that a head that turns changes nothing.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

#include "core/arm_ik.h"
#include "core/cargo_hold.h"
#include "core/pose.h"

namespace core {

class PodHold {
public:
    static constexpr float kTakeMs = 350, kGiveMs = 250;  // from the animation into the hands, and back before the game stows it
    // From where the animation has it. The cord to the suit is only so long, and the chest is right behind it.
    static constexpr float kFarthest = .45f, kNearer = .08f;
    static constexpr float kJoinMs = 600;  // for a pod that had to stay ahead of the hands, once they are where it can be
    static constexpr float kSettleMs = 1000;  // the animation rocks the pod about a place and a way of its own, which these are from
    static constexpr float kArriveMs = 1500, kFollowMs = 120;  // it still brings and turns the pod when the hands take it
    static constexpr float kLostMs = 500;  // hands that the tracking loses for a moment, or a picture that stalls, keep it
    static constexpr float kMostTwist = 1.2f;  // radians about the line between the hands

    struct Hands {
        std::array<Pose, 2> grips;     // the controllers, left and right
        std::array<Pose, 2> animated;  // where they would be for the gloves to lie as the animation has these hands
        Pose pod;                      // as the animation has it, in those hands
        Quat body;                     // his body: X to its right, Y ahead, Z up
    };

    // Once per frame. `hands` only while both are known, and `holds` while the pod is theirs to rock.
    void Follow(const std::optional<Hands>& hands, bool holds, float elapsed_ms) {
        lost_ms_ = hands ? 0 : lost_ms_ + elapsed_ms;
        holds_ = holds && (hands || (holds_ && lost_ms_ <= kLostMs));
        if (holds_ && !taken_) taken_ = Taken{Multiply(Conjugate(hands->body), hands->pod.orientation), hands->body, LineOf(hands->grips), {hands->grips[0].orientation, hands->grips[1].orientation}, {}, {}};
        part_ = std::clamp(part_ + (holds_ ? elapsed_ms / kTakeMs : -elapsed_ms / kGiveMs), 0.f, 1.f);
        if (!holds_ && part_ <= 0) taken_.reset();
        if (taken_ && hands) Place(*hands, elapsed_ms);
    }

    bool holds() const { return holds_; }
    // How much of the way from the animation's place to `pod()` it has come, 0 to 1, with a soft start and end.
    float part() const { return part_ * part_ * (3 - 2 * part_); }
    const Pose& pod() const { return pod_; }
    // Where the controllers would be for the gloves to lie on the pod in that place.
    const std::array<Pose, 2>& gloves() const { return gloves_; }
    // The pod on its way: from where the game has it now to the hands.
    Pose Between(const Pose& game) const {
        const float part = this->part();
        return {core::Between(game.orientation, pod_.orientation, part), game.position + (pod_.position - game.position) * part};
    }

private:
    struct Taken {
        Quat pod;   // in the animation, from the body, without its rocking
        Quat body;  // his body then
        Vec3 line;                  // from the left hand to the right one, of length 1
        std::array<Quat, 2> grips;
        std::optional<Vec3> place;  // of the pod in the animation, from the body, without its rocking
        std::optional<Vec3> apart;  // from where the hands would have it to where it is
        float age_ms = 0;
    };
    Vec3 LineOf(const std::array<Pose, 2>& grips) const {
        const auto line = grips[1].position - grips[0].position;
        const float length = Length(line);
        return length > .05f ? line * (1 / length) : taken_ ? taken_->line : Vec3{1, 0, 0};  // hands that touch say no direction
    }
    static Vec3 Limited(Vec3 place, Vec3 ahead, Vec3 at) {
        auto away = at - place;
        if (const float back = Dot(away, ahead) + kNearer; back < 0) away = away - ahead * back;
        if (const float farthest = Length(away); farthest > kFarthest) away = away * (kFarthest / farthest);
        return place + away;
    }
    void Place(const Hands& hands, float elapsed_ms) {
        taken_->age_ms += elapsed_ms;
        const float settled = std::exp(-elapsed_ms / (taken_->age_ms < kArriveMs ? kFollowMs : kSettleMs));
        taken_->pod = core::Between(Multiply(Conjugate(hands.body), hands.pod.orientation), taken_->pod, settled);

        // The line between the hands leads: one hand that goes up tips the pod, and both that go around him carry it along. What
        // the wrists have turned about that line since then rolls it.
        const auto lean = RotationBetween(taken_->line, LineOf(hands.grips));
        float twist = 0;
        for (std::size_t side = 0; side < 2; ++side) {
            const auto turned = Multiply(Conjugate(lean), Multiply(hands.grips[side].orientation, Conjugate(taken_->grips[side])));
            const float along = Dot({turned.x, turned.y, turned.z}, taken_->line);
            twist += std::remainder(2 * std::atan2(along, turned.w), 6.2831853f) / 2;
        }
        twist = std::clamp(twist, -kMostTwist, kMostTwist) / 2;
        const Quat roll{taken_->line.x * std::sin(twist), taken_->line.y * std::sin(twist), taken_->line.z * std::sin(twist), std::cos(twist)};
        pod_.orientation = Multiply(lean, Multiply(roll, Multiply(taken_->body, taken_->pod)));

        const auto on_pod = Inverse(hands.pod);
        const std::array lies{Placed(on_pod, hands.animated[0]), Placed(on_pod, hands.animated[1])};
        const auto middle = (hands.grips[0].position + hands.grips[1].position) * .5f;
        const auto wanted = middle - Rotate(pod_.orientation, (lies[0].position + lies[1].position) * .5f);
        const auto from_body = Rotate(Conjugate(hands.body), hands.pod.position);
        taken_->place = from_body + (taken_->place.value_or(from_body) - from_body) * settled;
        const auto place = Rotate(hands.body, *taken_->place), ahead = Rotate(hands.body, {0, 1, 0});
        const auto needed = Limited(place, ahead, wanted) - wanted;
        taken_->apart = needed + (taken_->apart.value_or(needed) - needed) * std::exp(-elapsed_ms / kJoinMs);
        pod_.position = Limited(place, ahead, wanted + *taken_->apart);
        for (std::size_t side = 0; side < 2; ++side) gloves_[side] = Placed(pod_, lies[side]);
    }

    std::optional<Taken> taken_;
    Pose pod_;
    std::array<Pose, 2> gloves_{};
    float part_ = 0, lost_ms_ = 0;
    bool holds_ = false;
};

}  // namespace core
