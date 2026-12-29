// The controllers as a gamepad.
#pragma once

#include "core/grip_sample.h"
#include "core/lever_state.h"
#include "core/pad_lease.h"
#include "xr/touch_input.h"

namespace xr {

// Sticks of tracked controllers only.
core::PadSticks PadSticksFromFrame(const ControllerFrame& frame);
// A, B, X and Y and the stick clicks where an Xbox controller has them. The menu button is Start, the triggers are the
// triggers, and a squeezed grip is the shoulder button of its side.
core::PadKeys PadKeysFromFrame(const ControllerFrame& frame);
// Independently active bindings for the world's buttons. An inactive binding is not a release.
std::uint16_t BoundFaces(const ControllerFrame& frame);
core::PadSample PadFromFrame(std::uint64_t time, const ControllerFrame& frame);
// The same out in the world, where hands are hands: both grips together hold the straps, as the game's two triggers do, and
// one alone presses nothing. The right stick belongs to the mod, which turns the player with it. Down it is the right
// shoulder button, which crouches. The left stick walks at full speed from 85 % of its travel.
// With a weapon out (`armed`) the hands hold the gun: the grips hold no straps, which would fire it, the right trigger
// fires, and a left hand that holds the gun (`aiming`, as the mod says) brings up the game's aim, its left trigger.
void ForTheWorld(core::PadSample& pad, bool armed = false, bool aiming = false);

// The right stick held down in a truck or on a motorcycle: the game's Fire, which is the right shoulder button there (issue 185). On foot
// the same push crouches. Steeper than that, so a turn to the side fires nothing.
bool FiresFromRide(const core::PadSticks& sticks);

// On board, always keep the real pedals. The first two-handed grip in front sets the wheel's level.
class HandWheel {
public:
    void Drive(core::PadSample& pad, const core::GripSample& hands, std::optional<core::Vec3> eyes, bool thumb_only = false);
    bool Holding() const { return level_.has_value(); }
private:
    std::optional<float> level_;
};

// Twist the right grip about the bar defined by the two tracked grips.
class MotorcycleThrottle {
public:
    void Drive(core::PadSample& pad, const core::GripSample& hands, bool wheel_held, bool duplicate);
    // A hand that has just closed on the handlebar itself starts from there.
    void Open() {
        *this = {};
        open_ = true;
    }
    // The trigger has the gas. What the wrist has turned by the time it lets go is no twist.
    void Rest() { rests_ = true; }

private:
    struct BarGrip { core::Quat right, relative; };
    std::optional<BarGrip> neutral_;
    float slack_ = 0;  // radians that give no gas, until the wrist goes back over them
    bool open_ = false, rests_ = false;
};

// Grab the native cap. Steering uses the physical grip, while the displayed glove keeps its place on the cap.
// Once held, the lever stays in the hand until the hand opens. The left grip does not touch it, and the left stick only
// borrows the steering. A hand out of sight keeps its steering for a moment, then the truck goes straight until it is back.
// Two ways of the hand to the side are no steering: it settles towards the body as it closes, and it follows the lever that the
// player's own turn of the view has moved before him.
class TruckLever {
public:
    // `takes`: this sample may start a hold. A hold that exists goes on without it.
    void Drive(core::PadSample& pad, const core::GripSample& hands, const ControllerFrame& frame, bool duplicate,
               std::optional<core::Vec3> handle, bool takes);
    // No truck in this sample. A hold only outlives a short gap.
    void Miss(std::uint64_t now);
    void LetGo(const char* why);
    bool Holding() const { return centre_.has_value(); }
    core::LeverState state() const;
    // Says to the mod that the right hand of this sample is on the lever. The mod draws it there, in the frame that draws the
    // lever. A hand that the cameras lose stays on it as it was, for as long as the hold outlives the loss.
    void Draw(core::GripSample& hands, const ControllerFrame& frame);
    // The frame of the grips moved by this much.
    void Shift(core::Vec3 by) {
        if (!centre_) return;
        *centre_ = *centre_ + by;
        at_ = at_ + by;
        lever_ = lever_ + by;
        settles_.farthest += by.x;
        follows_.farthest += by.x;
    }
    // The player turned his view by this many degrees to the right. The lever stays in the truck.
    void Turn(float degrees, std::uint64_t now);
    bool TakeClick() {
        const bool click = click_;
        click_ = false;
        return click;
    }

private:
    void Take(const core::PadSample& pad, const core::GripSample& hands, const ControllerFrame& frame, bool duplicate,
              std::optional<core::Vec3> handle);
    // A way to the side that the hand may go without steering, right positive. The other way it steers at once.
    struct Following {
        float whole = 0, gone = 0;  // metres. What a turn there and one back ask of the hand is nothing
        float farthest = 0;         // the hand has been this far. A tremble behind it spends nothing
        std::uint64_t until = 0;
        float Left() const;
    };
    void Allow(Following& way, float metres, std::uint64_t until) const;
    void Spend(Following& way, std::uint64_t now);

    std::uint64_t last_ = 0, seen_at_ = 0, closed_at_ = 0;
    std::optional<core::Vec3> centre_;
    core::Vec3 at_{};     // the hand when it last steered
    core::Vec3 lever_{};  // where the turns of the view have taken the place that the hand had, while it may still follow
    Following settles_, follows_;
    std::optional<core::Pose> drawn_;  // the hand on the lever when it was last seen
    core::HandCurl curl_;
    float steering_ = 0;  // what the truck got last, from -1 to 1
    bool open_ = false, click_ = false;
    bool thumb_ = false;     // the left stick has the steering
    bool catching_ = false;  // the steering is on its way back to the hand
    const char* let_go_ = "none";
};

}  // namespace xr
