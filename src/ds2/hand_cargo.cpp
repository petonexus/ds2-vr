#include "ds2/hand_cargo.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <limits>
#include <mutex>
#include <span>
#include <utility>

#include "core/hand_grab.h"
#include "core/json.h"
#include "decima/hand_cargo.h"
#include "ds2/air_catch.h"
#include "ds2/cargo_hold.h"
#include "ds2/cargo_label.h"
#include "ds2/cargo_list.h"
#include "ds2/cargo_motion_probe.h"
#include "ds2/cargo_throw.h"
#include "ds2/cargo_trace_text.h"
#include "ds2/find.h"
#include "ds2/gun_slap.h"
#include "ds2/hand_cargo_state.h"
#include "ds2/load_settle.h"
#include "ds2/ride_pickup.h"
#include "ds2/steering.h"
#include "ds2/vehicle_beside.h"
#include "ds2/vehicle_load.h"
#include "ds2/wheel_take.h"
#include "ds2/worn_cargo.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

void Refuse(int side, const char* why) {
    const std::lock_guard lock(g_lock);
    g_hands[side].refusal = why;
}

struct Request {
    std::uintptr_t pickup;
    std::uint64_t id;
    int side;
    std::uintptr_t player;
    CargoTake take;
};

std::optional<std::uint64_t> MoveFromBack(std::uintptr_t player, int side, std::uintptr_t slot) {
    const auto pack = decima::PlayerSlot(player, decima::kBackSlot, *g_hand_tables);
    const auto piece = decima::FirstPiece(pack);
    const auto id = decima::PieceId(piece);
    const auto carrier = decima::PlayerCarrier(player, *g_hand_tables);
    if (!slot || id == decima::kNoPiece || !carrier || decima::FirstPiece(slot) || g_fits(piece, slot) != 0) return {};
    g_move(carrier, piece, decima::HandSlotKind(side), 1);
    if (decima::FirstPiece(slot) != piece || decima::PieceId(piece) != id) return {};
    return id;
}

std::uint8_t SlotOf(core::Limb limb) {
    return limb == core::Limb::LeftArm ? decima::kLeftArmSlot : decima::kRightArmSlot;
}

// The slot of this kind that would take the piece now, or zero.
std::uintptr_t RoomFor(std::uintptr_t player, std::uintptr_t piece, std::uint8_t kind) {
    const auto slot = decima::PlayerSlot(player, kind, *g_hand_tables);
    return slot && g_fits(piece, slot) == 0 ? slot : 0;
}

// Before the holding update of a hand, on the game's thread: its piece goes to another slot of the player at once. The game finds
// the hand empty in that update and ends the hold, as when a piece leaves in any other way. False when the piece stayed.
bool MoveHeld(std::uintptr_t player, int side, std::uint64_t id, std::uint8_t kind) {
    const auto piece = decima::FirstPiece(decima::HandSlot(player, side, *g_hand_tables));
    const auto carrier = decima::PlayerCarrier(player, *g_hand_tables);
    const auto room = id != decima::kNoPiece && decima::PieceId(piece) == id && carrier ? RoomFor(player, piece, kind) : 0;
    if (!room) return false;
    g_move(carrier, piece, kind, 1);
    const auto there = decima::ReadSlotPieces(room);
    return there && there->Has(id);
}

// The other hand holds the piece too, and goes on with it.
void HandOver(std::uintptr_t player, int side, std::uint64_t id) {
    const int to = 1 - side;
    const auto piece = decima::FirstPiece(decima::HandSlot(player, side, *g_hand_tables));
    const auto take = TakeOver(static_cast<std::size_t>(side), piece, id);
    const bool gone = !decima::FirstPiece(decima::HandSlot(player, to, *g_hand_tables)) && MoveHeld(player, side, id, decima::HandSlotKind(to));
    const std::lock_guard lock(g_lock);
    if (player != g_player) return;
    auto &from = g_hands[side], &other = g_hands[to];
    if (!gone) {
        from.letting = Letting::Down;
        return;
    }
    from.letting = Letting::No;
    from.grab.FinishRelease();
    ++from.handed_over;
    other.also = decima::kNoPiece;
    other.grab.Asked(GetTickCount64(), id);
    KeepCargoAsTaken(static_cast<std::size_t>(to), id, take);
}

void PutOnLimb(std::uintptr_t player, int side, std::uint64_t id, core::Limb limb) {
    const bool gone = MoveHeld(player, side, id, SlotOf(limb));
    const std::lock_guard lock(g_lock);
    if (player != g_player) return;
    auto& hand = g_hands[side];
    if (!gone) {
        hand.letting = Letting::Down;
        return;
    }
    hand.letting = Letting::No;
    hand.grab.FinishRelease();
    ++hand.put_on;
    hand.feel = std::max(hand.feel, CargoFeel::Stowed);
}

