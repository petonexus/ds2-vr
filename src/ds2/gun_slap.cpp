#include "ds2/gun_slap.h"

#include <algorithm>
#include <array>
#include <optional>

#include "core/cargo_list.h"
#include "core/gun_slap.h"
#include "core/ideas.h"
#include "core/json.h"
#include "decima/hand_cargo.h"
#include "ds2/cargo_hold.h"
#include "ds2/hand_cargo_state.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

constexpr std::uint64_t kStowMs = 3000;   // the longest that the game's stow may take, as for StowConfirmation
constexpr std::uint64_t kRefusedMs = 300; // and how soon it has begun, or never does
constexpr std::uint64_t kDrawMs = 1000;   // from the back into the hand

struct Slapped {
    std::uint64_t at = 0, id = decima::kNoPiece;
    std::uintptr_t player = 0, piece = 0;
    std::size_t side = 0;
    std::uint64_t stowed = 0;  // how many pieces that hand had put away before
    std::optional<decima::PackedGun> gun;
    std::optional<std::uint64_t> on_back;
};
// Under g_lock.
std::array<core::GunSlap, 2> g_slaps;  // by the hand that holds
std::optional<Slapped> g_slapped;
std::uint64_t g_count = 0, g_guns = 0, g_drawn = 0;
const char* g_last = nullptr;

void EndLocked(const char* how) {
    g_last = how;
    if (g_log) g_log(how);
    g_hands[g_slapped->side].slapped = false;
    g_slapped.reset();
}

}  // namespace

void FeelGunSlapLocked(std::uint64_t now, const HandsNow& hands) {
    const bool on = core::Ideas::On(core::Idea::Slap);
    for (std::size_t side = 0; side < g_hands.size(); ++side) {
        const auto &hand = g_hands[side], &other = g_hands[1 - side];
        const auto& input = hands.grip_input[1 - side];
        std::optional<core::GunSlap::Near> near;
        if (on && !g_slapped && g_holding[side] && !g_holding[1 - side] && hand.palm && other.palm && hand.held_id != decima::kNoPiece &&
            hand.letting == Letting::No && !StowingLocked() && !(hands.elsewhere >> (1 - side) & 1)) {
            const auto piece = decima::FirstPiece(decima::HandSlot(hands.player, static_cast<int>(side), *g_hand_tables));
            if (const auto box = CargoBoxIn({piece, hand.held_id, {}}, hands.body))
                near = core::GunSlap::Near{*other.palm - *hand.palm, core::CargoGap(*other.palm, *box),
                                           input.grip <= core::CargoListHand::kOpen && input.index <= core::CargoListHand::kOpen};
        }
        if (!g_slaps[side].Follow(now, hand.held_id, near)) continue;
        ++g_count;
        g_slapped = Slapped{now, hand.held_id, hands.player,
                            decima::FirstPiece(decima::HandSlot(hands.player, static_cast<int>(side), *g_hand_tables)), side, hand.stowed, {}, {}};
    }
}

bool SlapStowsLocked(std::size_t side) { return g_hands[side].slapped; }

bool DrawSlappedGun(std::uint64_t now, const HandsNow& hands, decima::GunSelector& selector, const decima::GunTables& tables, bool may) {
    decima::PackedGun gun;
    {
        const std::lock_guard lock(g_lock);
        if (!g_slapped) return false;
        auto& slapped = *g_slapped;
        auto& hand = g_hands[slapped.side];
        if (slapped.player != hands.player || now < slapped.at) return EndLocked("slap: given up, for he is another player now"), false;
        if (!slapped.gun) {
            slapped.gun = decima::GunOfPiece(slapped.player, tables, slapped.piece);
            if (!slapped.gun) return EndLocked("slap: what he holds is no gun of his, so it stays in the hand"), false;
            ++g_guns;
            // As an opening behind the shoulder does it. The hand may hold the piece without having closed on it yet.
            hand.grab.Asked(now, slapped.id);
            hand.slapped = true;
            if (g_log) g_log("slap: the gun in his hand goes onto his back to be drawn");
            return false;
        }
        if (!slapped.on_back) {
            const bool arrived = hand.stowed != slapped.stowed && hand.stow_id == slapped.id;
            const bool stays = !hand.stow && hand.held_id == slapped.id && now - slapped.at > kRefusedMs;  // asked, and not taken
            if (stays || (!arrived && now - slapped.at > kStowMs)) {
                hand.feel = std::max(hand.feel, CargoFeel::Blocked);
                return EndLocked(stays ? "slap: the gun stays in the hand, for the back does not take it" : "slap: the gun did not reach his back"), false;
            }
            if (!arrived) return false;
            slapped.on_back = now;
            hand.slapped = false;
        }
        if (now - *slapped.on_back > kDrawMs) {
            hand.feel = std::max(hand.feel, CargoFeel::Blocked);
            return EndLocked("slap: the gun is on his back, and the game did not offer to draw it"), false;
        }
        gun = *slapped.gun;
    }
    if (!may || !hands.held || !selector.Draw(hands.player, tables, &*hands.held, gun)) return false;
    const std::lock_guard lock(g_lock);
    if (!g_slapped) return true;
    ++g_drawn;
    g_hands[1].feel = std::max(g_hands[1].feel, CargoFeel::Taken);  // the game draws every gun with the right one
    EndLocked("slap: the gun is drawn");
    return true;
}

std::string GunSlapReportLocked() {
    return core::Json().Add("on", core::Ideas::On(core::Idea::Slap)).Add("count", g_count).Add("guns", g_guns).Add("drawn", g_drawn)
        .Add("waits", g_slapped.has_value()).Add("speed", std::max(g_slaps[0].speed(), g_slaps[1].speed()))
        .Raw("last", g_last ? core::JsonText(g_last) : "null").Text();
}

}  // namespace ds2
