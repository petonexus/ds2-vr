// A fresh push up, down or to the right, from a centred stick, while reading the watch opens the equipment wheel: up on the weapons,
// down on the tools, right on the actions. While the watch is read, down never reaches the game's crouch, nor does such a push to the
// right turn the player. An item is lit by the right stick, or by the ray of the right hand, and that hand takes it as it closes, by
// the grip or the trigger. Y takes what the stick lit too. The hand that tilts the stick holds the ray as well, and drifts by half an
// item and more as it does. So once the stick has chosen, the ray says nothing until the wheel opens again. On 25 December 2026 he
// closed the hand on a ladder that the stick had lit, and the wheel only shut.
// In the tools, X with the ray or the stick on an item puts the packed thing itself into his right hand. Beside every item X turns
// the page. An X that can do neither leaves the wheel as it is, and says why (TakeNote). An A that comes before the picture of the tab
// waits for it, as long as it is held.
// A hand that is still closed once the wheel has gone keeps its own grip and trigger from the game until it opens, and nothing else. On
// 26 December 2026 he took the ladder by the grip, held on, and closed the left hand on it five times in 4 seconds without an answer.
// The action Sign shuts nothing: the wheel goes on with the game's signs (core/sign_page.h).
// An item that he has none of can be lit, to be told so, and never chosen: the wheel stays open for another one.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <utility>

#include "core/gear_list.h"
#include "core/wheel_tutorial.h"
#include "core/rumble.h"
#include "core/world_buttons.h"
#include "xr/touch_input.h"
#include "xr/wheel_ray.h"

namespace xr {

class GearWheel {
public:
    // The lit middle of the wheel has no item.
    static constexpr float kMiddle = .4f;
    // His hand goes from a tenth to six tenths of the grip in 34 ms, 67 at the slow end (179 of them in run S007), and
    // its ray turns by 4 degrees meanwhile, 10 at the worst of ten: more than half an item. So a closing hand keeps the item that
    // it pointed at while it was still open.
    static constexpr float kOpenHand = .1f, kClosedHand = .6f;
    // His thumb leans to the left as it pushes up, by up to 30 degrees: 9 of his 44 pushes of 23 December were
    // refused at a fixed .35 to the side. From 39 degrees on it is the pages' (WatchPages), and to the right it opens the actions
    // within the same angle of level.
    static constexpr float kLean = .75f;
    // On 23 December 2026 (22:40 of his recording) he held the ray 4 to 5 cm outside the rim, level with the item, for a second and
    // a half, and pressed X. Nothing else is there, so an item reaches that far.
    static constexpr float kRim = 1.3f;
    static constexpr float kEdge = .42f;  // parts of an item from its middle: past that the ray is on the edge to the next one