void GrabFromBack(std::uintptr_t player, int side, std::uintptr_t slot, std::uint64_t now) {
    if (AnotherCamera() || PlayerEntity() != reinterpret_cast<const void*>(player)) return;
    const auto state = decima::ReadHandState(player, *g_hand_tables);
    if (!state || !decima::CanGrabFromBack(*state, side)) return;
    {
        const std::lock_guard lock(g_lock);
        auto& hand = g_hands[side];
        if (player != g_player || StowingLocked() || hand.grab.selected() || hand.grab.InFlight(now) ||
            !hand.backpack.Reaching(now) || !CurrentLocked(GetTickCount64())) return;
        hand.backpack.Asked(now);  // reserve this squeeze before calling the game's carrier
    }
    const auto id = MoveFromBack(player, side, slot);
    if (!id) return;
    const std::lock_guard lock(g_lock);
    if (player != g_player) return;
    auto& hand = g_hands[side];
    hand.grab.Asked(now, *id);
    hand.from_back_id = *id;
    hand.feel = std::max(hand.feel, CargoFeel::Taken);
    ++hand.from_back;
}

// Before the native pickup attempt, note nearby cargo and request the closest eligible piece on a reach.
std::optional<Request> Reach(const void* plugin, std::uint64_t now) {
    if (!g_ready) return {};
    std::uintptr_t player = 0;
    decima::BodyFrame body{};
    core::Vec3 palm{};
    std::optional<core::Vec3> glove;
    decima::PickupPart part{};
    bool reaching = false, backpack = false;
    {
        const std::lock_guard lock(g_lock);
        const auto found = decima::PlayersPickup(plugin, g_player);
        if (!found || !g_body) return {};
        part = *found;
        auto& hand = g_hands[part.side];
        ++hand.tries;
        reaching = hand.grab.Reaching(now) && !g_holding[part.side];
        backpack = hand.backpack.Reaching(now);
        if (!hand.palm || !CurrentLocked(now) || (!(reaching || backpack) && now - hand.tried_at < kLookMs)) return {};
        hand.tried_at = now;
        player = g_player;
        body = *g_body;
        palm = *hand.palm;
        glove = hand.glove;
    }
    const auto loose = decima::ReadLoosePieces(player, *g_cargo_tables);
    if (!loose) return {};
    std::array<core::Vec3, decima::kMostLoose> places{};
    std::array<std::optional<core::CargoBox>, decima::kMostLoose> boxes{};
    std::optional<std::size_t> nearest, chosen;
    bool close = false;
    float touches = std::numeric_limits<float>::infinity();  // the nearest one that the hand is at, and not only reaches
    for (std::size_t i = 0; i < loose->count; ++i) {
        places[i] = body.Point(loose->pieces[i].at);
        if (core::Length(places[i] - palm) < 2) boxes[i] = CargoBoxIn(loose->pieces[i], body);
        const auto rank = core::RankCargoContact(palm, places[i], glove, boxes[i]);
        close = close || rank;
        if (rank && !rank->first) touches = std::min(touches, rank->second);
        if (!nearest || core::Length(places[i] - palm) < core::Length(places[*nearest] - palm)) nearest = i;
    }
    SeeCargo(part.side, nearest ? &loose->pieces[*nearest] : nullptr, boxes[nearest.value_or(0)]);
    {
        const std::lock_guard lock(g_lock);
        auto& hand = g_hands[part.side];
        if (player != g_player || !hand.palm) return {};
        hand.looked_at = now;  // failed reads cannot extend the previous proximity report
        hand.close = close;
        hand.nearest_id = nearest ? loose->pieces[*nearest].id : decima::kNoPiece;
        hand.nearest = nearest ? core::Length(places[*nearest] - palm) : std::numeric_limits<float>::infinity();
        hand.nearest_at = nearest ? std::optional(places[*nearest]) : std::nullopt;
        const auto& box = nearest ? boxes[*nearest] : boxes[0];
        hand.gap = nearest && box ? core::CargoGap(palm, *box) : std::numeric_limits<float>::infinity();
        hand.box = nearest && box ? std::optional(box->high - box->low) : std::nullopt;
        if (reaching) hand.refusal = close ? "the hand is busy" : "too far from every loose piece";
    }
    if (!(reaching || backpack) || !Steered(now) || !decima::Idle(part.address) || !g_free(part.address, true)) return {};
    const auto slot = decima::HandSlot(player, part.side, *g_hand_tables);
    if (!slot) return {};
    if (!close && backpack) GrabFromBack(player, part.side, slot, now);
    if (reaching && !backpack) {
        const auto worn = WornAt(player, part.side, palm, glove, body);
        if (worn && worn->gap < touches && MeansWorn(part.side, *worn) &&
            TakeOffTheBody(player, part.side, *worn, palm, glove, now)) return {};
    }
    if (!close || !reaching) return {};
    const auto others = decima::OtherHandWants(part.address, player);
    std::array<std::pair<std::pair<bool, float>, std::size_t>, decima::kMostLoose> touched{};
    std::size_t count = 0;
    std::optional<std::pair<std::pair<bool, float>, std::size_t>> shared;
    for (std::size_t i = 0; i < loose->count; ++i) {
        const auto& piece = loose->pieces[i];
        const auto rank = core::RankCargoContact(palm, places[i], glove, boxes[i]);
        if (rank && boxes[i] && (piece.id == others[0] || piece.id == others[1]) && (!shared || *rank < shared->first)) shared = {*rank, i};
        if (rank && piece.id != others[0] && piece.id != others[1] && !InTheAir(piece.id, now) && g_fits(piece.piece, slot) == 0) touched[count++] = {*rank, i};
    }
    std::sort(touched.begin(), touched.begin() + count);
    // Both hands closed on one piece, and the other one was first: it lifts the piece, and this one holds it too.
    if (shared && (!count || shared->first < touched[0].first)) {
        const auto& piece = loose->pieces[shared->second];
        if (HoldsToo(piece.piece, piece.id, palm, glove, *boxes[shared->second])) {
            const std::lock_guard lock(g_lock);
            if (player != g_player) return {};
            g_hands[part.side].also = piece.id;
            g_hands[part.side].grab.Spend();
            g_hands[part.side].refusal = nullptr;
            return {};
        }
    }
    std::optional<CargoTake> take;
    // Beside a face that does not hold, another piece may: a small case on a large one. But only at its own handle or edge.
    for (std::size_t i = 0; i < count && !take; ++i) {
        chosen = touched[i].second;
        take = TakeCargoBy(part.side, loose->pieces[*chosen], palm, glove, boxes[*chosen]);
        if (i && take && !HoldsBesideAFace(*take, palm, glove, boxes[*chosen])) take.reset();
    }
    if (!take) {
        Refuse(part.side, count ? "the middle of a face" : "the other hand wants it, or it does not fit");
        return {};
    }
    // The hand may have moved or lost tracking while the native candidates were checked.
    const auto id = loose->pieces[*chosen].id;
    const std::lock_guard lock(g_lock);
    auto& hand = g_hands[part.side];
    if (player != g_player || !hand.palm || g_holding[part.side] || !CurrentLocked(GetTickCount64()) ||
        !core::RankCargoContact(*hand.palm, places[*chosen], hand.glove, boxes[*chosen]) || !hand.grab.Select(now, id)) return {};
    decima::Ask(part.address, id);
    return Request{part.address, id, part.side, player, *take};
}

