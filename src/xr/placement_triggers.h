// Physical trigger ownership for equipment that uses the game's placement action.
#pragma once

#include "core/body_request.h"
#include "core/pad_lease.h"

namespace xr {

class PlacementTriggers {
public:
    static constexpr unsigned kReleased = 16, kPressed = 30;

    bool owns_triggers() const { return tool_ != 0 || releasing_; }
    bool previewing() const { return preview_ && !confirming_; }
    bool holding_preview() const { return preview_; }  // keep the aim through the confirmation frame
    void CancelPreview() { preview_ = confirming_ = false; }
    // A trigger held across an interruption cannot pick up the ladder for two closed hands.
    bool waiting_for_release(unsigned left_trigger) const {
        return releasing_ || (!left_open_ && left_trigger > kReleased);
    }
    bool plants() const { return tool_ >= 107 && tool_ <= 111; }  // a ladder or an anchor: a hand that strikes down may place it
    bool ladder() const { return tool_ == 107 || tool_ == 108; }  // which both hands may hold (body_two_hands.cpp)
    bool preparing(unsigned left_trigger) const {
        return tool_ && (left_trigger > kPressed || (preview_ && left_trigger > kReleased));
    }

    void Interrupt() {
        left_open_ = right_open_ = preview_ = confirming_ = false;
        angle_project_ = 0;
        CancelTilt();
    }

    bool PccCycle(core::PadKeys& pad, const core::PadKeys& physical, std::uint64_t now,
                  bool ready_context, bool repeated, std::optional<core::PadStick> stick = {}, bool x_bound = true) {
        const bool held = (physical.buttons & core::kPadX) != 0;
        if (!held || !x_bound) project_x_ = false;
        const bool configuring = tool_ >= 104 && tool_ <= 106 && physical.left_trigger > 30;
        const bool prepared = configuring && pad.left_trigger > 30 && ready_context;
        const bool pressed = x_bound && held && prepared && !x_down_ && !repeated && physical.right_trigger <= 16;
        // A synthesized zero on loss of the binding cannot rearm the same X press.
        if (!x_bound) x_down_ = true;
        else if (!repeated) x_down_ = held;
        if (x_bound && held && (configuring || project_x_)) {
            project_x_ = true;
            pad.buttons &= static_cast<std::uint16_t>(~core::kPadX);
        }
        if (pressed) project_until_ = now + 300;
        if (!ready_context || !stick || held || !configuring || now < project_until_) CancelTilt();
        else if (!repeated) Tilt(pad, physical, *stick, prepared, now);
        if (project_x_ || now < project_until_) {
            pad.right_trigger = 0;
            confirming_ = right_open_ = false;
        }
        return pressed;
    }

    void Apply(core::PadKeys& pad, const core::PadKeys& physical, std::optional<core::BuildEquipment> tool,
               bool known, bool tracked, bool ready_context, bool repeated) {
        const auto left = physical.left_trigger, right = physical.right_trigger;
        if (!repeated && known) {
            const auto id = tool ? tool->id : std::uint16_t{0};
            if (tool_ != id || (tool && tool->changed)) {
                releasing_ |= tool_ != 0;
                tool_ = id;
                Interrupt();
            }
        }
        if (!owns_triggers()) return;
        pad.left_trigger = pad.right_trigger = 0;
        if (tracked && !repeated && left <= kReleased && right <= kReleased) releasing_ = false;
        if (!tracked || !ready_context || !known || (tool_ && (!tool || !tool->ready))) {
            if (!repeated || !tracked || !ready_context) Interrupt();
            return;
        }
        if (repeated || releasing_ || !tool_) return;

        const auto project = tool->hand_projected ? tool->angle_project : 0;
        if (angle_project_ != project) CancelTilt();
        angle_project_ = static_cast<std::uint16_t>(project);
        if (left <= kReleased) {
            left_open_ = true;
            CancelPreview();
        }
        if (right <= kReleased) {
            right_open_ = true;
            confirming_ = false;
        }
        if (!tool->hand_projected) confirming_ = false;
        if (right > kPressed) {
            if (right_open_) confirming_ = preview_ && tool->hand_projected;
            right_open_ = false;
        }
        if (left_open_ && left > kPressed) preview_ = true;
        if (preview_) pad.left_trigger = left;
        if (preview_ && confirming_) pad.right_trigger = right;
    }

private:
    void CancelTilt() {
        centred_ = false;
        tilt_until_ = 0;
    }

    void Tilt(core::PadKeys& pad, const core::PadKeys& physical, core::PadStick stick, bool prepared, std::uint64_t now) {
        if (!prepared || !angle_project_ || physical.buttons || pad.buttons || now < last_tilt_sample_ ||
            now - last_tilt_sample_ > 100) CancelTilt();
        last_tilt_sample_ = now;
        if (!prepared || !angle_project_ || physical.buttons || pad.buttons) return;

        // One upward stroke, one native X. A turn or a crouch cannot arm a stroke.
        const bool neutral = stick.x > -5500 && stick.x < 5500 && stick.y > -5500 && stick.y < 5500;
        const bool up = stick.y > 15000 && stick.x > -8000 && stick.x < 8000;
        if (physical.right_trigger > 16) tilt_until_ = 0;
        if (now >= tilt_until_ && centred_ && up && physical.right_trigger <= 16) tilt_until_ = now + 150;
        if (now < tilt_until_ || up) {
            if (now < tilt_until_) pad.buttons |= core::kPadX;
            pad.right_trigger = 0;
            confirming_ = right_open_ = false;
        }
        if (up || stick.x < -8000 || stick.x > 8000 || stick.y < -8000) centred_ = false;
        else if (neutral && now >= tilt_until_) centred_ = physical.right_trigger <= 16;
    }

    std::uint64_t tilt_until_ = 0, last_tilt_sample_ = 0;
    std::uint16_t angle_project_ = 0;
    bool centred_ = false;
    std::uint16_t tool_ = 0;
    std::uint64_t project_until_ = 0;
    bool project_x_ = false, x_down_ = false;
    bool releasing_ = false;
    bool left_open_ = false, right_open_ = false, preview_ = false, confirming_ = false;
};

}  // namespace xr