    void Follow(bool watch, ControllerFrame& frame, std::uint64_t now, const core::GearPort& port, std::optional<WheelPoint> ray = {},
                bool right_is_taken = false) {
        if (!port) return;
        auto& left = frame.input.left;
        auto& right = frame.input.right;
        const auto& a = frame.pose.left.grip;
        const auto& b = frame.pose.right.grip;
        const bool bound = frame.focused && left.active && right.active && !left.secondary_inactive && !right.stick_inactive;
        const bool steady = a.valid && a.tracked && b.valid && b.tracked && !left.squeeze_inactive && !right.squeeze_inactive &&
                            !left.trigger_inactive && !right.trigger_inactive;
        const bool owned = open_ || pending_;
        const bool pageable = open_ && rows_ && (rows_->more || rows_->page);
        // With no page to turn X has one meaning, and the picture offers it for the lit item wherever the ray has gone since.
        const bool on_tool = open_ && takes_ && rows_ && rows_->tab == core::GearTab::Tools &&
                             (!pageable || (by_stick_ ? std::hypot(right.stick_x, right.stick_y) >= .65f : aimed_ != 0));
        const bool pressed_x = open_ && left.primary && !left.primary_inactive && !block_x_ && !page_held_;
        if (on_tool && pressed_x) take_held_ = true, carried_ = selected_;
        const bool page_down = open_ && left.primary && !left.primary_inactive && !take_held_ && ((pageable && !block_x_) || page_held_);
        const bool idle_x = open_ && left.primary && !left.primary_inactive && !left.secondary && !take_held_ && !page_down;
        if (idle_x && pressed_x)
            note_ = !rows_                                ? "X while the game still reads the items"
                    : rows_->tab != core::GearTab::Tools ? "X, and there is no other page"
                    : !selected_                         ? "X with no item lit"
                    : equipped_                          ? "X on the item that he holds"
                    : empty_                             ? "X on an item of which nothing is left"
                    : rows_->in_hand                     ? "X with a gun or a tool in the hand, so nothing can be carried"
                                                         : "X on an item that the game does not let him carry now";
        const bool tab_supported = open_ && rows_ && rows_->tab.has_value();
        // Up to the last sample, so a slow frame hides nothing that he was shown before it.
        const auto before = last_;
        const auto fresh = [&] { return now >= shown_at_ && before <= shown_at_ + 100; };
        const bool shown = page_drawn_ && fresh();
        const bool new_a = open_ && right.primary && !right.primary_inactive && !block_a_ && !tab_held_;
        const bool early_a = new_a && (!rows_ || (tab_supported && !shown));
        const bool tab_down = (new_a && tab_supported && shown) || (open_ && right.primary && !right.primary_inactive && tab_held_);
        if (owned && (left.primary || left.primary_inactive)) block_x_ = true;
        if (owned && !early_a && (right.primary || right.primary_inactive)) block_a_ = true;
        if (bound && steady && !left.primary_inactive && !left.primary) block_x_ = page_held_ = take_held_ = false, carried_ = 0;
        if (bound && steady && !right.primary_inactive && !right.primary) block_a_ = tab_held_ = false;
        const bool buttons = (left.primary && !page_down && !take_held_ && !idle_x) || (right.primary && !tab_down && !early_a) ||
                             right.secondary || left.menu || right.menu || left.stick_click || right.stick_click;
        const bool others = !buttons && left.squeeze < .2f && left.trigger <= core::kWheelTriggerReleased;
        const bool empty_hand = right.squeeze < .2f && right.trigger <= core::kWheelTriggerReleased;
        const float fist = std::max(right.squeeze, right.trigger);
        if (!owned || (empty_hand && !pending_)) grasping_ = false;
        // It closes on the lit item, which is no reason to leave. With a tap of Y under way on what the stick lit it still is one.
        else if (open_ && (aimed_ || (by_stick_ && selected_ && !tap_)) && !empty_hand) grasping_ = true;
        // The left stick has no say: he walks on. In 43 minutes of his play every push up in a walk with the watch in view asked for
        // the wheel (23 December 2026), so a stick at rest protected nothing.
        const bool quiet = others && (empty_hand || grasping_);
        const bool continuous = now >= last_ && now - last_ <= core::kWheelGapMs;
        const bool as_pages = now >= last_ && now - last_ <= 100;  // to the right after a longer gap it is a turn, as for WatchPages
        last_ = now;
        const auto x = right.stick_x, y = right.stick_y;
        const auto travel = std::hypot(x, y);
        const bool centred = travel <= .3f;
        const bool y_down = left.secondary;
        const bool nav_safe = !(left.primary_inactive && page_held_) && !(right.primary_inactive && tab_held_) &&
                              !(page_down && tab_down) &&
                              (!(page_down || tab_down) || (centred && !tap_ && !y_down && (shown || page_held_ || tab_held_)));
        const bool valid = watch && bound && steady && quiet && std::isfinite(travel) && nav_safe;
        if (bound && steady && !y_down) block_y_ = false;
        if (bound && steady && centred) block_stick_ = false;
        const bool rightward = as_pages && x > 0 && std::abs(y) < kLean * x;
        if (bound && centred) block_down_ = block_right_ = false;  // a hand out of view cannot keep the crouch dead
        if (watch && bound && y <= -.3f) block_down_ = true;
        if (watch && bound && armed_ && !centred && rightward) block_right_ = true;  // before it is far enough to open, it would turn him
        if (!y_down) dull_y_ = false;
        if (!valid || !continuous) {
            if (open_ || pending_) {
                const auto reply = port(core::GearAction::Cancel, 0, now);
                if (pending_ && reply && reply->accepted) equipment_choice_ = true;
            }
            pending_ = false;
            if (open_) {
                if (!continuous) note_ = "shut, for the headset's frames stopped";
                else if (!watch) note_ = "shut, for the wrist or the view on foot was gone";
                else if (!bound || !steady) note_ = "shut, for a controller was lost";
                block_y_ |= y_down;
                block_stick_ |= !centred;
                Close();
            }
            armed_ = false;
        }
        if (valid && !open_) {
            if (pending_) {
                // Keep cancellation live until the game consumes the one-shot request.
                const auto reply = port(core::GearAction::Poll, 0, now);
                pending_ = !reply;
                if (reply && reply->accepted) equipment_choice_ = true;
            } else if (centred && !y_down) armed_ = true;
            else if (travel >= .65f || y_down) {
                if (armed_ && !y_down && ((rightward && !right_is_taken) || std::abs(x) < kLean * std::abs(y))) {
                    open_ = true;
                    shown_at_ = started_ = now;
                    rows_ = port(core::GearAction::Open, core::SlotOfOpen(rightward ? core::GearTab::Actions : y < 0 ? core::GearTab::Tools : core::GearTab::Weapons), now);
                }
                armed_ = false;
            }
        }
        if (open_) {
            block_stick_ = !centred;
            block_y_ = y_down;
            const bool named = rows_.has_value();
            if ((page_down && !page_held_) || (tab_down && !tab_held_)) {
                // Require a new highlight after a tab or page change has appeared.
                page_held_ = page_down;
                tab_held_ = tab_down;
                page_drawn_ = selecting_ = equipped_ = empty_ = takes_ = false;
                selected_ = drawn_ = chosen_ = aimed_ = carried_ = 0;
                started_ = shown_at_ = now;
                rows_ = port(tab_down ? core::GearAction::SwitchTab : core::GearAction::NextPage, 0, now);
            } else if (now > started_ || !rows_) rows_ = port(core::GearAction::Poll, 0, now);
            if (!named && rows_) shown_at_ = now;  // from here on there is something to draw
            if (centred && !page_held_ && !tab_held_ && rows_) selecting_ = true;
            if (fist < kOpenHand && selecting_ && centred && !tap_ && !by_stick_ && !carried_) Aim(ray);
            // Only for an open hand: the thumb may slip as the fingers close, and what was lit before is what they close on.
            if (empty_hand && selecting_ && rows_ && rows_->count && rows_->count <= rows_->kMax && travel >= .65f) {
                by_stick_ = true;
                aimed_ = 0;
                // Up is the first item. The remaining items proceed clockwise.
                const auto count = rows_->count;
                const auto turns = std::atan2(x, y) / (2 * std::numbers::pi_v<float>);
                const auto sector = static_cast<unsigned>(std::lround((1 + turns) * count)) % count;
                const auto& item = rows_->rows[sector];
                if (item.slot != selected_) drawn_ = 0;
                Light(item);
            }
            if (y_down && empty_ && !tap_) dull_y_ = true;
            const bool y_now = y_down && !dull_y_;
            // Each successfully submitted overlay renews this timeout, even when reusing
            // its image. Never keep the controls for an invisible selection.
            const bool invisible = rows_ && now - shown_at_ >= 500;
            const bool invalid = (rows_ && ((!rows_->count && !rows_->tab) || rows_->count > rows_->kMax)) ||
                                 (!rows_ && !core::WheelWaits(before, started_));
            const bool displayed = drawn_ && drawn_ == selected_ && fresh();
            const bool take = carried_ && carried_ == selected_;  // and it waits for the picture that shows this item lit
            const bool grasp = grasping_ && fist >= kClosedHand && !y_down && !tap_ && !empty_ && (displayed || equipped_);
            if (invisible || invalid || ((y_now || tap_ || grasp) && (!displayed || equipped_)) || (take && (y_now || tap_)) ||
                (tap_ && (before >= *tap_ + core::kTapMs || chosen_ != selected_))) {
                if (invisible) note_ = "shut, for no picture of it reached the headset";
                else if (invalid) note_ = rows_ ? "shut, for the game offers no items now" : "shut, for the game named no items in time";
                port(core::GearAction::Cancel, 0, now);
                Close();
            } else if (grasp && core::OpensTab(core::ActionOf(selected_))) {
                Enter(port, now);
                tick_ = {.5f, 30};
            } else if (grasp || (take && displayed)) {
                Ask(port, take ? core::GearAction::Take : core::GearAction::Choose, selected_, now);
                tick_ = {.5f, 30};
                Close();
            } else if (y_now && !tap_) {
                tap_ = now;
                chosen_ = selected_;
            } else if (!y_now && tap_ && core::OpensTab(core::ActionOf(chosen_))) {
                Enter(port, now);
            } else if (!y_now && tap_) {
                Ask(port, core::GearAction::Choose, chosen_, now);
                Close();
            }
        }
        if (early_a && !open_) block_a_ = true;  // the wheel went meanwhile, and that press is still none of the game's
        // Keep pressures at zero through the request and the frame that ends it, and then each one until it has been let go. A
        // missing binding cannot prove release. Walking does not delay a real release.
        const auto mute = [&](bool& block, bool down) {
            const bool muted = owned || open_ || block;
            block = muted && (!bound || !steady || down);
            return muted;
        };
        fist_ = 0;
        if (mute(block_grips_[0], left.squeeze >= .2f)) left.squeeze = 0;
        if (mute(block_grips_[1], right.squeeze >= .2f)) {
            if (!open_ && !pending_) fist_ = right.squeeze;
            right.squeeze = 0;
        }
        if (mute(block_triggers_[0], left.trigger > core::kWheelTriggerReleased)) left.trigger = 0;
        if (mute(block_triggers_[1], right.trigger > core::kWheelTriggerReleased)) right.trigger = 0;
        if (mute(block_buttons_, buttons))
            left.primary = right.primary = right.secondary = left.stick_click = right.stick_click = false;
        if (block_x_) left.primary = false;
        if (block_a_) right.primary = false;
        if (block_y_) left.secondary = false;
        if (block_stick_) right.stick_x = right.stick_y = 0;
        if (block_down_ && right.stick_y < 0) right.stick_y = 0;
        if (block_right_ && right.stick_x > 0) right.stick_x = 0;
    }