// On the game's thread: the piece a trial asked for, from the back into the empty right hand. Both the right hand's try and its
// holding update ask, since an empty hand may not hold anything to update.
void DropIfAsked() {
    if (!g_ready || !g_drop) return;
    std::uintptr_t player = 0;
    {
        const std::lock_guard lock(g_lock);
        if (!g_drop.exchange(false) || StowingLocked() || !g_hands[1].palm || !CurrentLocked(GetTickCount64())) return;
        player = g_player;
    }
    const auto piece = decima::FirstPiece(decima::PlayerSlot(player, decima::kBackSlot, *g_hand_tables));
    const auto carrier = decima::PlayerCarrier(player, *g_hand_tables);
    const auto slot = decima::HandSlot(player, 1, *g_hand_tables);
    const auto id = decima::PieceId(piece);
    if (slot && id != decima::kNoPiece && carrier && !decima::FirstPiece(slot)) {
        g_move(carrier, piece, decima::HandSlotKind(1), 1);
        if (decima::PieceId(decima::FirstPiece(slot)) != id) return;
        const std::lock_guard lock(g_lock);
        if (player != g_player) return;
        g_hands[1].from_back_id = id;
        ++g_hands[1].from_back;
    }
}
void ObservePiece(std::uintptr_t player);

template <int Side>
bool OnPickupTry(live::Original<decima::HandPickupTry>& original, void* plugin) {
    const auto now = GetTickCount64();
    if constexpr (Side == 1) SeeVehicle(now), FillCargoList(plugin, now), BringFromWheel(plugin, now), SettleLoad(plugin, now);
    CatchFromAir(plugin, now);
    const auto request = Reach(plugin, now);
    const HandTries tries;
    const bool started = original(plugin);
    if (request) {
        const bool taken = decima::Settle(request->pickup, request->id);
        const std::lock_guard lock(g_lock);
        if (g_player != request->player) return started;
        auto& hand = g_hands[request->side];
        ++hand.asked;
        hand.asked_id = request->id;
        if (taken) {
            ++hand.taken;
            hand.taken_id = request->id;
            hand.feel = std::max(hand.feel, CargoFeel::Taken);
            hand.grab.Asked(now, request->id);
            KeepCargoAsTaken(request->side, request->id, request->take);
            hand.refusal = nullptr;
        } else {
            ++hand.refused;
            hand.refusal = "the game refused the request";
        }
    }
    if constexpr (Side == 1) {
        std::uintptr_t player = 0;
        bool observing = false;
        {
            const std::lock_guard lock(g_lock);
            if (decima::PlayersPickup(plugin, g_player) && CurrentLocked(now)) {
                player = g_player;
                observing = g_piece_trace.has_value();
            }
        }
        if (player) DropIfAsked();
        // An empty hand's holding part may stop updating after release.
        if (observing) ObservePiece(player);
    }
    return started;
}

// A slot can also be released for vehicles, scenes and other players. Only the synchronous call under the
// player's own release, for this hand and this piece, can have a velocity attached to it.
struct Releasing {
    std::uintptr_t slot;
    int side;
    CargoThrow toss;
    std::uintptr_t player;
};
thread_local std::optional<Releasing> g_releasing;

