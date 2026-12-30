#include "ds2/hand_cargo_state.h"

#include <windows.h>

#include <algorithm>

namespace ds2::hand_cargo {

void StowCue::Feel(std::uint64_t now, std::optional<core::Vec3> position, bool inside) {
    constexpr float kDrift = .02f;  // tolerate small movements of the hand relative to the shoulder
    // A slow frame invalidates an outstanding offer. Once felt, the signal stays
    // spent until the hand leaves or loses its grip, tracking or piece.
    if (!position || now < last_ || (!felt_ && now - last_ > kFreshMs)) *this = {};
    if (!position) return;
    last_ = now;
    if (felt_) return;
    if (!inside || !since_ || !(core::Length(*position - start_) <= kDrift)) {
        start_ = *position;
        since_ = inside ? now : 0;
        checked_ = 0;
        ready_ = false;
    }
}

bool StowCue::Check(std::uint64_t now) {
    constexpr std::uint64_t kRestMs = 120;
    if (felt_ || !since_ || last_ - since_ < kRestMs) return false;
    // Retry refusals at the regular cargo cadence. Refresh a positive answer only until the headset takes the pulse.
    if (checked_ && (now < checked_ || now - checked_ < (ready_ ? kFreshMs : kLookMs))) return false;
    checked_ = now;
    ready_ = false;
    return true;
}

void StowCue::Allow(std::uint64_t checked) {
    if (checked_ == checked) ready_ = true;  // the hand may have left while the game checked
}

bool StowCue::Take(std::uint64_t now) {
    if (!ready_ || now < checked_ || now - checked_ > kFreshMs || StowingLocked() || !CurrentLocked(now)) return false;
    ready_ = false;
    felt_ = true;
    return true;
}

void StowHeld(void* holding, std::uintptr_t player, int side, std::uint64_t id) {
    const bool fits = g_stow && decima::CanStowHeld(holding, player, side, id, *g_hand_tables, g_fits);
    {
        const std::lock_guard lock(g_lock);
        auto& hand = g_hands[side];
        if (!g_ready || !CurrentLocked(GetTickCount64()) || g_player != player || !hand.palm || hand.stow ||
            hand.stow_asked || hand.letting != Letting::Back || !hand.grab.Controls(id)) return;
        // An unsuccessful return must not turn into a later drop as the arm lowers.
        hand.stow_asked = true;
        hand.grab.FinishRelease();
        if (!fits) {
            ++hand.stow_blocked;
            hand.feel = CargoFeel::Blocked;
            return;
        }
        // Cancel a shoulder gesture already armed when the native hand starts returning its item.
        for (auto& other : g_hands) other.backpack.Feel(0, 0, 0, false);
        g_drop = false;
    }
    const bool queued = decima::QueueBackpack(holding, id, g_stow);
    const std::lock_guard lock(g_lock);
    auto& hand = g_hands[side];
    if (g_player != player || !hand.stow_asked) return;
    if (queued) {
        ++hand.stow_requests;
        hand.stow_checked = 0;
        hand.stow = StowConfirmation{GetTickCount64(), id};
    } else {
        ++hand.stow_blocked;
        hand.feel = CargoFeel::Blocked;
    }
}

void ConfirmStow(Hand& hand, std::uint64_t now, bool holding) {
    if (!hand.stow || hand.stow->started > now) return;
    auto result = hand.stow->Verify(now, {});
    if (!holding && result == StowConfirmation::Result::Waiting && (!hand.stow_checked || now - hand.stow_checked >= kLookMs)) {
        hand.stow_checked = now;
        result = hand.stow->Verify(now, decima::ReadCargoInventory(g_player, *g_hand_tables));
    }
    if (result == StowConfirmation::Result::Waiting) return;
    if (result == StowConfirmation::Result::Arrived) {
        ++hand.stowed;
        hand.stow_id = hand.stow->id;
        hand.feel = std::max(hand.feel, CargoFeel::Stowed);
    } else ++hand.stow_unconfirmed;
    hand.stow.reset();
}

}  // namespace ds2::hand_cargo
