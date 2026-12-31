#include "ds2/pcc_selection.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <mutex>
#include <string>

#include "core/json.h"
#include "decima/gun_ammo.h"
#include "decima/gun_give.h"
#include "decima/gun_select.h"
#include "decima/pcc_selection.h"
#include "decima/placement.h"
#include "ds2/find.h"
#include "ds2/hand_magazine.h"
#include "ds2/placement_aim.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

struct Selection {
    std::uintptr_t player, inventory, weapon;
    std::uint64_t tick;
    std::uint16_t before, desired;
    bool aiming;
};

decima::GunTables g_tables{};
decima::PopulatePccRows* g_populate = nullptr;
decima::QueuePccRow* g_queue = nullptr;
std::atomic<bool> g_enabled = false;
// "set gun.give 24" on the development host trades a stowed long gun of a save copy for gun 24, and zero trades it back.
// Always zero in the player's build.
const std::atomic<double>* g_give = nullptr;
const std::atomic<double>* g_reload_trial = nullptr;
decima::GunMaker g_make;
double g_given = 0;
std::uint16_t g_made_room = 0;  // the gun that comes back
std::uint16_t g_empty = 0;      // the gun made, until it is in the hand and loaded
struct GivenGun {
    std::uintptr_t player = 0, inventory = 0, weapon = 0;
    bool reload_trial = false;
} g_trial_gun;
void (*g_log)(const char*) = nullptr;
std::mutex g_lock;
std::optional<Selection> g_request;
std::uint64_t g_cycle_requests = 0, g_cycle_accepted = 0;
std::uint16_t g_before = 0, g_desired = 0, g_observed = 0;
enum class Result { None, Pending, Refused, Changed };
Result g_result = Result::None;

std::optional<decima::Placement> Read(std::uintptr_t player, bool aiming) {
    if (!g_enabled || !player || PlayerEntity() != reinterpret_cast<const void*>(player) ||
        AnotherCamera() || !Steered(GetTickCount64())) return {};
    const auto read = decima::ReadPlacement(player, g_tables);
    if (!read || read->tool < 104 || read->tool > 106 || !read->count ||
        (aiming ? read->state != 4 || !read->visible || !read->position : read->state != 2)) return {};
    return read;
}

bool Offered(const decima::Placement& read, std::uint16_t model) {
    return std::any_of(read.offers.begin(), read.offers.begin() + read.count,
                       [model](const auto& row) { return row.id == model; });
}

void Give(void* inventory) {
    const double wanted = g_give ? g_give->load() : 0;
    if (!wanted && !g_given) return;
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity()), owner = reinterpret_cast<std::uintptr_t>(inventory);
    if (g_trial_gun.weapon && (player != g_trial_gun.player || owner != g_trial_gun.inventory)) return;
    const bool stock = wanted && g_reload_trial && g_reload_trial->load() == wanted;
    if (g_empty && wanted == g_empty && stock == g_trial_gun.reload_trial) {
        static const auto types = decima::ResolveGunAmmoTables();
        const auto holds = types ? decima::LoadGun(player, g_tables, *types, g_empty, g_trial_gun.weapon, stock) : std::nullopt;
        if (holds && g_log) g_log(("gun.give: gun " + std::to_string(g_empty) + " is loaded with " +
                                  std::to_string(*holds) + (stock ? " and three spare rounds" : "")).c_str());
        if (holds) g_empty = 0;
    }
    if (wanted == g_given) return;
    const auto from = static_cast<std::uint16_t>(g_made_room ? g_given : 0);
    const auto to = wanted >= 1 && wanted <= 0xFFFF ? static_cast<std::uint16_t>(wanted) : g_made_room;
    decima::GunTrade trade{decima::GunTrade::NoGun};
    if (to) trade = decima::TradeLongGun(player, g_tables, owner, g_make, from, to, g_trial_gun.weapon);
    if (trade.result == decima::GunTrade::NotNow) return;  // at the next update
    g_given = wanted;
    if (trade.result != decima::GunTrade::Done || to == g_made_room) g_made_room = 0;
    else if (!g_made_room) g_made_room = trade.was;
    g_empty = g_made_room && trade.result == decima::GunTrade::Done && wanted > 0 ? to : 0;
    g_trial_gun = g_empty ? GivenGun{player, owner, trade.made, stock} : GivenGun{};
    constexpr const char* names[]{"", "is carried already", "found no long gun to trade", "is carried now", "was not made by the game"};
    char line[96];
    std::snprintf(line, sizeof line, "gun.give: gun %u %s, in the place of %u", to, names[trade.result], trade.was);
    if (to && g_log) g_log(line);
}

void Process(live::Original<decima::ProcessPccRows>& original, void* inventory) {
    ReturnOptics(reinterpret_cast<std::uintptr_t>(PlayerEntity()));
    Give(inventory);
    std::optional<Selection> request;
    {
        const std::lock_guard lock(g_lock);
        if (g_enabled && g_request && reinterpret_cast<std::uintptr_t>(inventory) == g_request->inventory) {
            request = g_request;
            g_request.reset();
        }
    }
    if (!request) {
        original(inventory);
        return;
    }
    const auto now = GetTickCount64();
    const auto read = Read(request->player, request->aiming);
    const auto gun = read ? decima::PlayersGun(request->player, g_tables) : std::nullopt;
    const auto menu_conflicts = read && read->menu && ((read->menu->flags & 1) ||
        std::any_of(read->menu->commands.begin(), read->menu->commands.begin() + read->menu->count,
                    [](const auto& command) { return command && command->pending; }));
    bool queued = false;
    if (gun && gun->weapon == request->weapon && now >= request->tick && now - request->tick <= 250 &&
        read->project == request->before && Offered(*read, request->desired) && !menu_conflicts &&
        decima::PccInventoryOwner(request->player, g_tables, *gun) == request->inventory) {
        // The inventory update owns these rows. The game's builder populates the list for the current PCC.
        g_populate(inventory, 0, -1);
        if (auto* command = decima::NativeProjectCommand(g_tables, request->desired)) {
            ClearPlacementAim();
            g_queue(command, 0);
            queued = true;
        }
    }
    original(inventory);
    const auto after = queued ? decima::ReadPlacement(request->player, g_tables) : std::nullopt;
    const std::lock_guard lock(g_lock);
    g_observed = after ? after->project : 0;
    g_result = g_observed == request->desired ? Result::Changed : Result::Refused;
}

}  // namespace