std::optional<Releasing> TakeThrow(void* holding) {
    const auto now = GetTickCount64();
    if (!g_ready || !Steered(now)) return {};
    std::optional<CargoThrow> toss;
    std::uintptr_t player = 0;
    int side = 0;
    {
        const std::lock_guard lock(g_lock);
        player = g_player;
        const auto hand = decima::PlayersHolding(holding, player);
        if (!hand || !CurrentLocked(now)) return {};
        side = *hand;
        toss = std::exchange(g_hands[side].toss, std::nullopt);
        const auto id = decima::HeldPiece(holding);
        if (g_hands[side].put_down_felt && g_hands[side].grab.Controls(id)) QueueCargoFall(side, id, now);
    }
    if (!toss || now > toss->until || toss->id == decima::kNoPiece || toss->id != decima::HeldPiece(holding)) return {};
    const auto slot = decima::HandSlot(player, side, *g_hand_tables);
    return slot ? std::optional(Releasing{slot, side, *toss, player}) : std::nullopt;
}

void OnReleaseHeld(live::Original<decima::ReleaseHeld>& original, void* holding) {
    const auto leaving = PieceLeaving(holding);
    const auto outer = std::exchange(g_releasing, TakeThrow(holding));
    original(holding);
    g_releasing = outer;
    NoteLetGo(leaving);
    const std::lock_guard lock(g_lock);
    const auto side = g_ready ? decima::PlayersHolding(holding, g_player) : std::nullopt;
    if (!side || !g_hands[*side].opened_at) return;
    g_hands[*side].release_ms = GetTickCount64() - std::exchange(g_hands[*side].opened_at, 0);
}

bool OnReleaseSlot(live::Original<decima::ReleaseSlot>& original, std::uintptr_t slot, const void* block) {
    if (!g_ready || !g_releasing || slot != g_releasing->slot) return original(slot, block);
    const auto release = *g_releasing;
    g_releasing.reset();
    const auto now = GetTickCount64();
    bool current = false;
    {
        const std::lock_guard lock(g_lock);
        current = release.player == g_player && g_hands[release.side].palm && CurrentLocked(now);
    }
    const auto thrower = Thrower(release.player);
    alignas(16) decima::ReleaseBlock copy;
    if (!current || now > release.toss.until ||
        !decima::WithThrow(slot, release.toss.id, block, release.toss.velocity, copy, release.toss.spin, thrower)) return original(slot, block);
    const bool ran = original(slot, copy.bytes.data());
    if (ran) {
        ThrowGone(now, release.side, release.toss.id, thrower.has_value());
        const std::lock_guard lock(g_lock);
        if (g_ready && release.player == g_player && g_hands[release.side].palm && CurrentLocked(now))
            QueueCargoSpin(release.side, release.toss, now);
        ++g_hands[release.side].thrown;
        g_hands[release.side].thrown_id = release.toss.id;
        if (release.side == 1 && g_piece_trace && g_piece_trace->player == release.player &&
            g_piece_trace->id == release.toss.id && g_piece_trace->started <= now &&
            now - g_piece_trace->started <= kTraceMs && CurrentLocked(GetTickCount64())) {
            // The targets are inputs. Only the free-piece trace can establish motion.
            g_piece_trace->release = release.toss;
            g_piece_trace->released_at = now;
        }
    }
    return ran;
}

