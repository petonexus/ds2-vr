// What the arms report says of cargo, and the trace of one piece for a trial.
#include <windows.h>

#include <algorithm>
#include <charconv>
#include <span>
#include <string>

#include "core/json.h"
#include "ds2/air_catch.h"
#include "ds2/cargo_label.h"
#include "ds2/cargo_list.h"
#include "ds2/cargo_throw.h"
#include "ds2/gun_slap.h"
#include "ds2/hand_cargo_state.h"
#include "ds2/load_settle.h"
#include "ds2/vehicle_beside.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

std::string Point(const std::optional<core::Vec3>& point) {
    if (!point) return "null";
    return core::Json().Add("x", point->x).Add("y", point->y).Add("z", point->z).Text();
}

constexpr std::array kLimbs{"left arm", "right arm"};
constexpr std::array kPlaces{"elsewhere", "canteen", "holster"};  // as core::HipPlace has them

std::string Describe(const Hand& hand, bool close, std::uint64_t now) {
    // Decimal strings preserve the full identity in readers with 53-bit numbers.
    const auto id = [](std::uint64_t piece) { return piece == decima::kNoPiece ? "null" : core::JsonText(std::to_string(piece)); };
    const auto nearest = now - hand.looked_at <= kNearMs ? hand.nearest_id : decima::kNoPiece;
    const auto held = now - hand.held_id_at <= kFreshMs ? hand.held_id : decima::kNoPiece;
    const bool located = held != decima::kNoPiece && hand.held_at && now - hand.held_looked_at <= kLookMs + kFreshMs;
    return core::Json().Add("tries", hand.tries).Add("asked", hand.asked).Add("taken", hand.taken).Add("refused", hand.refused)
        .Add("put_down", hand.put_down).Add("thrown", hand.thrown).Add("stowed", hand.stowed).Add("from_back", hand.from_back)
        .Add("stow_requests", hand.stow_requests).Add("stow_blocked", hand.stow_blocked)
        .Add("stow_unconfirmed", hand.stow_unconfirmed).Raw("stow_pending_id", id(hand.stow ? hand.stow->id : decima::kNoPiece))
        .Raw("nearest_id", id(nearest)).Raw("asked_id", id(hand.asked_id)).Raw("taken_id", id(hand.taken_id))
        .Raw("held_id", id(held)).Raw("from_back_id", id(hand.from_back_id)).Raw("to_swing_id", id(hand.to_swing_id))
        .Raw("put_down_id", id(hand.down_id)).Raw("stowed_id", id(hand.stow_id)).Raw("thrown_id", id(hand.thrown_id))
        .Add("near", close).Add("nearest", hand.nearest).Add("nearest_gap", hand.gap).Raw("nearest_box", Point(hand.box))
        .Raw("last_refusal", hand.refusal ? core::JsonText(hand.refusal) : "null").Add("hastened", hand.hastened)
        .Raw("release_ms", hand.release_ms ? std::to_string(*hand.release_ms) : "null").Add("release_speed", hand.open_speed)
        .Raw("palm", Point(hand.palm)).Raw("nearest_at", nearest != decima::kNoPiece ? Point(hand.nearest_at) : "null")
        .Raw("also", id(hand.also)).Add("handed_over", hand.handed_over).Add("put_on", hand.put_on)
        .Add("off_body", hand.off_body).Add("left_on", hand.left_on).Raw("off_body_id", id(hand.off_body_id))
        .Raw("closed_at", hand.closed_at ? core::JsonText(kPlaces[static_cast<std::size_t>(*hand.closed_at)]) : "null")
        .Raw("against", hand.rest.touched() ? core::JsonText(kLimbs[static_cast<std::size_t>(*hand.rest.touched())]) : "null").Add("fits", hand.fits.has_value())
        .Raw("rests", hand.stays ? core::JsonText(kLimbs[static_cast<std::size_t>(*hand.stays)]) : "null")
        .Add("held_tick", located ? hand.held_looked_at : 0).Raw("held_at", located ? Point(hand.held_at) : "null").Text();
}

}  // namespace

std::string HandCargoReport() {
    const auto now = GetTickCount64();
    const std::lock_guard lock(g_lock);
    const auto pack = g_ready && g_hand_tables && CurrentLocked(now)
                          ? decima::PlayerSlot(g_player, decima::kBackSlot, *g_hand_tables) : 0;
    const auto count = decima::SlotPieceCount(pack), units = decima::SlotUnits(pack);
    return core::Json().Add("ready", g_ready.load()).Add("tick", g_felt_at).Add("holds_ended", CargoHoldsEnded())
        .Raw("left", Describe(g_hands[0], NearLocked(g_hands[0], now), now))
        .Raw("right", Describe(g_hands[1], NearLocked(g_hands[1], now), now))
        .Raw("back_count", count ? std::to_string(*count) : "null").Raw("back_units", units ? std::to_string(*units) : "null").Raw("holds", CargoHoldReport())
        .Raw("label", HeldBoxReportLocked(now)).Raw("list", CargoListReportLocked(now)).Raw("air", AirCatchReportLocked(now))
        .Raw("vehicle", VehicleReportLocked(now)).Raw("settle", LoadSettleReportLocked())
        .Raw("throws", ThrowReport()).Raw("slap", GunSlapReportLocked()).Text();
}

