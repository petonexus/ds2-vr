#include "ds2/cargo_list.h"

#include <algorithm>
#include <array>
#include <mutex>
#include <utility>
#include <vector>

#include "core/json.h"
#include "decima/hand_cargo.h"
#include "decima/hand_state.h"
#include "decima/piece_facts.h"
#include "ds2/cargo_label.h"
#include "ds2/hand_cargo_state.h"
#include "ds2/load_settle.h"
#include "ds2/vehicle_list.h"
#include "ds2/wheel_take.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

constexpr std::uint64_t kAskedMs = 150;    // the headset's thread asks in each of its frames, and one can be late
constexpr std::uint64_t kAgainMs = 500;    // a piece can fall off him while he looks at the list
constexpr std::uint64_t kTakingMs = 500;   // as long as the request for the piece lasts, see wheel_take.cpp
constexpr std::size_t kMostPieces = 256;   // as decima::SlotPieces, for a truck holds more than he does

struct Item {
    std::uintptr_t piece;
    core::CargoRow row;
};
struct Load {
    std::uint64_t asked = 0, took = 0, read = 0;
    std::uintptr_t player = 0;
    bool vehicle = false;  // the load of the vehicle beside him, not his own
    std::vector<Item> items;
    std::uint64_t opened = 0, taken = 0, refused = 0;  // for the report
};
Load g_load;  // under g_lock

// Each thread reads the clock for itself, so the time that the other one wrote down can be a tick ahead. That is still now.
bool Within(std::uint64_t now, std::uint64_t since, std::uint64_t ms) { return since && (now < since || now - since <= ms); }
bool AskedLocked(std::uint64_t now) { return Within(now, g_load.asked, kAskedMs); }

}  // namespace

void WantCargoList(std::uint64_t now, std::uintptr_t player, bool vehicle) {
    const std::lock_guard lock(g_lock);
    if (!AskedLocked(now) || g_load.player != player || g_load.vehicle != vehicle) {
        g_load.items.clear();
        g_load.read = 0;
        ++g_load.opened;
        if (g_log) g_log(vehicle ? "cargo list: open, for the hand at the vehicle" : "cargo list: open, for the hand behind his back");
    }
    g_load.vehicle = vehicle;
    g_load.asked = now;
    g_load.player = player;
}

std::optional<core::CargoPage> CargoListNow(std::uint64_t now, unsigned lit) {
    const std::lock_guard lock(g_lock);
    if (!g_ready || !AskedLocked(now) || !g_load.read) return {};
    core::CargoPage page;
    page.vehicle = g_load.vehicle;
    page.total = static_cast<unsigned>(g_load.items.size());
    if (!page.total) return page;
    page.first = std::min(lit, page.total - 1) / core::CargoPage::kRows * core::CargoPage::kRows;
    page.count = std::min(page.total - page.first, core::CargoPage::kRows);
    for (unsigned i = 0; i < page.count; ++i) page.rows[i] = g_load.items[page.first + i].row;
    return page;
}

bool TakeFromCargoList(std::uint64_t now, const core::CargoRow& row) {
    std::uintptr_t player = 0, piece = 0;
    bool vehicle = false;
    {
        const std::lock_guard lock(g_lock);
        const auto item = std::ranges::find_if(g_load.items, [&](const Item& one) { return one.row.id == row.id; });
        if (item == g_load.items.end() || !item->row.fits) {
            ++g_load.refused;
            if (g_log) g_log("cargo list: the lit piece does not fit the right hand, or is not on him any more");
            return false;
        }
        player = g_load.player;
        piece = item->piece;
        vehicle = g_load.vehicle;
        g_load.took = now;
        ++g_load.taken;
        if (g_log) g_log("cargo list: the lit piece is asked for");  // what became of it: the lines of the wheel, wheel_take.cpp
    }
    TakeFromWheel(now, player, piece, row.id, vehicle);
    return true;
}

void FillCargoList(const void* plugin, std::uint64_t now) {
    if (!g_ready) return;
    std::uintptr_t player = 0;
    bool vehicle = false;
    {
        const std::lock_guard lock(g_lock);
        if (!AskedLocked(now) || g_load.player != g_player || (g_load.read && now - g_load.read < kAgainMs)) return;
        const auto part = decima::PlayersPickup(plugin, g_player);
        if (!part || part->side != 1) return;
        player = g_player;
        vehicle = g_load.vehicle;
    }
    static const auto text = decima::ResolvePieceText();
    std::array<decima::WornPiece, kMostPieces> found{};
    const auto count = vehicle ? PiecesOnVehicle(now, found) : decima::PiecesCarried(player, *g_hand_tables, found);
    const auto slot = decima::HandSlot(player, 1, *g_hand_tables);
    const bool empty = slot && !decima::FirstPiece(slot);
    std::vector<Item> items;
    items.reserve(count + 1);
    unsigned on_back = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto piece = found[i].piece;
        const auto id = found[i].id;
        on_back += found[i].kind == decima::kBackSlot;
        // A piece that cannot be read is still one that he carries: its row has dashes.
        const auto facts = decima::ReadPieceFacts(piece, id, text).value_or(core::CargoFacts{});
        items.push_back({piece, {id, facts, empty && g_fits(piece, slot) == 0}});
    }
    if (on_back > 1 && MaySettleLoad()) items.push_back({0, {decima::kNoPiece, {}, true, true}});
    const std::lock_guard lock(g_lock);
    if (player != g_player || player != g_load.player || vehicle != g_load.vehicle) return;
    g_load.items = std::move(items);
    g_load.read = now;
}

bool CargoListHoldsLocked(std::uint64_t now) {
    return AskedLocked(now) || Within(now, g_load.took, kTakingMs);
}

std::string CargoListReportLocked(std::uint64_t now) {
    std::string rows = "[";
    if (AskedLocked(now)) for (const auto& item : g_load.items) {
        if (rows.size() > 1) rows += ", ";
        rows += core::Json().Add("id", std::to_string(item.row.id)).Add("fits", item.row.fits).Add("settles", item.row.settles).Raw("facts", DescribeFacts(item.row.facts)).Text();
    }
    return core::Json().Add("open", AskedLocked(now)).Add("vehicle", g_load.vehicle).Add("opened", g_load.opened).Add("taken", g_load.taken).Add("refused", g_load.refused)
        .Raw("rows", rows + "]").Text();
}

}  // namespace ds2
