#include "ds2/vehicle_beside.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#include "core/json.h"
#include "core/pose.h"
#include "decima/hand_state.h"
#include "ds2/hand_cargo_state.h"

namespace ds2 {

using namespace hand_cargo;

namespace {

constexpr float kNearEnough = 9;       // from the middle of a vehicle, before its bed is worth reading
constexpr float kBesideHim = 2.5f;     // from his chest to the bed
constexpr float kParked = .03f, kTurned = .01f;  // between two looks. A vehicle that rolls takes no box
constexpr std::uint64_t kLastsMs = 300;

constexpr core::Vec3 kChest{0, 0, 1.2f};  // over the ground, in his own axes

const std::atomic<double>* g_mode = nullptr;  // set once, before the hands run
std::atomic<bool> g_off = false;              // a count did not add up

struct Bed {
    std::uintptr_t entity, slot;
    core::BedBox box;
};
// Under the lock of the cargo hands.
std::vector<Bed> g_beds;  // of the vehicles seen, which are few
std::optional<Beside> g_beside;
std::optional<decima::VehicleNear> g_seen;  // the nearest one of the last look, parked or not
std::uint64_t g_looked = 0;

double Mode() { return g_mode ? g_mode->load() : 0; }

const std::optional<decima::VehicleTables>& Tables() {
    static const auto tables = decima::ResolveVehicleTables();
    return tables;
}

std::optional<core::BedBox> BedOf(const decima::VehicleNear& vehicle) {
    {
        const std::lock_guard lock(g_lock);
        for (const auto& bed : g_beds) if (bed.entity == vehicle.entity && bed.slot == vehicle.slot) return bed.box;
    }
    const auto box = decima::ReadBed(vehicle, *Tables());
    if (!box) return {};
    const std::lock_guard lock(g_lock);
    if (g_beds.size() >= 16) g_beds.clear();
    g_beds.push_back({vehicle.entity, vehicle.slot, *box});
    return box;
}

bool Parked(const std::optional<decima::VehicleNear>& before, const decima::VehicleNear& now) {
    return before && before->entity == now.entity && before->slot == now.slot && core::Length(before->frame.Point(now.frame.position)) < kParked &&
           core::Length(before->frame.forward - now.frame.forward) < kTurned;
}

void ForgetLocked() {
    g_beside.reset();
    g_seen.reset();
    g_bed_hands = {};
}

std::string At(const std::optional<core::Vec3>& at) {
    return at ? core::Json().Add("x", at->x).Add("y", at->y).Add("z", at->z).Text() : "null";
}

// Where a trial brings a box, in the player's own axes: over the bed on the side next to him, and not at its very ends.
std::optional<core::Vec3> SpotLocked(const Beside& beside) {
    if (!g_body) return {};
    const auto& [low, high] = beside.bed;
    const auto chest = decima::InVehicle(*g_body, kChest, beside.vehicle.frame);
    const float edge = std::min(.3f, (high.y - low.y) / 4);
    const core::Vec3 spot{std::clamp(chest.x, low.x, high.x), std::clamp(chest.y, low.y + edge, high.y - edge), high.z + .3f};
    return decima::InVehicle(beside.vehicle.frame, spot, *g_body);  // the same way back
}

void Say(const std::string& line) {
    if (g_log) g_log(("vehicle cargo: " + line).c_str());
}

}  // namespace

void StartVehicleCargo(const live::Host& host) {
    g_mode = host.value("cargo.vehicle", 0);
    const std::lock_guard lock(g_lock);
    ForgetLocked();
    g_beds.clear();
    g_looked = 0;
}

bool VehicleActs() { return Mode() >= 2 && !g_off; }

const Beside* BesideLocked(std::uint64_t now) {
    return g_beside && (now < g_beside->at || now - g_beside->at <= kLastsMs) ? &*g_beside : nullptr;
}

void SeeVehicle(std::uint64_t now) {
    if (!g_ready) return;
    std::uintptr_t player = 0;
    decima::BodyFrame body{};
    std::array<std::uint64_t, 2> held{decima::kNoPiece, decima::kNoPiece};
    std::optional<decima::VehicleNear> before;
    {
        const std::lock_guard lock(g_lock);
        if (!(Mode() >= 1) || !g_player || !g_body || !CurrentLocked(now)) {
            if (g_beside || g_seen) ForgetLocked();
            return;
        }
        if (now >= g_looked && now - g_looked < kLookMs) return;
        g_looked = now;
        player = g_player;
        body = *g_body;
        before = g_seen;
        for (std::size_t side = 0; side < held.size(); ++side) if (g_holding[side]) held[side] = g_hands[side].held_id;
    }
    const auto& tables = Tables();
    const auto found = tables ? decima::ReadVehiclesNear(player, *tables) : std::nullopt;
    if (!found) return;  // the game fills its list at this moment, and the last look holds for a while
    std::optional<Beside> best;
    float least = kBesideHim;
    for (std::size_t i = 0; i < found->count; ++i) {
        const auto& vehicle = found->all[i];
        const auto chest = decima::InVehicle(body, kChest, vehicle.frame);
        if (!(core::Length(chest) < kNearEnough)) continue;
        const auto bed = BedOf(vehicle);
        const float away = bed ? core::FromBed(*bed, chest) : least;
        if (!(away < least)) continue;
        least = away;
        best = Beside{now, vehicle, *bed};
    }
    const auto seen = best ? std::optional(best->vehicle) : std::nullopt;
    if (best && !Parked(before, best->vehicle)) best.reset();
    if (best) {
        for (int side : {0, 1}) {
            const auto slot = held[side] == decima::kNoPiece ? 0 : decima::HandSlot(player, side, *g_hand_tables);
            const auto piece = decima::FirstPiece(slot);
            if (piece && decima::PieceId(piece) == held[side] && decima::SlotPieceCount(slot) == 1 && g_fits(piece, best->vehicle.slot) == 0)
                best->fits[side] = held[side];
        }
    }
    const std::lock_guard lock(g_lock);
    if (player != g_player) return;
    g_seen = seen;
    if (!best && g_beside) g_bed_hands = {};
    g_beside = best;
}

std::optional<decima::VehicleNear> VehicleToMoveWith(std::uint64_t now) {
    if (!VehicleActs()) return {};
    std::optional<decima::VehicleNear> seen;
    {
        const std::lock_guard lock(g_lock);
        if (const auto* beside = BesideLocked(now)) seen = beside->vehicle;
    }
    const auto vehicle = seen ? decima::ReadVehicle(*seen, *Tables()) : std::nullopt;
    return vehicle && Parked(seen, *vehicle) ? vehicle : std::nullopt;
}

bool CountMoved(const core::LoadCount& before, const std::optional<core::LoadCount>& after, std::uint64_t id, bool onto_vehicle) {
    const std::string piece = "piece " + std::to_string(id) + (onto_vehicle ? " onto the vehicle" : " off the vehicle");
    if (after && core::OnlyMoved(before, *after, id, onto_vehicle)) {
        Say(piece + ", which has " + std::to_string(before.vehicle.size()) + " -> " + std::to_string(after->vehicle.size()));
        const std::lock_guard lock(g_lock);
        ++(onto_vehicle ? g_loaded : g_unloaded);
        return true;
    }
    if (after && core::NothingMoved(before, *after)) {
        Say(piece + ": the game left it where it was");
        return false;
    }
    g_off = true;
    const auto count = [](const core::LoadCount& load) {
        return std::to_string(load.vehicle.size()) + " + " + std::to_string(load.hand.size()) + " + " + std::to_string(load.others.size());
    };
    Say(piece + ": THE COUNT DOES NOT ADD UP. On the vehicle, in the hand and elsewhere on him: " + count(before) + " before, " +
        (after ? count(*after) : std::string("not readable")) + " after. No box moves again until the game is opened anew");
    return false;
}

std::string VehicleReportLocked(std::uint64_t now) {
    if (!(Mode() >= 1)) return "null";
    const auto hand = [](const BedHand& bed) {
        return core::Json().Raw("palm", At(bed.palm)).Add("at", bed.reach.at()).Add("box_at", bed.box_at).Add("rested", bed.reach.rested())
            .Add("keeps", bed.reach.keeps()).Add("loads", bed.load.loads()).Text();
    };
    core::Json json;
    json.Add("acts", VehicleActs()).Add("off", g_off.load()).Add("known", Tables().has_value()).Add("loaded", g_loaded).Add("unloaded", g_unloaded);
    const auto* beside = BesideLocked(now);
    if (!beside) return json.Raw("beside", "null").Text();
    const auto pieces = decima::SlotPieceCount(beside->vehicle.slot);
    return json.Raw("beside", core::Json().Add("kind", beside->vehicle.motorcycle ? "motorcycle" : "truck")
            .Add("id", std::to_string(beside->vehicle.id)).Raw("pieces", pieces ? std::to_string(*pieces) : "null")
            .Raw("low", At(beside->bed.low)).Raw("high", At(beside->bed.high)).Raw("spot", At(SpotLocked(*beside)))
            .Add("fits_left", beside->fits[0] != decima::kNoPiece).Add("fits_right", beside->fits[1] != decima::kNoPiece).Text())
        .Raw("left", hand(g_bed_hands[0])).Raw("right", hand(g_bed_hands[1])).Text();
}

}  // namespace ds2