std::string HandCargoInventory() {
    constexpr auto missing = R"({"ok": false, "why": "no stable current cargo inventory"})";
    std::uintptr_t player{};
    decima::HandTables tables{};
    {
        const std::lock_guard lock(g_lock);
        if (!g_ready || !g_hand_tables || !CurrentLocked(GetTickCount64())) return missing;
        player = g_player;
        tables = *g_hand_tables;
    }
    const auto inventory = decima::ReadCargoInventory(player, tables);
    if (!inventory || inventory != decima::ReadCargoInventory(player, tables)) return missing;
    std::uintptr_t bed = 0;  // of the vehicle beside him, while the mod looks for one
    {
        const std::lock_guard lock(g_lock);
        if (!g_ready || player != g_player || !CurrentLocked(GetTickCount64())) return missing;
        if (const auto* beside = BesideLocked(GetTickCount64())) bed = beside->vehicle.slot;
    }
    const auto vehicle = bed ? decima::ReadSlotPieces(bed) : std::nullopt;
    if (bed && (!vehicle || vehicle != decima::ReadSlotPieces(bed))) return missing;
    std::string worn = "[";
    const auto limbs = decima::ReadWornPieces(player, tables);
    for (std::size_t i = 0; i < limbs.count; ++i) worn += (i ? "," : "") + core::JsonText(std::to_string(limbs.pieces[i].id));
    const auto ids = [](const decima::SlotPieces& slot) {
        std::string result = "[";
        for (unsigned i = 0; i < slot.count; ++i) {
            if (i) result += ',';
            result += core::JsonText(std::to_string(slot.ids[i]));
        }
        return result + ']';
    };
    return core::Json().Add("ok", true).Raw("back", ids(inventory->back)).Raw("left", ids(inventory->left))
        .Raw("right", ids(inventory->right)).Add("back_units", inventory->back.units)
        .Add("left_units", inventory->left.units).Add("right_units", inventory->right.units)
        .Raw("worn", worn + ']').Raw("vehicle", vehicle ? ids(*vehicle) : "null").Text();
}

std::string HandCargoTrace(std::string_view request, bool start) {
    const auto missing = [](const char* why) { return core::Json().Add("ok", false).Add("why", why).Text(); };
    const auto separator = request.find(' ');
    const auto identity = request.substr(0, separator);
    std::size_t offset = 0;
    bool stop = false;
    if (separator != request.npos) {
        auto index = request.substr(separator + 1);
        if ((stop = index.starts_with("stop "))) index.remove_prefix(5);
        const auto end = index.data() + index.size();
        const auto parsed = std::from_chars(index.data(), end, offset);
        if (start || parsed.ec != std::errc{} || parsed.ptr != end) return missing("need a cargo sample offset");
    }
    if (identity.empty() || identity.size() > 20) return missing("need a cargo ID");
    auto id = decima::kNoPiece;
    const auto end = identity.data() + identity.size();
    const auto parsed = std::from_chars(identity.data(), end, id);
    if (parsed.ec != std::errc{} || parsed.ptr != end || id == decima::kNoPiece) return missing("need a cargo ID");
    std::array<PieceTrace::Sample, kTracePage> page;
    std::optional<CargoThrow> release;
    std::uint64_t capture = 0, read_at = 0, released_at = 0;
    std::size_t count = 0, total = 0;
    {
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        if (!g_ready || !g_cargo_lookup || !CurrentLocked(now) || !g_hands[1].palm)
            return missing("no current cargo observation");
        if (start) {
            const auto slot = decima::HandSlot(g_player, 1, *g_hand_tables);
            if (!g_holding[1] || decima::PieceId(decima::FirstPiece(slot)) != id)
                return missing("the right hand does not hold this piece");
            g_piece_trace = PieceTrace{++g_trace_serial, id, now, g_player};
            BeginCargoMotionProbe(g_piece_trace->serial, id, now);
            return core::Json().Add("ok", true).Add("piece_id", identity).Add("capture", g_piece_trace->serial).Text();
        }
        if (!g_piece_trace || g_piece_trace->id != id || g_piece_trace->player != g_player)
            return missing("the cargo observation was interrupted or replaced");
        const auto& trace = *g_piece_trace;
        if (stop) {
            if (trace.serial != offset) return missing("the cargo observation was replaced");
            ClearPieceTrace();
            return core::Json().Add("ok", true).Text();
        }
        total = trace.count;
        if (offset > total) return missing("cargo sample offset is past the observation");
        count = std::min(total - offset, page.size());
        std::copy_n(trace.samples.begin() + offset, count, page.begin());
        capture = trace.serial;
        read_at = now;
        release = trace.release;
        released_at = trace.released_at;
    }
    return CargoTraceReply({identity, capture, offset, total, read_at, released_at}, std::span(page).first(count), release);
}

}  // namespace ds2