void StartPccSelection(const live::Host& host, const decima::GunTables& tables) {
    g_tables = tables;
    g_log = host.log;
    g_make = {reinterpret_cast<decima::EmptyGunSlot*>(Find(host, decima::kEmptyGunSlot)),
              reinterpret_cast<decima::FillGunSlot*>(Find(host, decima::kFillGunSlot))};
    g_given = g_made_room = g_empty = 0;
    g_trial_gun = {};
    g_give = host.value("gun.give", 0);
    g_reload_trial = host.value("gun.reload_trial", 0);
    g_populate = reinterpret_cast<decima::PopulatePccRows*>(Find(host, decima::kPopulatePccRows));
    g_queue = reinterpret_cast<decima::QueuePccRow*>(Find(host, decima::kQueuePccRow));
    auto* process = Find(host, decima::kProcessPccRows);
    g_enabled = g_populate && g_queue && process && live::Hook<Process>::Set(host, process);
}

void StopPccSelection() {
    const std::lock_guard lock(g_lock);
    g_enabled = false;
    g_request.reset();
    g_result = Result::None;
    g_cycle_requests = g_cycle_accepted = 0;
}

bool PccProjectsAvailable(std::uintptr_t player) { return Read(player, false).has_value(); }

std::uint8_t PccActiveCategory(std::uintptr_t player) {
    const auto read = Read(player, false);
    if (!read) return 0;
    const auto end = read->offers.begin() + read->count;
    const auto active = std::find_if(read->offers.begin(), end, [&](const auto& row) { return row.id == read->project; });
    return active == end ? 0 : static_cast<std::uint8_t>(active->category);
}

core::GearList PccProjectWheel(std::uintptr_t player, unsigned page) {
    core::GearList rows;
    rows.tab = core::GearTab::Projects;
    rows.page = page;
    const auto read = Read(player, false);
    if (!read || page > read->count / rows.kMax) return rows;
    for (unsigned i = page * rows.kMax; i < read->count; ++i) {
        if (rows.count == rows.kMax) {
            rows.more = true;
            break;
        }
        const auto& entry = read->offers[i];
        rows.rows[rows.count++] = {static_cast<std::uint8_t>(i + 1), core::Gear::Cqp, entry.id == read->project,
                                   entry.id, entry.category};
    }
    return rows;
}

bool RequestPccProject(std::uintptr_t player, std::uint16_t model, bool aiming) {
    const auto read = Read(player, aiming);
    const auto gun = read ? decima::PlayersGun(player, g_tables) : std::nullopt;
    const auto inventory = gun ? decima::PccInventoryOwner(player, g_tables, *gun) : 0;
    if (!inventory || read->count < 2) return false;
    if (!model) {
        const auto end = read->offers.begin() + read->count;
        const auto active = std::find_if(read->offers.begin(), end, [&](const auto& row) { return row.id == read->project; });
        if (active == end) return false;
        model = (active + 1 == end ? read->offers.begin() : active + 1)->id;
    }
    if (model == read->project || !Offered(*read, model)) return false;
    const auto now = GetTickCount64();
    const std::lock_guard lock(g_lock);
    if (g_result == Result::Pending && (!g_request || (now >= g_request->tick && now - g_request->tick <= 250)))
        return false;
    g_request = Selection{player, inventory, gun->weapon, now, read->project, model, aiming};
    g_before = read->project;
    g_desired = model;
    g_observed = 0;
    g_result = Result::Pending;
    return true;
}

bool PccCommand(std::string_view request, char* answer, std::size_t size) {
    constexpr std::string_view prefix = "gun project select ";
    if (request != "gun project" && request != "gun project next" && !request.starts_with(prefix)) return false;
    bool accepted = g_enabled.load();
    if (request != "gun project") {
        std::uint16_t model = 0;
        if (request.starts_with(prefix)) {
            const auto id = request.substr(prefix.size());
            const auto parsed = std::from_chars(id.data(), id.data() + id.size(), model);
            if (parsed.ec != std::errc{} || parsed.ptr != id.data() + id.size() || !model) accepted = false;
        }
        if (accepted) accepted = RequestPccProject(reinterpret_cast<std::uintptr_t>(PlayerEntity()), model, true);
    }
    const std::lock_guard lock(g_lock);
    const auto now = GetTickCount64();
    if (request == "gun project next") {
        ++g_cycle_requests;
        if (accepted) ++g_cycle_accepted;
    }
    if (g_request && now >= g_request->tick && now - g_request->tick > 250) {
        g_request.reset();
        g_result = Result::Refused;
    }
    constexpr const char* names[]{"none", "pending", "refused", "changed"};
    const auto reply = core::Json().Add("ok", accepted).Add("result", names[static_cast<unsigned>(g_result)])
        .Add("cycle_requests", g_cycle_requests).Add("cycle_accepted", g_cycle_accepted)
        .Add("previous", g_before).Add("desired", g_desired).Add("observed", g_observed).Text();
    std::snprintf(answer, size, "%s", reply.c_str());
    return true;
}

}  // namespace ds2
