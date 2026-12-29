// A gun that charges fires as the finger lets go, while the aim is up (core::GunCharging): the maser once it is full, the bola gun with any
// share. The game only sees that the fire is gone. It cannot tell a finger from a trigger that is no longer reported, nor from a gesture of
// the mod that takes the trigger away. So the last finger that was seen decides. If it was open, the aim outlasts it until the shot is out.
// If it was closed, the aim goes down with the fire, which ends the charge without a shot, and stays down until the game says it is over.
#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

#include "core/body_request.h"
#include "core/pad_lease.h"

namespace xr {

class ChargeHold {
public:
    static constexpr int kReleased = 16;             // of 255, as for every other gun
    static constexpr std::uint64_t kLetsGoMs = 300;  // the game takes two updates for the shot, and its replies may miss some

    // After everything else that has a say in the triggers. `gun`: what the game said in this sample, if anything. `finger`: the pressure on
    // the trigger, or nothing while no controller reports it. `usable`: the triggers are the gun's, not a panel's. True while a charge is
    // broken off: the finger then has to open before it can charge again.
    bool Apply(std::uint64_t now, const std::optional<core::Firearm>& gun, std::optional<float> finger, bool usable, core::PadKeys& keys) {
        if (finger) open_ = std::lround(*finger * 255) <= kReleased;
        if (gun && gun->id != gun_) gun_ = gun->id, charged_ = 0, broken_ = false;
        if (gun && gun->charging) charged_ = now;
        else if (gun && broken_) charged_ = 0;
        if (!charged_ || now < charged_ || now - charged_ >= kLetsGoMs) return broken_ = false;
        if (!gun || gun->charging) broken_ |= !usable || (!open_ && keys.right_trigger <= kReleased);
        if (broken_) keys.left_trigger = keys.right_trigger = 0;
        else if (open_ && usable) keys.left_trigger = 255;
        return broken_;
    }

private:
    std::uint16_t gun_ = 0;
    std::uint64_t charged_ = 0;  // when the game last said that it gathers a charge
    bool open_ = false;          // the last finger that was seen
    bool broken_ = false;
};

}  // namespace xr
