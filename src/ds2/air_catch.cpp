#include "ds2/air_catch.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <limits>
#include <mutex>
#include <optional>

#include "core/air_catch.h"
#include "core/json.h"
#include "decima/hand_state.h"
#include "ds2/cargo_hold.h"
#include "ds2/hand_cargo_state.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

const std::atomic<double>* g_catches = nullptr;
bool Catches() { return g_catches && g_catches->load() > 0; }

// Everything below under g_lock. The numbers of the last piece stay for the report after it has landed.
struct Air {
    LeavingPiece piece;
    core::AirCatch rule;
    std::uint64_t left_at = 0;
    struct Seen { std::uint64_t ms; decima::LooseState state; };
    std::array<Seen, 8> seen{};  // each word that the game had for it, in turn
    std::size_t count = 0;
    std::array<float, 2> nearest{std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()};
    std::array<unsigned, 2> tries{};
    const char* refusal = nullptr;
    int caught_by = -1;
    std::uint64_t caught_ms = 0;
};
Air g_air;
std::uint64_t g_caught = 0;

void Note(Air& air, std::uint64_t now, const decima::LooseState& state) {
    if (air.count == air.seen.size() || (air.count && air.seen[air.count - 1].state == state)) return;
    air.seen[air.count++] = {now - air.left_at, state};
}

core::Vec3 MiddleOf(const core::CargoBox& box) {
    const auto middle = (box.low + box.high) * .5f;
    return box.at + box.right * middle.x + box.forward * middle.y + box.up * middle.z;
}

// Why the hand did not get it, or null once it has it.
const char* Take(const LeavingPiece& air, const decima::PickupPart& part, core::Vec3 palm, std::optional<core::Vec3> glove,
                 const core::CargoBox& box, std::uint64_t now) {
    const auto state = decima::ReadHandState(air.player, *g_hand_tables);
    if (!Steered(now) || !state || !decima::CanGrabFromBack(*state, part.side) || !decima::Idle(part.address) || !g_free(part.address, true))
        return "the hand is busy";
    const auto slot = decima::HandSlot(air.player, part.side, *g_hand_tables);
    const auto carrier = decima::PlayerCarrier(air.player, *g_hand_tables);
    if (!slot || !carrier || decima::FirstPiece(slot) || g_fits(air.piece, slot) != 0) return "it does not fit the hand";
    {
        const std::lock_guard lock(g_lock);
        if (air.player != g_player || !g_hands[part.side].grab.Select(now, air.id)) return "the hand wants another piece";
    }
    // As the hand has hold of it, and where it has none, by the handle.
    const auto take = TakeCargoBy(static_cast<std::size_t>(part.side), {air.piece, air.id, {}}, palm, glove, box)
                          .value_or(CargoTake{{}, air.piece, {}, box});
    g_move(carrier, air.piece, decima::HandSlotKind(part.side), 1);
    if (decima::FirstPiece(slot) != air.piece || decima::PieceId(air.piece) != air.id) return "the game left it in the air";
    const std::lock_guard lock(g_lock);
    if (air.player != g_player) return nullptr;
    auto& hand = g_hands[part.side];
    hand.grab.Asked(now, air.id);
    KeepCargoAsTaken(static_cast<std::size_t>(part.side), air.id, take);
    hand.feel = std::max(hand.feel, CargoFeel::Taken);
    return nullptr;
}

}  // namespace

void StartAirCatch(const live::Host& host) { g_catches = host.value ? host.value("cargo.catch", 1) : nullptr; }

void StopAirCatchLocked() {
    g_catches = nullptr;
    g_air = {};
    g_caught = 0;
}

LeavingPiece PieceLeaving(const void* holding) {
    const std::lock_guard lock(g_lock);
    const auto side = g_ready ? decima::PlayersHolding(holding, g_player) : std::nullopt;
    if (!side) return {};
    const auto piece = decima::FirstPiece(decima::HandSlot(g_player, *side, *g_hand_tables));
    return {g_player, piece, decima::PieceId(piece)};
}

void NoteLetGo(const LeavingPiece& leaving) {
    const auto state = decima::ReadLooseState(leaving.piece, leaving.id);
    if (!state || state->in_slot) return;  // it went onto a truck or a shelf, or it is still where it was
    const auto now = GetTickCount64();
    const std::lock_guard lock(g_lock);
    g_air = {};
    g_air.piece = leaving;
    g_air.left_at = now;
    g_air.rule.LetGo(now);
    Note(g_air, now, *state);
}