void ObservePiece(std::uintptr_t player) {
    const auto now = GetTickCount64();
    using namespace std::chrono;
    const auto us = static_cast<std::uint64_t>(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
    std::uint64_t serial = 0, id = decima::kNoPiece;
    {
        const std::lock_guard lock(g_lock);
        if (!g_piece_trace || g_piece_trace->player != player || !g_hands[1].palm || !CurrentLocked(now)) return;
        const auto& trace = *g_piece_trace;
        if (now - trace.started > kTraceMs || trace.count == trace.samples.size() ||
            (trace.count && us < trace.samples[trace.count - 1].time_us + 1000 * kTraceCadence)) return;
        serial = trace.serial;
        id = trace.id;
    }
    // Call the manager only here, on the game's thread and outside the mod's lock.
    const auto slot = decima::HandSlot(player, 1, *g_hand_tables);
    const auto frame = decima::ReadCargoPiece(*g_cargo_lookup, id, slot);
    const std::lock_guard lock(g_lock);
    if (!g_piece_trace || g_piece_trace->serial != serial || !g_hands[1].palm || !CurrentLocked(GetTickCount64())) return;
    auto& trace = *g_piece_trace;
    if (trace.count == trace.samples.size() || (trace.count && us < trace.samples[trace.count - 1].time_us + 1000 * kTraceCadence)) return;
    trace.samples[trace.count++] = {now, us, frame};
}

// On the game's thread, right before the holding part of a hand takes its frame: what the open hand wants done.
void OnHoldingUpdate(live::Original<decima::HoldingUpdate>& original, void* holding, float seconds) {
    std::uintptr_t observer = 0;
    if (g_ready) {
        Letting letting = Letting::No;
        std::uint64_t check_back = 0;
        bool stow_asked = false, down_asked = false, thrown = false;
        std::optional<core::Limb> goes, rests;
        std::uintptr_t player{};
        auto id = decima::kNoPiece;
        std::optional<int> side;
        {
            const std::lock_guard lock(g_lock);
            const auto now = GetTickCount64();
            side = decima::PlayersHolding(holding, g_player);
            // Only hands that move the body now let go: after a menu or with VR off the open hand of before means nothing.
            if (side && !CurrentLocked(now)) side.reset();
            if (side) {
                player = g_player;
                if (side == 1 && g_piece_trace) observer = player;
                auto& hand = g_hands[*side];
                id = decima::HeldPiece(holding);
                if (hand.held_id != id) {
                    hand.held_at.reset();
                    hand.ClearPlacementHints();
                }
                hand.held_id = id;
                hand.held_id_at = now;
                // A native transfer can replace the item before a pending put-down or stow.
                if (id != decima::kNoPiece && hand.grab.Controls(id)) {
                    letting = hand.letting;
                    if (letting == Letting::No && g_stow && !StowingLocked() && hand.stow_cue.Check(now)) check_back = now;
                } else hand.stow_cue = {};
                stow_asked = hand.stow_asked, down_asked = hand.put_down_felt, thrown = hand.toss.has_value();
                goes = hand.goes, rests = hand.rest.touched();
            }
        }
        if (side && letting == Letting::No) {
            // Only the game knows whether the slot takes this piece, and only on its own thread.
            const auto piece = rests && id != decima::kNoPiece ? decima::FirstPiece(decima::HandSlot(player, *side, *g_hand_tables)) : 0;
            const bool fits = piece && decima::PieceId(piece) == id && RoomFor(player, piece, SlotOf(*rests));
            const bool back = check_back && decima::CanStowHeld(holding, player, *side, id, *g_hand_tables, g_fits);
            const std::lock_guard lock(g_lock);
            auto& hand = g_hands[*side];
            hand.fits = fits ? rests : std::nullopt;
            if (back && g_player == player && hand.held_id == id) hand.stow_cue.Allow(check_back);
        } else if (side && letting == Letting::Over) HandOver(player, *side, id);
        else if (side && letting == Letting::Limb && goes) PutOnLimb(player, *side, id, *goes);
        else if (side && letting == Letting::Load) LoadHeld(holding, player, *side, id);
        if (side) SeeVehicle(GetTickCount64());  // the hand that only holds makes no try
        if (side == 1) DropIfAsked();
        // Without this the animation keeps the piece in an open hand for a third of a second. The game's own put-down has its time.
        const bool down = side && letting == Letting::Down, hastened = down && down_asked && decima::HastenPutDown(holding, id);
        if (hastened || (down && id != decima::kNoPiece && g_put_down(holding, &id))) {
            const std::lock_guard lock(g_lock);
            auto& hand = g_hands[*side];
            ++(hastened ? hand.hastened : hand.put_down);
            hand.down_id = id;
            if (hand.toss && hand.toss->id == decima::kNoPiece) hand.toss->id = id;
            if (!std::exchange(hand.put_down_felt, true)) hand.feel = std::max(hand.feel, CargoFeel::PutDown);
        } else if (side && letting == Letting::Back && !stow_asked) StowHeld(holding, player, *side, id);
        if (down && thrown) decima::LetGoNow(g_release, holding, player, *side, id, *g_hand_tables);
    }
    original(holding, seconds);
    if (observer) ObservePiece(observer);
}

}  // namespace

bool CargoPose::Current(std::uint64_t now, std::uintptr_t camera_player, bool another_camera) const {
    return player && player == camera_player && !another_camera && posed && now >= posed && now - posed <= kFreshMs;
}

bool CargoPose::Allows(const std::optional<decima::HandState>& state) {
    return state && state->action == 1 && !decima::WeaponOut(*state);
}