    bool open() const { return open_; }
    bool busy() const { return open_ || pending_; }
    bool owns_stick() const { return busy() || block_stick_ || block_buttons_; }
    // How far the right hand is still closed on what it took. The game hears nothing of it.
    float fist() const { return fist_; }
    const std::optional<core::GearList>& rows() const { return rows_; }
    unsigned selected() const { return selected_; }
    bool ready() const { return armed_; }
    bool TakeEquipmentChoice() { return std::exchange(equipment_choice_, false); }
    core::WheelCue tutorial_cue() const {
        using enum core::WheelCue;
        if (!open_ || !rows_ || !rows_->count ||
            (rows_->tab != core::GearTab::Weapons && rows_->tab != core::GearTab::Tools)) return Hidden;
        if (!selecting_) return Center;
        if (!selected_) return Point;
        return empty_ || equipped_ ? Hidden : Confirm;
    }
    // Where to draw the point of the right hand's ray, and what that hand is to feel since the last time this was asked.
    std::optional<WheelPoint> ray() const { return aimed_ && !grasping_ && OnPicture() ? ray_ : std::nullopt; }
    // Where the line of light from that hand ends: in the middle, where no item is, too. None once the stick has chosen.
    std::optional<WheelPoint> line() const {
        return selecting_ && !by_stick_ && !grasping_ && OnPicture() ? ray_ : std::nullopt;
    }
    core::Tick TakeTick() { return std::exchange(tick_, {}); }
    // He chose the canteen, once. The game has no part in that until he drinks.
    bool TakeCanteen() { return std::exchange(canteen_, false); }
    // What he chose in the Actions tab, once. It is asked of nobody but the session.
    core::WheelAction TakeAction() { return std::exchange(action_, core::WheelAction::None); }
    // Why the last X did nothing, once, or null.
    const char* TakeNote() { return std::exchange(note_, nullptr); }
    void Drew() { drawn_ = selected_; shown_at_ = last_; page_drawn_ = rows_.has_value(); }

private:
    bool OnPicture() const { return ray_ && std::hypot((*ray_)[0], (*ray_)[1]) <= 1; }
    // The item under the ray, lit like one that the stick has found.
    void Aim(std::optional<WheelPoint> ray) {
        ray_ = ray;
        const float from_middle = ray ? std::hypot((*ray)[0], (*ray)[1]) : 0;
        if (!rows_ || !rows_->count || rows_->count > rows_->kMax || !(from_middle >= kMiddle && from_middle <= kRim)) {
            aimed_ = 0;
            return;
        }
        const auto count = rows_->count;
        const auto turns = std::atan2((*ray)[0], -(*ray)[1]) / (2 * std::numbers::pi_v<float>) * count;
        const auto& item = rows_->rows[static_cast<unsigned>(std::lround(count + turns)) % count];
        if (aimed_ == item.slot) return;
        // A ray on the edge between two items stays on the one it had.
        if (aimed_ && std::abs(turns - std::round(turns)) > kEdge) return;
        aimed_ = item.slot;
        if (item.slot != selected_) drawn_ = 0;
        Light(item);
        tick_ = {.15f, 12};
    }
    void Ask(const core::GearPort& port, core::GearAction action, unsigned slot, std::uint64_t now) {
        canteen_ = slot == core::kCanteenSlot;
        if (canteen_) equipment_choice_ = true;
        action_ = core::ActionOf(slot);
        const bool own = canteen_ || action_ != core::WheelAction::None;  // no item of the game, so it is asked for nothing
        pending_ = !own;
        port(own ? core::GearAction::Cancel : action, slot, now);
    }
    // On to the signs, which the wheel shows in its place. The hand that chose is still closed, and takes nothing there before it has
    // opened and the first page was drawn; the ray counts again, also after the stick.
    void Enter(const core::GearPort& port, std::uint64_t now) {
        page_drawn_ = selecting_ = equipped_ = empty_ = takes_ = by_stick_ = false;
        selected_ = drawn_ = chosen_ = aimed_ = carried_ = 0;
        tap_.reset();
        started_ = shown_at_ = now;
        rows_ = port(core::GearAction::Open, core::SlotOfOpen(core::GearTab::Signs), now);
    }
    void Light(const core::GearRow& item) {
        selected_ = item.slot;
        equipped_ = item.equipped;
        takes_ = (item.takes && !item.equipped) || (item.kind == core::Gear::Canteen && !item.empty);
        empty_ = item.empty && !item.equipped;  // the one in the hand shuts the wheel, as any that he holds
    }
    void Close() {
        open_ = selecting_ = equipped_ = empty_ = takes_ = page_drawn_ = page_held_ = false;
        tab_held_ = by_stick_ = false;
        selected_ = drawn_ = chosen_ = aimed_ = carried_ = 0;
        tap_.reset();
        rows_.reset();
        ray_.reset();
    }