void CatchFromAir(const void* plugin, std::uint64_t now) {
    if (!g_ready) return;
    LeavingPiece air;
    decima::PickupPart part{};
    decima::BodyFrame body{};
    std::array<std::optional<core::Vec3>, 2> palms;
    std::optional<core::Vec3> glove;
    {
        const std::lock_guard lock(g_lock);
        const auto found = decima::PlayersPickup(plugin, g_player);
        if (!found || !g_body || !CurrentLocked(now) || g_air.piece.player != g_player || !g_air.rule.Open(now)) return;
        air = g_air.piece;
        part = *found;
        body = *g_body;
        palms = {g_hands[0].palm, g_hands[1].palm};
        glove = g_hands[part.side].glove;
    }
    const auto state = decima::ReadLooseState(air.piece, air.id);
    const auto box = state && !state->in_slot ? CargoBoxIn({air.piece, air.id, {}}, body) : std::nullopt;
    const auto& palm = palms[static_cast<std::size_t>(part.side)];
    bool meets = false;
    {
        const std::lock_guard lock(g_lock);
        if (g_air.piece.id != air.id || g_air.piece.player != g_player) return;
        if (!box) return g_air.rule.Forget();  // it is gone, or in somebody's slot
        Note(g_air, now, *state);
        g_air.rule.See(now, MiddleOf(*box), palms);
        if (!palm) return;
        const float gap = std::min(core::CargoGap(*palm, *box), glove ? core::CargoGap(*glove, *box) : std::numeric_limits<float>::infinity());
        auto& hand = g_hands[part.side];
        if (g_air.rule.comes(part.side)) g_air.nearest[part.side] = std::min(g_air.nearest[part.side], gap);
        meets = Catches() && hand.grab.Reaching(now) && !g_holding[part.side] && g_air.rule.Meets(part.side, gap);
        if (meets) ++g_air.tries[part.side];
        if (meets && !state->Takeable()) g_air.refusal = "it is in a state that no hand takes", meets = false;
    }
    if (!meets) return;
    const auto* refusal = Take(air, part, *palm, glove, *box, now);
    const std::lock_guard lock(g_lock);
    if (g_air.piece.id != air.id) return;
    g_hands[part.side].refusal = g_air.refusal = refusal;
    if (refusal) return;
    g_air.caught_by = part.side;
    g_air.caught_ms = now - g_air.left_at;
    g_air.rule.Forget();
    ++g_caught;
}

core::Vec3 TossVelocity(core::Vec3 hand) { return Catches() ? core::TossFlight(hand) : core::CargoFlight::Of(hand); }

bool MayCatchLocked(std::size_t side, std::uint64_t now) {
    return Catches() && !g_holding[side] && g_air.piece.player == g_player && g_air.rule.Around(side, now);
}

bool InTheAir(std::uint64_t id, std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    return Catches() && g_air.piece.id == id && g_air.rule.Flies(now);
}

std::string AirCatchReportLocked(std::uint64_t now) {
    std::string seen = "[";
    for (std::size_t i = 0; i < g_air.count; ++i) {
        const auto& [ms, state] = g_air.seen[i];
        seen += (i ? ", " : "") + core::Json().Add("ms", ms).Add("state", state.state).Add("e8", state.flags).Add("ec", state.moves)
                                      .Add("in_slot", state.in_slot).Text();
    }
    const bool any = g_air.piece.id != decima::kNoPiece;
    return core::Json().Add("on", Catches()).Raw("id", any ? core::JsonText(std::to_string(g_air.piece.id)) : "null")
        .Add("open", g_air.rule.Open(now)).Add("flies", g_air.rule.Flies(now)).Add("caught", g_caught).Add("caught_by", g_air.caught_by)
        .Add("caught_ms", g_air.caught_ms).Raw("tries", "[" + std::to_string(g_air.tries[0]) + ", " + std::to_string(g_air.tries[1]) + "]")
        .Raw("refusal", g_air.refusal ? core::JsonText(g_air.refusal) : "null")
        .Add("nearest_left", g_air.nearest[0]).Add("nearest_right", g_air.nearest[1]).Raw("seen", seen + "]").Text();
}

}  // namespace ds2