void StartHandCargo(const live::Host& host) {
    if (g_hooked) return;
    g_log = host.log;
    g_hand_tables = decima::ResolveHandTables();
    g_cargo_tables = decima::ResolveCargoTables();
    g_cargo_lookup = decima::ResolveCargoLookup(Find(host, decima::kCargoManagerLoad),
        reinterpret_cast<decima::FindCargoPiece*>(Find(host, decima::kFindCargoPiece)));
    g_free = reinterpret_cast<decima::HandFree*>(Find(host, decima::kHandFree));
    g_fits = reinterpret_cast<decima::PieceFits*>(Find(host, decima::kPieceFits));
    g_put_down = reinterpret_cast<decima::PutDownRequest*>(Find(host, decima::kPutDownRequest));
    g_stow = reinterpret_cast<decima::StowRequest*>(Find(host, decima::kStowRequest));
    g_move = reinterpret_cast<decima::MoveToSlot*>(Find(host, decima::kMoveToSlot));
    auto *right = Find(host, decima::kRightPickupTry), *left = Find(host, decima::kLeftPickupTry);
    auto *holding = Find(host, decima::kHoldingUpdate), *release = Find(host, decima::kReleaseHeld), *slot = Find(host, decima::kReleaseSlot);
    g_hooked = true;  // tried once for each run of the mod
    if (!g_stow) host.log("hand cargo: no explicit stow helper, so a shoulder release keeps the item");
    if (!g_hand_tables || !g_cargo_tables || !g_free || !g_fits || !g_put_down || !g_move || !right || !left || !holding ||
        !live::Hook<OnPickupTry<1>>::Set(host, right) || !live::Hook<OnPickupTry<0>>::Set(host, left) ||
        !live::Hook<OnHoldingUpdate>::Set(host, holding)) {
        host.log("hand cargo: the game's hands are not as this build has them, so the tracked hands take no cargo");
        return;
    }
    if (!release || !slot || !live::Hook<OnReleaseHeld>::Set(host, release) || !live::Hook<OnReleaseSlot>::Set(host, slot))
        host.log("hand cargo: no matching release for a throw, so cargo is put down normally");
    else g_release = reinterpret_cast<decima::ReleaseHeld*>(release);
    InstallCargoMotionProbe(host); StartThrows(host); StartCargoHold(host); StartAirCatch(host); StartVehicleCargo(host); StartLoadSettle(host); StartCargoLabel(host);
    g_ready = true;
}

void StopHandCargo() {
    g_ready = false;
    g_hooked = false;
    g_drop = false;
    const std::lock_guard lock(g_lock);
    g_player = 0;
    CancelCargoMotion(); StopThrows(); StopCargoHold(); StopAirCatchLocked();
    ClearPieceTrace();
    g_felt_at = 0;
    g_body.reset();
    g_holding = {};
    g_hands = {};
}

void LoseCargoHands(bool left, bool right) {
    if (!g_ready || (!left && !right)) return;
    const std::lock_guard lock(g_lock);
    CancelCargoSpin();
    for (std::size_t side = 0; side < g_hands.size(); ++side) {
        if (!(side ? right : left)) continue;
        auto& hand = g_hands[side];
        hand.grab.Feel(0, 0, 0, false);
        hand.backpack.Feel(0, 0, 0, false);
        hand.ClearPlacementHints();
        hand.toss.reset();
        hand.palm.reset();
        hand.glove.reset();
        if (hand.stow) ++hand.stow_unconfirmed;
        hand.stow.reset();
        hand.letting = Letting::No;
        hand.stow_asked = hand.put_down_felt = hand.slapped = false;
        hand.close = false;
        hand.also = decima::kNoPiece;
        hand.rest.Reset();
        hand.fits = hand.stays = hand.goes = std::nullopt;
        hand.nearest_id = hand.held_id = decima::kNoPiece;
        hand.held_at = hand.nearest_at = std::nullopt;
        hand.nearest = std::numeric_limits<float>::infinity();
    }
    if (right) {
        g_drop = false;
        ClearPieceTrace();
    }
    if (left && right) {
        g_body.reset();
        g_felt_at = 0;
    }
}

namespace {

// The hands around one piece, in this pose. A hand that closes on the piece of the other one holds it too.
void FeelBothLocked(std::uint64_t now, const HandsNow& hands) {
    std::array<std::uint64_t, 2> also{decima::kNoPiece, decima::kNoPiece};
    for (std::size_t side = 0; side < g_hands.size(); ++side) {
        auto &hand = g_hands[side], &other = g_hands[1 - side];
        if (!hand.palm || !hand.grab.closed() || g_holding[side]) hand.also = decima::kNoPiece;
        if (hand.also == decima::kNoPiece && hand.palm && hand.grab.Reaching(now) && !g_holding[side] && g_holding[1 - side] &&
            other.held_id != decima::kNoPiece && other.letting == Letting::No) {
            const auto piece = decima::FirstPiece(decima::HandSlot(hands.player, static_cast<int>(1 - side), *g_hand_tables));
            const auto box = CargoBoxIn({piece, other.held_id, {}}, hands.body);
            if (box && HoldsToo(piece, other.held_id, *hand.palm, hand.glove, *box)) {
                hand.also = other.held_id;
                hand.grab.Spend();
                hand.feel = std::max(hand.feel, CargoFeel::Taken);
            }
        }
        also[side] = hand.also;
    }
    const auto parted = FeelCargoHold(now, {g_player, hands.wrist_joints, g_holding, {g_hands[0].held_id, g_hands[1].held_id}, hands.drawn_palms, also});
    for (std::size_t side = 0; side < parted.size(); ++side)
        if (parted[side]) g_hands[side].also = decima::kNoPiece;
}

// Whether the held piece rests against a part of the body whose slot takes it. The hand feels it once, and then knows.
bool FeelLimbsLocked(std::uint64_t now, const HandsNow& hands, std::size_t side) {
    constexpr std::uint64_t kOpensMs = 250;  // the fingers take a moment, and the hand moves with them
    auto& hand = g_hands[side];
    std::optional<core::Limb> touched;
    if (g_holding[side] && hand.palm && hand.held_id != decima::kNoPiece && g_hands[1 - side].also != hand.held_id) {
        const auto piece = decima::FirstPiece(decima::HandSlot(hands.player, static_cast<int>(side), *g_hand_tables));
        if (const auto box = CargoBoxIn({piece, hand.held_id, {}}, hands.body)) touched = core::LimbUnder(*box, hands.limbs, static_cast<int>(side), hand.rest.touched());
    }
    const auto rests = hand.rest.Feel(now, touched, hand.palm.value_or(core::Vec3{}));
    if (rests && hand.fits == rests) {
        if (hand.stays != rests) hand.feel = std::max(hand.feel, CargoFeel::WouldStay);
        hand.stays = rests;
        hand.stays_at = now;
        return true;
    }
    if (!touched || now - hand.stays_at > kOpensMs) hand.stays.reset();
    return false;
}

// The arm and the bed can both be within reach behind a shoulder. Opening there
// tries the backpack first, so only that destination may signal that it fits.
void GuideRestLocked(std::size_t side, bool back, bool over, bool on_arm) {
    auto& hand = g_hands[side];
    if ((back || over) && hand.feel == CargoFeel::WouldStay) {
        hand.feel = CargoFeel::None;
        hand.hidden_rest = true;
    }
    if (!hand.hidden_rest) return;
    const bool bed = LoadsLocked(side);
    if (over || !hand.grab.closed() || (!bed && !hand.stays)) hand.hidden_rest = false;
    else if (!back && (bed || on_arm)) {
        // A new hint needs a current fit even during the grace period for opening on a limb.
        hand.feel = std::max(hand.feel, CargoFeel::WouldStay);
        hand.hidden_rest = false;
    }
}

}  // namespace

