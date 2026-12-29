// The scope of a gun in the headset: when it is open, how the game draws it and where its circle stands. On the session's thread.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/eye_pushes.h"
#include "core/far_mark.h"
#include "core/far_view.h"
#include "core/hand_smoothing.h"
#include "core/head_anchor.h"
#include "core/panel_place.h"
#include "core/rumble.h"
#include "core/scope_view.h"
#include "decima/gun_sights.h"
#include "ds2/eyes.h"
#include "ds2/own_frames.h"
#include "ds2/scope_gate.h"
#include "xr/convert.h"
#include "xr/session.h"
#include "xr/touch_input.h"

namespace ds2 {

inline std::atomic<std::uint64_t> g_scope_frames = 0;  // frames that showed a scope's circle in the headset, for the status

class Scope {
public:
    // Before the hands of this frame go to the body: `carried` is the gun in the hand and `aimed` the one that the game aims, or
    // zero. Four times nearer, the tremor of the hands is four times as large, so both are steadied while the scope is open. The
    // gun, its bullets and the picture all follow the same steadied hands.
    void Follow(std::uint16_t carried, std::uint16_t aimed, std::optional<core::BarrelLine> (*barrel_of)(std::uint16_t),
                xr::ControllerFrame& controllers, XrTime display, std::uint64_t now) {
        auto& [left, right] = controllers.pose;
        const auto& input = controllers.input;
        const bool tracked = controllers.focused && right.grip.valid && right.grip.tracked;
        const bool ours = tracked && decima::HasScope(carried);
        if (hold_.Follow({ours, ours && aimed == carried, ours ? barrel_of(carried) : std::nullopt}, input.right.squeeze,
                         input.left.trigger, g_scope_gate.Narrow(now), now)) g_scope_gate.Open(now);
        if (!hold_.open()) {
            for (auto& hand : hands_) hand.Reset();
            right_.reset();
            return;
        }
        const double seconds = static_cast<double>(display) * 1e-9;
        if (left.grip.valid && left.grip.tracked) hands_[0].Step(seconds, &left.grip.pose);
        hands_[1].Step(seconds, &right.grip.pose);
        right_ = right.grip.pose;
    }

    // The same circle without a gun (core/far_view.h). After Follow, and before anything else reads the controllers: a hand at the eyes
    // and the press that shuts it do nothing else. `free`: the game says that this hand holds nothing. `offer`: what the right trigger would
    // mark while it is open from the wheel. True once for a pull that marks.
    bool LookFar(bool may, const core::Pose& head, const std::array<bool, 2>& free, core::MarkOffer offer, xr::ControllerFrame& controllers,
                 XrTime display, std::uint64_t now) {
        auto& input = controllers.input;
        const bool bound = input.right.active && !input.right.trigger_inactive;
        const bool marks = mark_.Follow(now, far_.chosen(), bound ? std::optional(input.right.trigger > .2f) : std::nullopt, offer);
        marks_ = offer != core::MarkOffer::None;
        const auto down = [this](const xr::HandInput& hand, bool right) {
            const bool trigger = hand.trigger > .2f && !(right && mark_.holds());
            return hand.active && (hand.primary || hand.secondary || hand.stick_click || trigger || hand.squeeze > .2f);
        };
        std::array<core::FistAtEye::Hand, 2> hands;
        for (std::size_t side = 0; side < 2; ++side) {
            const auto& pose = side ? controllers.pose.right.grip : controllers.pose.left.grip;
            const auto& hand = side ? input.right : input.left;
            const bool seen = controllers.focused && hand.active && !hand.squeeze_inactive && pose.valid && pose.tracked;
            hands[side] = {seen ? std::optional(pose.pose) : std::nullopt, hand.active ? hand.squeeze : 0, free[side]};
        }
        const bool was = far_.open();
        far_.Follow(head, hands, may && controllers.focused && !hold_.open(), down(input.left, false) || down(input.right, true),
                    std::hypot(input.left.stick_x, input.left.stick_y) > .5f, now);
        for (std::size_t side = 0; side < 2; ++side) {
            auto& hand = side ? input.right : input.left;
            if (far_.open() && !was && far_.holds(side)) ticks_[side] = {.35f, 25};
            if (far_.holds(side) || far_.mutes()) hand.squeeze = hand.trigger = 0;
            if (far_.mutes()) hand.primary = hand.secondary = hand.stick_click = false;
        }
        if (mark_.holds()) input.right.trigger = 0;
        if (mark_.refused()) ticks_[1] = core::kStowBlocked;
        if (!far_.open()) {
            still_.Reset(), gaze_.reset();
            return false;
        }
        gaze_ = head;
        still_.Step(static_cast<double>(display) * 1e-9, &*gaze_);
        return marks;
    }
    void Choose() { far_.Choose(); }  // in the wheel

    // Opens it by two moves of both open hands (core/eye_pushes.h). Before LookFar. `may`: as there, and both hands hold nothing.
    bool HearPushes(bool may, const core::Pose& head, const xr::ControllerFrame& controllers, std::uint64_t now) {
        std::array<core::EyePushes::Hand, 2> hands;
        for (std::size_t side = 0; side < 2; ++side) {
            const auto& pose = side ? controllers.pose.right.grip : controllers.pose.left.grip;
            const auto& hand = side ? controllers.input.right : controllers.input.left;
            if (hand.active && pose.valid && pose.tracked) hands[side] = {pose.pose, hand.squeeze <= .3f && hand.trigger <= .3f};
        }
        if (!pushes_.Follow(head, hands, may && controllers.focused && !hold_.open() && !far_.open(), now)) return false;
        far_.Choose();
        ticks_ = {core::Tick{.35f, 25}, core::Tick{.35f, 25}};
        return true;
    }