    bool armed_ = false, open_ = false, selecting_ = false, equipped_ = false;
    bool page_drawn_ = false, page_held_ = false, block_x_ = false;
    bool tab_held_ = false, block_a_ = false;
    bool block_y_ = false, block_stick_ = false, block_down_ = false, block_right_ = false, block_buttons_ = false, pending_ = false;
    std::array<bool, 2> block_grips_{}, block_triggers_{};  // left, right
    float fist_ = 0;
    bool grasping_ = false, by_stick_ = false;
    bool takes_ = false, take_held_ = false;  // the lit item can be carried, and the press of X that asked for it, until it is let go
    bool empty_ = false, dull_y_ = false;  // the lit item has none left, and a press of Y on such a one
    unsigned selected_ = 0, drawn_ = 0, chosen_ = 0, aimed_ = 0;  // aimed: the item under the ray
    unsigned carried_ = 0;        // the item that X was pressed on, until X is let go
    const char* note_ = nullptr;
    bool canteen_ = false;
    bool equipment_choice_ = false;
    core::WheelAction action_ = core::WheelAction::None;
    std::optional<WheelPoint> ray_;
    core::Tick tick_;
    std::uint64_t last_ = 0, started_ = 0, shown_at_ = 0;
    std::optional<std::uint64_t> tap_;
    std::optional<core::GearList> rows_;
};

}  // namespace xr