bool HandsNow::CanReachBack(std::size_t side, bool stowing) const {
    return !stowing && side < palms.size() && held && !(paused & (1u << side)) && palms[side] && shoulders[side] &&
           grip_input[side].index < .2f && grip_input[1 - side].grip < .6f && decima::CanGrabFromBack(*held, static_cast<int>(side)) &&
           core::AtBackpackShoulder(*palms[side], *shoulders[side], forward, up);
}

void FeelHandCargo(std::uint64_t now, const HandsNow& hands) {
    if (!g_ready) return;
    if (!CargoPose::Allows(hands.held) || !hands.player || AnotherCamera() ||
        reinterpret_cast<std::uintptr_t>(PlayerEntity()) != hands.player) {
        LoseCargoHands();
        return;
    }
    const std::lock_guard lock(g_lock);
    const bool new_player = g_player != hands.player;
    if (now < g_felt_at || now - g_felt_at > kFreshMs) ClearPieceTrace();
    if (new_player) {
        CancelCargoMotion();
        ClearPieceTrace();
        g_hands = {};
        g_drop = false;
        // A squeeze that crossed an actor change cannot pick up or drop anything for the next actor.
        if (g_player) for (auto& hand : g_hands) hand.grab.Feel(0, 0, 0, false);
    }
    g_player = hands.player;
    g_body = hands.body;
    g_felt_at = now;
    g_holding = hands.held->cargo;
    if ((hands.paused & 2u) || !hands.palms[1]) ClearPieceTrace();
    for (std::size_t side = 0; side < g_hands.size(); ++side) {
        auto& hand = g_hands[side];
        const auto& input = hands.grip_input[side];
        hand.palm = hands.paused & (1u << side) ? std::nullopt : hands.palms[side];
        hand.glove = hand.palm ? hands.glove_knuckles[side] : std::nullopt;
        ConfirmStow(hand, now, g_holding[side]);
        hand.grab.Feel(now, hands.curls[side].grip, hands.curls[side].index, hand.palm && !hand.stow, input.grip, input.index);
        NoteHipLocked(hands, side);
        const bool lists = side == 1 && CargoListHoldsLocked(now);  // its grip takes the piece of the list and no other
        if ((hands.elsewhere >> side & 1) || lists) hand.grab.Spend();  // a fist that pulls at an edge takes no box on its way down
        // An open hand must be observed by its own shoulder. The grip at the right hip can still draw equipment.
        const bool can_reach_back = !new_player && !lists && hands.CanReachBack(side, StowingLocked());
        hand.backpack.Feel(now, input.grip, input.index, can_reach_back);
        const auto& swing = hands.swings[side];
        if (!hand.palm || !swing ||
            (hand.toss && hand.toss->until != swing->tick + core::Swing::kReleaseMs)) hand.toss.reset();
        if (!g_holding[side]) {
            hand.held_id = decima::kNoPiece;
            hand.held_at.reset();
        } else if (hands.readback || now - hand.held_looked_at >= kLookMs) {
            hand.held_looked_at = now;
            const auto place = decima::HeldPlace(hands.player, static_cast<int>(side), *g_hand_tables, hand.held_id);
            hand.held_at = place ? std::optional(hands.body.Point(*place)) : std::nullopt;
        }
    }
    FeelBothLocked(now, hands);
    FeelGunSlapLocked(now, hands);
    for (std::size_t side = 0; side < g_hands.size(); ++side) {
        auto &hand = g_hands[side], &other = g_hands[1 - side];
        const auto& input = hands.grip_input[side];
        const auto& swing = hands.swings[side];
        const bool on_arm = FeelLimbsLocked(now, hands, side);
        FeelBedLocked(now, hands, side);
        // Without the hands' slots the game's state is unknown, and the hand keeps what it has.
        const bool slapped = hand.palm && SlapStowsLocked(side);
        const bool back = slapped || (hand.palm && hands.shoulders[side] &&
                                      core::BehindTheShoulder(*hand.palm, *hands.shoulders[side], hands.forward, hands.up));
        const bool over = hand.held_id != decima::kNoPiece && other.also == hand.held_id;
        GuideRestLocked(side, back, over, on_arm);
        const bool cue = back && !slapped && !over && g_holding[side] && hand.grab.closed() && !StowingLocked();
        constexpr float kMargin = .02f;  // reserve two centimetres for opening the hand, without changing the release area
        const bool inside = cue && core::BehindTheShoulder(*hand.palm, *hands.shoulders[side], hands.forward, hands.up, kMargin);
        hand.stow_cue.Feel(now, cue ? std::optional(*hand.palm - *hands.shoulders[side]) : std::nullopt, inside);
        const bool throw_open = !back && hand.palm && swing && swing->Fresh(now);
        const bool lets_go = hand.grab.LetsGo(now, hands.held->cargo[side], input.grip, input.index, throw_open) || (slapped && g_holding[side]);
        if (!lets_go) {
            hand.letting = Letting::No;
            hand.toss.reset();
            hand.goes.reset();
            hand.stow_asked = hand.put_down_felt = false;
            hand.opened_at = 0;
        } else if (hand.letting == Letting::No) {
            const bool load = !back && !throw_open && LoadsLocked(side);
            const auto limb = back || throw_open || load ? std::nullopt : hand.stays;
            hand.letting = over ? Letting::Over : back ? Letting::Back : load ? Letting::Load : limb ? Letting::Limb : Letting::Down;
            hand.goes = limb;
            const bool down = hand.letting == Letting::Down;
            hand.opened_at = !down ? 0 : throw_open ? swing->tick : now;
            hand.open_speed = down && throw_open ? core::Length(swing->velocity) : 0;
            if (down && throw_open) {
                const auto into_world = [&](core::Vec3 v) { return hands.body.right * v.x + hands.body.forward * v.y + hands.body.up * v.z; };
                hand.toss = CargoThrow{swing->tick + core::Swing::kReleaseMs, decima::kNoPiece,
                                 into_world(TossVelocity(swing->velocity)), into_world(swing->spin)};
                ThrowOpens(now, side, hand.open_speed);
            }
        }
    }
    NoteHeldBoxLocked(now, hands);
    WatchThrows(now);
}