    // What the game draws for the head of `frame`: `lens`, or the scope's narrow field, the same for both eyes.
    EyeLens Drawn(const xr::StereoFrame& frame, const EyeLens& lens) {
        if (!gaze_ && (!right_ || !hold_.line())) return lens;
        const auto from = frame.DrawnFrom();
        const auto head = core::HeadFromEyes({xr::ToCore(from[0]), xr::ToCore(from[1])});
        const auto at = gaze_ ? std::optional(core::scope::Ahead(head, gaze_->orientation)) : core::scope::From(head, *right_, *hold_.line());
        if (!at) return lens;
        gazes_[next_gaze_++ % gazes_.size()] = {frame.view_serial, core::TransformPose(head, *at)};
        const auto narrow = core::scope::Narrow(lens.fields[1]);
        return {{narrow, narrow}, 0, at};
    }

    // Where the circle of the picture that was drawn for this head looks from, in the room.
    std::optional<core::Pose> GazeOf(std::uint64_t serial) const {
        const auto of = std::ranges::find(gazes_, serial, &Gaze::serial);
        return serial && of != gazes_.end() ? std::optional(of->from) : std::nullopt;
    }

    // The same lens as the headset must show it.
    static EyeLens Shown(EyeLens lens) {
        if (lens.from) for (auto& f : lens.fields) {
            for (float* side : {&f.left, &f.right, &f.down, &f.up}) *side *= core::scope::kZoom;
        }
        return lens;
    }

    // The square with the circle in its middle, past every edge of the picture that `drawn` shows.
    struct Ring {
        core::PanelPlane plane;
        float radius;  // of the circle, as a part of half of the square
    };
    static Ring RingFor(const xr::DrawnEyes& drawn) {
        constexpr float away = 20;  // metres: both eyes see it as far as the picture, within a fifth of a degree
        const float half = 1.03f * std::max(std::tan(drawn.fov[0].angleRight), std::tan(drawn.fov[0].angleUp));
        auto at = core::HeadFromEyes({xr::ToCore((*drawn.poses)[0]), xr::ToCore((*drawn.poses)[1])});
        at.position = at.position + core::Rotate(at.orientation, {0, 0, -away});
        return {{at, 2 * away * half, 2 * away * half}, .985f * core::scope::kCircle / half};
    }

    // For the frames that the mod makes between two pairs. The circle hangs before the eyes as a screen would: all that moves in
    // it, moves in the picture, and no turn of the head has a part in it. So its head stands still, in a space of its own that no
    // pair outside the scope shares: nothing is made across the jump.
    static OwnFrames::Head Still(const OwnFrames::Head& head) {
        auto still = head;
        still.poses.fill({{0, 0, 0, 1}, {}});
        still.grips = {}, still.look = {}, still.carries = {};
        still.epoch = ~head.epoch;
        for (auto& f : still.fov)
            for (float* side : {&f.angleLeft, &f.angleRight, &f.angleDown, &f.angleUp}) *side = std::atan(std::tan(*side) / core::scope::kZoom);
        return still;
    }

    // For each picture of the game once, when the headset takes it: whether its head was that of the scope.
    void Took(bool scoped, bool flat, std::uint64_t now) {
        shown_ = scoped && !flat;
        light_ = jump_.Light(shown_, flat, now);
        if (far_.open() || hold_.open()) aims_ = hold_.open();
    }
    bool shown() const { return shown_; }  // the picture taken last is the scope's
    float light() const { return light_; }
    bool open() const { return hold_.open(); }
    bool looks_far() const { return far_.open(); }
    bool hint() const { return far_.chosen(); }  // any control closes it, which nothing else would tell him
    bool marks() const { return marks_; }        // but the trigger marks
    bool shows_marks(std::uint64_t now) const { return mark_.shows(now); }  // after the circle
    bool aims() const { return aims_; }  // the circle is a gun's, with its cross
    std::array<core::Tick, 2> TakeTicks() { return std::exchange(ticks_, {}); }

private:
    core::scope::Hold hold_;
    core::scope::Jump jump_;
    std::array<core::HandSmoother, 2> hands_{core::HandSmoother(core::kMediumSmoothing), core::HandSmoother(core::kMediumSmoothing)};
    std::optional<core::Pose> right_;
    core::FarView far_;
    core::EyePushes pushes_;
    core::FarMark mark_;
    core::HandSmoother still_{core::kMediumSmoothing};
    std::optional<core::Pose> gaze_;  // the steadied head, while he looks far
    std::array<core::Tick, 2> ticks_{};
    struct Gaze {
        std::uint64_t serial = 0;
        core::Pose from;
    };
    std::array<Gaze, 64> gazes_{};  // of the last frames, as many as the session remembers heads
    std::size_t next_gaze_ = 0;
    bool shown_ = false, aims_ = true, marks_ = false;
    float light_ = 1;
};

}  // namespace ds2
