#pragma once

#include <cmath>

#include "core/gun_events.h"
#include "core/wrist.h"
#include "xr/touch_input.h"

namespace xr {

inline bool WristGunPriority(unsigned requests, unsigned buttons, bool magazine) {
    using namespace core::gun;
    return magazine || (requests & (kSight | kReloadRequest)) ||
           ((requests & kFirearm) && (buttons & (kLeftTrigger | kRightTrigger)));
}

// By which rule the left wrist may show its panel: always, or by a look at it. Neither one while that hand holds the gun or a
// magazine. A hand on the barrel turns the watch to the eyes, and the panel would stand in front of the sights. Nor does a look
// open it while an edge lights up for that hand: a palm that turns to the rock turns the watch to the eyes as well, and an open
// watch puts that light out. On 23 December 2026 it came up six times from 18:04 to 18:51 of his voice, at one rock.
struct WristRules {
    bool always = false, look = false;
};
inline WristRules WristMayShow(bool gun_action, bool on_gun, bool magazine, bool at_edge = false) {
    const bool free = !on_gun && !magazine;
    return {free, free && !gun_action && !at_edge};
}

class WatchPages {
public:
    // Before the gear wheel and body. The first lateral movement belongs to the
    // page even below the selection threshold, where smooth turning would start.
    void Follow(bool ready, bool previous, bool next, const core::Pose& head, ControllerFrame& frame, std::uint64_t now) {
        page_ = core::WristPage::None;
        const bool continuous = now >= last_ && now - last_ <= 100;
        last_ = now;
        if (!continuous) armed_ = false;
        const auto& left = frame.input.left;
        auto& right = frame.input.right;
        const auto& a = frame.pose.left.grip;
        const auto& b = frame.pose.right.grip;
        const float x = right.stick_x, y = right.stick_y;
        const bool bound = frame.focused && right.active && !right.stick_inactive && b.valid && b.tracked &&
                           std::isfinite(x) && std::isfinite(y);
        viewing_ = ready && (previous || next) && bound && a.valid && a.tracked && left.active &&
                   core::LookingAtWrist(head, core::WristPanel(a.pose).position, core::WristFacing::kGazeLet);
        next_ = viewing_ && next;
        const bool can_step = viewing_ && (x < 0 ? previous : next);
        diagonal_ = can_step && std::abs(x) > .22f && std::abs(y) > .22f && std::abs(y) < std::abs(x) * 1.25f;
        if (bound && std::hypot(x, y) <= .3f) {
            armed_ = viewing_;
            captured_ = pending_ = false;
            return;
        }
        if (armed_) {
            // Vertical pushes keep their usual equipment actions; down is kept from the crouch (GearWheel).
            captured_ = pending_ = can_step && std::abs(x) > .3f && std::abs(y) < .35f;
            leftward_ = x < 0;
            armed_ = false;
        }
        if (!captured_) return;
        // Continue consuming a held stick even if the wrist drops or tracking
        // breaks. A synthetic zero during a lost binding cannot release it.
        right.stick_x = right.stick_y = 0;
        if (!can_step || (x < 0) != leftward_ || !continuous || std::abs(y) >= .35f) pending_ = false;
        if (pending_ && std::abs(x) >= .65f) {
            pending_ = false;
            page_ = x < 0 ? core::WristPage::Previous : core::WristPage::Next;
        }
    }

    // An ambiguous diagonal while reading must not start a turn either.
    bool owns_stick() const { return captured_ || diagonal_; }
    bool has_next() const { return next_; }  // a push to the right belongs to the next page, whatever became of it
    core::WristPage page() const { return page_; }

private:
    std::uint64_t last_ = 0;
    bool viewing_ = false, next_ = false, armed_ = false, captured_ = false, pending_ = false, diagonal_ = false, leftward_ = false;
    core::WristPage page_ = core::WristPage::None;
};

}  // namespace xr