bool DropFromBack() {
    if (!g_ready) return false;
    const std::lock_guard lock(g_lock);
    if (StowingLocked() || !g_hands[1].palm || !CurrentLocked(GetTickCount64())) return false;
    g_drop = true;
    return true;
}

std::array<CargoFeel, 2> TakeCargoFeel() {
    const std::lock_guard lock(g_lock);
    const auto take = [now = GetTickCount64()](Hand& hand) {
        const auto feel = std::exchange(hand.feel, CargoFeel::None);
        return feel == CargoFeel::None && hand.stow_cue.Take(now) ? CargoFeel::WouldStay : feel;
    };
    return {take(g_hands[0]), take(g_hands[1])};
}

CargoSample UpdateCargoSample(std::uint64_t now, const std::array<std::optional<core::Swing>, 2>& swings) {
    const std::lock_guard lock(g_lock);
    // The panel, focus or tracking may cancel a swing before the model is evaluated again.
    for (std::size_t i = 0; i < swings.size(); ++i) {
        auto& toss = g_hands[i].toss;
        if (toss && (!swings[i] || toss->until != swings[i]->tick + core::Swing::kReleaseMs)) toss.reset();
    }
    CargoSample sample;
    if (!g_ready) return sample;
    for (std::size_t side = 0; side < g_hands.size(); ++side) {
        auto& hand = g_hands[side];
        const bool catches = MayCatchLocked(side, now);
        sample.close[side] = catches || NearLocked(hand, now) || BedKeepsLocked(side, now);
        // What the Grip chose stays chosen until it opens. Once it is in the hand it is on its way no longer, and can be swung.
        const bool comes = (hand.grab.selected() && !g_holding[side]) || hand.grab.InFlight(now);
        sample.reserved[side] = catches || comes || hand.stow.has_value() || hand.toss.has_value() || hand.also != decima::kNoPiece;
        const bool current = CurrentLocked(now) && hand.palm;
        sample.known[side] = current && hand.looked_at && now >= hand.looked_at && now - hand.looked_at <= kNearMs;
        if (current && g_holding[side] && !sample.reserved[side] && hand.held_id != decima::kNoPiece &&
            now >= hand.held_id_at && now - hand.held_id_at <= kFreshMs) sample.held[side] = hand.held_id;
        hand.to_swing_id = sample.held[side].value_or(decima::kNoPiece);
    }
    return sample;
}

}  // namespace ds2
