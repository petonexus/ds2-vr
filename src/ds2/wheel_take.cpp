#include "ds2/wheel_take.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <optional>
#include <string>

#include "decima/hand_cargo.h"
#include "decima/hand_state.h"
#include "ds2/hand_cargo_state.h"
#include "ds2/vehicle_list.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

constexpr std::uint64_t kWaitMs = 500;

struct Wanted {
    std::uint64_t since;
    std::uintptr_t player, piece;
    std::uint64_t id;
    bool off_vehicle = false;
    const char* waits = "the hand did not come back from the wheel";
};
std::optional<Wanted> g_wanted;  // under g_lock

constexpr const char* kBusy = "the hand is busy";

// Why it stays where it is, or null once the hand has it.
const char* Bring(const Wanted& wanted, std::uintptr_t pickup, std::uint64_t now) {
    const auto state = decima::ReadHandState(wanted.player, *g_hand_tables);
    if (!state || !decima::CanGrabFromBack(*state, 1) || !decima::Idle(pickup) || !g_free(pickup, true)) return kBusy;
    if (wanted.off_vehicle) return TakeOffVehicle(now, wanted.player, wanted.piece, wanted.id);
    // Only out of his own load, and by its number: the piece can have gone since the wheel showed it.
    constexpr std::array kinds{decima::kBackSlot, decima::kRightArmSlot, decima::kLeftArmSlot, decima::kRightWaistSlot, decima::kLeftWaistSlot};
    const bool carried = decima::PieceId(wanted.piece) == wanted.id && std::ranges::any_of(kinds, [&](std::uint8_t kind) {
        const auto pieces = decima::ReadSlotPieces(decima::PlayerSlot(wanted.player, kind, *g_hand_tables));
        return pieces && pieces->Has(wanted.id);
    });
    if (!carried) return "the item of the wheel is not on him";
    const auto slot = decima::HandSlot(wanted.player, 1, *g_hand_tables);
    const auto carrier = decima::PlayerCarrier(wanted.player, *g_hand_tables);
    if (!slot || !carrier || decima::FirstPiece(slot) || g_fits(wanted.piece, slot) != 0) return "the item of the wheel does not fit the hand";
    g_move(carrier, wanted.piece, decima::HandSlotKind(1), 1);
    return decima::FirstPiece(slot) == wanted.piece ? nullptr : "the game kept the item of the wheel";
}

}  // namespace

void NoteWheel(const std::string& text) {
    if (g_log) g_log(("wheel: " + text).c_str());
}

// "The spray did not show" (25 December) had two answers and no trace of which: he carried none, or the game held it back.
void NoteTools(const core::GearList& rows) {
    std::string text = "tools";
    for (unsigned i = 0; i < rows.count; ++i) text += ' ' + std::to_string(rows.rows[i].weapon);
    if (rows.more) text += " and more";
    for (const auto model : rows.kept_back)
        if (model) text += ", not offered now " + std::to_string(model);
    for (const auto model : rows.nameless)
        if (model) text += ", without a name " + std::to_string(model);
    NoteWheel(text);
}

void TakeFromWheel(std::uint64_t now, std::uintptr_t player, std::uintptr_t piece, std::uint64_t id, bool off_vehicle) {
    if (!g_ready) return;
    if (!piece || id == decima::kNoPiece) return NoteWheel("X brings nothing, for the game no longer lets go of that item");
    const std::lock_guard lock(g_lock);
    g_wanted = Wanted{now, player, piece, id, off_vehicle};
}

// The wheel holds both hands back while it is open. His came back to the game 40 to 100 ms after it closed (session of 23 December 2026),
// and the game tries to pick up in every one of its frames. So the first tries find no hand, and the request waits for it.
void BringFromWheel(const void* plugin, std::uint64_t now) {
    if (!g_ready) return;
    Wanted wanted;
    std::optional<decima::PickupPart> part;
    const char* refusal = nullptr;
    {
        const std::lock_guard lock(g_lock);
        if (!g_wanted) return;
        part = decima::PlayersPickup(plugin, g_player);
        if (!part || part->side != 1) return;
        wanted = *g_wanted;
        if (wanted.player != g_player || now < wanted.since || now - wanted.since > kWaitMs) {
            g_wanted.reset();
            refusal = wanted.player == g_player ? wanted.waits : "he is another player now";
            g_hands[1].refusal = refusal;
        } else if (StowingLocked()) {
            g_wanted->waits = "a piece is on its way to the back";
            return;
        } else if (!g_hands[1].palm || !CurrentLocked(now)) return;
    }
    if (!refusal) {
        refusal = Bring(wanted, part->address, now);
        const std::lock_guard lock(g_lock);
        if (wanted.player != g_player) return;
        if (refusal == kBusy) {  // he may open it, and the game may end what it does with it
            if (g_wanted) g_wanted->waits = refusal;
            return;
        }
        g_wanted.reset();
        auto& hand = g_hands[1];
        hand.refusal = refusal;
        if (!refusal) {
            // The hand is open, and HandGrab leaves a piece alone that it finds there: he closes on it, and lets go when he opens.
            hand.from_back_id = wanted.id;
            ++hand.from_back;
            hand.feel = std::max(hand.feel, CargoFeel::Taken);
        }
    }
    NoteWheel(refusal ? std::string("X brings nothing, for ") + refusal
                      : "X put the item into the right hand after " + std::to_string(now - wanted.since) + " ms");
}

}  // namespace ds2
