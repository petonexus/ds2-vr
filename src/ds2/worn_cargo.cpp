#include "ds2/worn_cargo.h"

#include <windows.h>

#include <algorithm>
#include <mutex>
#include <string>
#include <utility>

#include "core/cargo_place.h"
#include "ds2/cargo_hold.h"
#include "ds2/hand_cargo_state.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

// From the model, z up and y ahead, to OpenXR's axes.
core::Vec3 Upright(core::Vec3 v) { return {v.x, v.z, -v.y}; }
core::Pose Upright(const core::Pose& pose) {
    return {core::Multiply(core::FromAxes({1, 0, 0}, {0, 0, -1}, {0, 1, 0}), pose.orientation), Upright(pose.position)};
}

}  // namespace

std::optional<WornTouch> WornAt(std::uintptr_t player, int side, core::Vec3 palm, std::optional<core::Vec3> glove, const decima::BodyFrame& body) {
    std::optional<WornTouch> best;
    const auto worn = decima::ReadWornPieces(player, *g_hand_tables);
    for (std::size_t i = 0; i < worn.count; ++i) {
        const auto& piece = worn.pieces[i];
        const bool arm = piece.kind == decima::kLeftArmSlot || piece.kind == decima::kRightArmSlot;
        if (piece.kind == (side ? decima::kRightArmSlot : decima::kLeftArmSlot)) continue;
        const auto box = CargoBoxIn({piece.piece, piece.id, {}}, body);
        const auto gap = box ? core::ReachesWorn(palm, glove, *box, arm) : std::nullopt;
        if (gap && (!best || *gap < best->gap)) best = WornTouch{piece, *box, *gap};
    }
    return best;
}

void NoteHipLocked(const HandsNow& hands, std::size_t side) {
    auto& hand = g_hands[side];
    g_head = hands.head ? std::optional(Upright(*hands.head)) : std::nullopt;
    if (!hand.grab.closed()) {
        hand.closed_at.reset();
        hand.passed = false;
    } else if (!hand.closed_at) {
        hand.closed_at = g_head && hand.palm ? core::HipPlaceOf(*g_head, Upright(*hand.palm), side) : core::HipPlace::None;
    }
}

bool MeansWorn(int side, const WornTouch& worn) {
    const auto& box = worn.box;
    const auto middle = (box.low + box.high) * .5f;
    const auto at = box.at + box.right * middle.x + box.forward * middle.y + box.up * middle.z;
    const std::lock_guard lock(g_lock);
    auto& hand = g_hands[side];
    const auto place = hand.closed_at.value_or(core::HipPlace::None);
    if (!hand.passed && (!g_head || core::MeansThePiece(place, *g_head, Upright(at)))) return true;
    hand.refusal = core::PieceLeft(place);
    if (std::exchange(hand.passed, true)) return false;
    ++hand.left_on;
    if (g_log) g_log((std::string("hand cargo: the ") + (side ? "right" : "left") + " hand took no piece: " + hand.refusal).c_str());
    return false;
}

bool TakeOffTheBody(std::uintptr_t player, int side, const WornTouch& worn, core::Vec3 palm, std::optional<core::Vec3> glove, std::uint64_t now) {
    const auto [piece, id, kind] = worn.piece;
    const auto slot = decima::HandSlot(player, side, *g_hand_tables);
    const auto carrier = decima::PlayerCarrier(player, *g_hand_tables);
    if (!slot || !carrier || decima::FirstPiece(slot) || decima::PieceId(piece) != id || g_fits(piece, slot) != 0) return false;
    {
        const std::lock_guard lock(g_lock);
        auto& hand = g_hands[side];
        if (player != g_player || !hand.palm || g_holding[side] || !CurrentLocked(GetTickCount64()) || !hand.grab.Select(now, id)) return false;
    }
    // As the hand has hold of it, and where it has none, on the middle of a face or beside the piece, by the handle.
    auto take = TakeCargoBy(static_cast<std::size_t>(side), {piece, id, {}}, palm, glove, worn.box).value_or(CargoTake{{}, piece, {}, worn.box});
    g_move(carrier, piece, decima::HandSlotKind(side), 1);
    const bool gone = decima::FirstPiece(slot) == piece && decima::PieceId(piece) == id;
    const std::lock_guard lock(g_lock);
    if (player != g_player) return gone;
    auto& hand = g_hands[side];
    if (!gone) {
        hand.refusal = "the game left it on the body";
        return false;
    }
    hand.grab.Asked(now, id);
    KeepCargoAsTaken(static_cast<std::size_t>(side), id, take);
    hand.feel = std::max(hand.feel, CargoFeel::Taken);
    hand.refusal = nullptr;
    hand.off_body_id = id;
    ++hand.off_body;
    return true;
}

}  // namespace ds2
