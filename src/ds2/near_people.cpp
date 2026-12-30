#include "ds2/near_people.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <numbers>
#include <span>
#include <string>

#include "core/json.h"
#include "decima/arm_pose.h"
#include "decima/hand_cargo.h"
#include "decima/hand_state.h"
#include "decima/near_camera.h"
#include "decima/player_meshes.h"
#include "decima/truck_cabin.h"
#include "ds2/battery_watch.h"
#include "ds2/eyes.h"
#include "ds2/find.h"
#include "ds2/own_gear.h"
#include "ds2/player_fit.h"
#include "ds2/rope_report.h"
#include "ds2/scene_self.h"
#include "ds2/shoulder_sensor.h"
#include "ds2/steering.h"
#include "ds2/view_report.h"
#include "ds2/worn_row.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kWatchMs = 3000, kFreshMs = 1000;

decima::PeoplesMovers g_movers;
std::atomic<bool> g_in_sight = false;
std::atomic<std::uint64_t> g_kept = 0, g_vehicles = 0, g_watched_until = 0;

using Fade = decima::VehicleFade;
std::array<std::array<std::atomic<std::uint64_t>, Fade::Count>, 2> g_fades{};
struct LocalRide {
    decima::DrivenSample sample{};
    const void* player = nullptr;
    std::uint64_t at = 0;
};
std::atomic<LocalRide> g_local{};
struct MeshCounts {
    std::atomic<std::uint64_t> samples = 0, messages = 0, restored = 0;
};
MeshCounts g_truck, g_bike;
std::atomic<std::uint64_t> g_asked_visible = 0;  // times a parked vehicle was asked to stay visible
std::atomic<bool> g_mesh_hook = false;
struct RiddenCarrier {
    const void *cord = nullptr, *entity = nullptr;
    std::uint64_t at = 0;
};
std::atomic<RiddenCarrier> g_carrier{};  // whose cord took itself out of sight under the player, and when
std::atomic<bool> g_outside = false;
std::atomic<const void*> g_own_body = nullptr;  // only compared: he is the same one before the fall and on the way back
std::atomic<std::uint64_t> g_outside_kept = 0, g_outside_others = 0;  // answers on the way back: his body and its load, and all else that went
std::atomic<std::uint64_t> g_carrier_messages = 0, g_carrier_restored = 0, g_carrier_kept = 0;
std::atomic<std::uint64_t> g_body_kept = 0;  // updates of his body that the game wanted as a shadow only
struct EyesNow {
    HeadNow head;
    std::uint64_t tick = 0;
};
std::atomic<EyesNow> g_eyes{};
struct PalmsNow {
    std::array<core::Vec3, 2> at{};
    std::array<bool, 2> tracked{};
    std::uint64_t tick = 0;
};
std::atomic<PalmsNow> g_palms{};
std::atomic<bool> g_over_shoulder = false;
std::atomic<float> g_aside = 0;  // degrees between his look and the way his body faces
std::atomic<std::uint64_t> g_folded_until = 0;  // a jump or a climb has his body under his eyes until that tick
constexpr float kNotAsked = 360;
std::array<std::atomic<float>, 2> g_arm_aside{kNotAsked, kNotAsked};  // degrees from his look to what each arm carries, in this frame
std::array<std::atomic<float>, 2> g_arm_shown{};                      // how far he looks at it on purpose (ArmLook)
struct GearCounts {
    struct Worst {  // of the last second
        GearSeen seen;
        int links = 0;
        std::uint64_t tick = 0;
    };
    std::atomic<std::uint64_t> messages = 0, faded = 0;
    std::atomic<Worst> worst{};
};
GearCounts g_pack, g_load;
HeldPieces g_held;
struct GearTrace {  // what the last question about one piece came to
    const void* entity = nullptr;
    const char* why = "";
    bool pack = false;
    GearSeen seen;
    int links = 0;
    float least = 0, came = -1, own = -1, left = -1;  // opacities: asked for, after the piece itself, after the mod. -1 is none
    std::uint64_t at = 0;
    int arm = -1;                    // that carries it, 0 the left one, or HeldPieces::kWaist
    std::array<float, 2> hands{9, 9};  // metres from it, in a look over the shoulder
};
std::optional<decima::PlayerMeshTables> g_mesh_tables;
struct AppliedGloves {
    const void* model = nullptr;
    const void* player = nullptr;
    std::uintptr_t parts = 0, resource = 0;
    std::uint8_t item = 0;
    using Parts = std::bitset<decima::GloveMeshes::kCapacity>;
    Parts body;  // a mesh that loads late can turn out to be a hand after all
    Parts bare;  // his own hands, which only the view shows
    bool operator==(const AppliedGloves&) const = default;
};
std::atomic<AppliedGloves> g_glove_fit{};
std::atomic<decima::GloveReport> g_glove_report{};  // the last answer for the player's own model
struct MeshPass {
    AppliedGloves fit;
    const decima::GloveMeshes& meshes;
    AppliedGloves::Parts before;  // the bare hands of the last pass
    bool started = false, applied = false;
};
thread_local MeshPass* g_mesh_pass = nullptr;
std::atomic<decima::SetMeshShown*> g_set_mesh_shown = nullptr;
std::atomic<std::uintptr_t> g_bare_parts = 0;  // the list with hands that only the view shows, or 0
std::atomic<bool> g_bare_seen = false;         // these were in sight since the resolver was last asked for them
thread_local bool g_setting = false;           // it is the view that shows or hides one now

struct Seen {
    const void* entity = nullptr;
    std::array<double, 3> place{};
    core::Vec3 right{};  // of the entity, in the world
    std::uint64_t at = 0;
};
std::mutex g_lock;
std::array<Seen, 16> g_seen;    // the people noted lately, the oldest given up first
std::array<Seen, 8> g_parked;   // and the motorcycles that nobody here rides
std::array<GearTrace, 24> g_traced;  // the backpack and the cargo asked about lately

void Trace(const GearTrace& now) {
    const std::lock_guard lock(g_lock);
    auto* slot = &g_traced[0];
    for (auto& old : g_traced) {
        if (old.entity == now.entity) {
            slot = &old;
            break;
        }
        if (old.at < slot->at) slot = &old;
    }
    *slot = now;
}

void Note(std::span<Seen> kept, const void* entity, std::uint64_t now) {
    const auto frame = decima::ReadEntityFrame(entity);
    if (!frame) return;
    const std::lock_guard lock(g_lock);
    Seen* slot = &kept[0];
    for (auto& seen : kept) {
        if (seen.entity == entity) {
            slot = &seen;
            break;
        }
        if (seen.at < slot->at) slot = &seen;
    }
    *slot = {entity, frame->position, frame->right, now};
}

// The pieces on his back, as the game lists them.
class BackPieces {
public:
    static constexpr std::size_t kMost = 64;
    void Set(std::span<const void* const> pieces) noexcept {
        for (std::size_t i = 0; i < kMost; ++i) pieces_[i].store(i < pieces.size() ? pieces[i] : nullptr, std::memory_order_relaxed);
    }
    std::array<const void*, kMost> Get() const noexcept {
        std::array<const void*, kMost> now;
        for (std::size_t i = 0; i < kMost; ++i) now[i] = pieces_[i].load(std::memory_order_relaxed);
        return now;
    }

private:
    std::array<std::atomic<const void*>, kMost> pieces_{};
};
BackPieces g_back;
std::atomic<bool> g_rides = false;  // the board, where nothing that he wears is before his eyes for him to look at

// Reads what is in his hands, on his limbs and on his back, once a frame, by the worker that comes first. False when it cannot.
bool ReadSlots(const void* player, std::uint64_t now) {
    static const auto tables = decima::ResolveHandTables();
    static std::atomic<std::uint64_t> noted = 0;
    if (!tables) return false;
    if (auto before = noted.load(); before != now && noted.compare_exchange_strong(before, now)) {
        const auto address = reinterpret_cast<std::uintptr_t>(player);
        g_rides = RidingBoard(address);
        g_held.Reads(now);
        std::array<const void*, 16> found{}, left{}, right{}, waist{};
        const auto count = decima::PiecesAtHand(address, *tables, found);
        decima::PiecesOnArm(address, 0, *tables, left);
        decima::PiecesOnArm(address, 1, *tables, right);
        decima::PiecesAtWaist(address, *tables, waist);
        const auto on = [&](const auto& place, const void* piece) { return std::ranges::find(place, piece) != place.end(); };
        for (std::size_t i = 0; i < count; ++i)
            g_held.Holds(found[i], now, on(left, found[i]) ? 0 : on(right, found[i]) ? 1 : on(waist, found[i]) ? HeldPieces::kWaist : -1);
        std::array<const void*, BackPieces::kMost> back{};
        g_back.Set(std::span<const void* const>(back).first(decima::PiecesOnBack(address, *tables, back)));
    }
    return true;
}

// The game calls this on its workers for every entity that fades near its camera, every frame. Only an answer of yes
// for a known person or vehicle changes the result. The people report still counts only people.
bool OnNearCamera(live::Original<decima::NearCameraTest>& original, void* component) {
    const bool fading = original(component);
    if (fading && g_outside.load(std::memory_order_relaxed)) {
        if (!decima::OnPlayer(component, g_own_body.load(std::memory_order_relaxed))) {
            g_outside_others.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        g_outside_kept.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    const bool keep = fading && g_in_sight.load(std::memory_order_relaxed);
    const auto now = GetTickCount64();
    const bool watched = now < g_watched_until.load(std::memory_order_relaxed);
    if (!keep && !watched) return fading;
    const void* person = decima::PersonOf(component, g_movers);
    if (!person) {
        const auto carrier = g_carrier.load();
        if (keep && carrier.at && now - carrier.at <= kFreshMs) {
            if (decima::EntityOf(component) == carrier.cord) return false;
            if (decima::OnCarrier(component, carrier.entity, PlayerEntity())) {
                g_carrier_kept.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
        }
        Fade observed;
        if (!keep || !decima::VehicleAtCamera(component, g_movers, &observed)) return fading;
        g_fades[observed.bike ? 1 : 0][observed.opacity].fetch_add(1, std::memory_order_relaxed);
        g_vehicles.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    if (watched) Note(g_seen, person, now);
    if (!keep) return fading;
    g_kept.fetch_add(1, std::memory_order_relaxed);
    return false;
}

void OnVehicleMeshAlpha(live::Original<decima::VehicleMeshAlpha>& original, void* vehicle, void* message) {
    original(vehicle, message);
    if (!g_in_sight.load(std::memory_order_relaxed)) return;
    const auto local = g_local.load();
    if (!local.at || vehicle != local.sample.entity || GetTickCount64() - local.at > kRideLastsMs ||
        local.player != PlayerEntity() || AnotherCamera()) return;
    auto& counts = local.sample.bike ? g_bike : g_truck;
    ++counts.messages;
    if (decima::ShowDrivenVehicle(vehicle, message, local.sample, g_movers, RideCamera())) ++counts.restored;
}

// He hangs on a rope and looks over his shoulder, or a jump or a climb has folded his body under his eyes. Only his hands are drawn
// then (HandsOnly), so what he wears goes as well.
bool OnlyHands(std::uint64_t now) {
    return (g_over_shoulder.load(std::memory_order_relaxed) && LastRope(now).mode >= 0) || now < g_folded_until.load(std::memory_order_relaxed);
}

// What decides about a piece that he wears now. The hands are placed by the body as it is at this moment: in a vehicle it moves on.
WornLook LookAt(const decima::WornBox& worn, std::uint64_t now) {
    WornLook look{g_rides, g_over_shoulder.load(std::memory_order_relaxed)};
    look.only_hands = OnlyHands(now);
    if (const int arm = g_held.Arm(worn.entity); arm >= 0) look.looks = g_arm_shown[arm].load(std::memory_order_relaxed);
    const auto palms = g_palms.load();
    const auto body = look.over_shoulder && now <= palms.tick + 200 ? PlayerBody() : std::nullopt;
    if (!body) return look;
    for (std::size_t side = 0; side < palms.at.size(); ++side) {
        const auto& palm = palms.at[side];
        const auto off = body->right * palm.x + body->forward * palm.y + body->up * palm.z;
        const auto& at = body->position;
        if (palms.tracked[side]) look.hands[side] = FromBox(worn, {at[0] + off.x, at[1] + off.y, at[2] + off.z});
    }
    return look;
}

// Runs on the workers, once a frame for the backpack and for every piece on it.
void FadeGear(void* component, void* message, GearCounts& counts, std::optional<float> came) {
    if (!g_in_sight.load(std::memory_order_relaxed) || AnotherCamera()) return;
    const auto eyes = g_eyes.load();
    const auto* player = PlayerEntity();
    const auto now = GetTickCount64();
    const bool fresh = eyes.tick && now - eyes.tick <= 100;
    const auto worn = fresh && ReadSlots(player, now) ? decima::WornBy(component, player, g_back.Get(), &counts == &g_pack) : std::nullopt;
    // 1 in his hands, on his arms and at his waist, and as it leaves them, nothing on his back and nothing on the board. A look over
    // the shoulder takes a rack on an arm away as well, while the other hand is not there. On the board a look at it shows it.
    const auto look = worn ? LookAt(*worn, now) : WornLook{};
    const float least = worn ? g_held.Least(worn->entity, now, look) : 1;
    const int arm = worn ? g_held.Arm(worn->entity) : -1;
    if (arm >= 0) {
        const float aside = FromLook(*worn, eyes.head);
        auto& nearest = g_arm_aside[arm];
        for (float before = nearest.load(); aside < before && !nearest.compare_exchange_weak(before, aside);) {}
    }
    const auto own = decima::AskedOpacity(message);
    GearTrace trace{decima::EntityOf(component), !fresh ? "no eyes" : !worn ? "no box on him" : look.over_shoulder && arm >= 0 ? "a hand is there" : "held", &counts == &g_pack, {}, worn ? worn->links : 0, least,
                    came.value_or(-1.f), own.value_or(-1.f), own.value_or(-1.f), now, worn ? g_held.Place(worn->entity) : -1, look.hands};
    if (least == 1) {
        if (worn || trace.pack) Trace(trace);
        return;
    }
    ++counts.messages;
    auto seen = SeeGear(*worn, eyes.head);
    seen.light = std::max(look.only_hands ? 0 : seen.light, least);
    if (const auto worst = counts.worst.load(); now - worst.tick > 1000 || seen.light < worst.seen.light)
        counts.worst.store({seen, worn->links, now});
    trace.why = "whole";
    if (seen.light < 1) {
        const bool dimmed = decima::DimMesh(message, seen.light);
        if (dimmed) ++counts.faded;
        trace.why = dimmed ? "faded" : "less already";
    }
    trace.seen = seen;
    trace.left = decima::AskedOpacity(message).value_or(-1.f);
    Trace(trace);
}

void OnBackpackMeshAlpha(live::Original<decima::GearMeshAlpha>& original, void* component, void* message) {
    const auto came = decima::AskedOpacity(message);
    original(component, message);
    FadeGear(component, message, g_pack, came);
}

void OnCargoMeshAlpha(live::Original<decima::GearMeshAlpha>& original, void* component, void* message) {
    // What he holds, wears on a limb or just threw is whole at once, although it may have faded on his back or near the game's camera.
    if (g_in_sight.load(std::memory_order_relaxed) && !AnotherCamera() && g_held.Least(decima::EntityOf(component), GetTickCount64()) > 0)
        decima::FillMesh(message);
    const auto came = decima::AskedOpacity(message);
    original(component, message);
    FadeGear(component, message, g_load, came);
}

// The cord of a floating carrier takes itself away while the player rides it in first person, and that names the carrier under his
// eyes. The camera test above then keeps the carrier and its load. On the workers, like the above.
void OnCarrierMeshAlpha(live::Original<decima::CarrierMeshAlpha>& original, void* cord, void* message) {
    const auto asked = decima::AskedOpacity(message);
    original(cord, message);
    if (!asked || !g_in_sight.load(std::memory_order_relaxed) || decima::AskedOpacity(message) != 0.f || !WalkersView() ||
        !decima::RidesCarrier(PlayerEntity())) return;
    ++g_carrier_messages;
    // Kept from the camera test too, or the fade alone would ask for zero.
    g_carrier.store({decima::EntityOf(cord), decima::CarrierOfCord(cord), GetTickCount64()});
    if (decima::ShowRiddenCarrier(message, asked)) ++g_carrier_restored;
}

// With nobody driving, the game takes a parked vehicle away as its camera leans over it: ask it to keep it, as it can ask itself.
// The one the player drives, or has just left, keeps the proven reply above. Runs on the workers, so only atomics are touched.
void OnVehicleCameraFade(live::Original<decima::VehicleCameraFade>& original, void* vehicle) {
    if (g_in_sight.load(std::memory_order_relaxed) && !AnotherCamera()) {
        const auto local = g_local.load();
        const auto now = GetTickCount64();
        const bool driven = local.at && vehicle == local.sample.entity && now - local.at <= 100;
        if (!driven && now < g_watched_until.load(std::memory_order_relaxed) && decima::IsMotorcycle(vehicle, g_movers))
            Note(g_parked, vehicle, now);
        if (!driven && decima::KeepVehicleVisible(vehicle, g_movers)) g_asked_visible.fetch_add(1, std::memory_order_relaxed);
    }
    original(vehicle);
}

// The option applies on foot and in the board rider's own stereo view. Looking back on a rope and folding during
// a jump or climb can bring the shoulders up to the eyes, so those still hide the body even without the option.
const void* HandsOnly(std::uint64_t now) {
    if (!g_in_sight.load(std::memory_order_relaxed) || AnotherCamera()) return nullptr;
    if (PlayerFit().On(core::FitKey::GlovesOnly)) {
        if (const auto* player = FootPlayer(now)) return player;
        const auto* rider = PlayerEntity();
        if (RidingBoard(reinterpret_cast<std::uintptr_t>(rider)) && !RideCamera() &&
            GameEyes().Showing(now) == Drawn::Pair && !GameEyes().OnScreen()) return rider;
    }
    return OnlyHands(now) ? PlayerEntity() : nullptr;
}

// At the first part of a native pass, under the model's lock. The resolver can send a scripted notice before getting to the
// parts, so the skin is checked again.
void Begin(MeshPass& pass) {
    pass.started = true;
    const auto& mine = pass.fit;
    const auto current = mine.model ? PartsToLeaveOut(HandsOnly(GetTickCount64()), mine.model, *g_mesh_tables, nullptr, pass.before) : LeftOut{};
    pass.applied = current.meshes && current.player == mine.player && *current.meshes == pass.meshes;
    if (pass.applied) g_glove_fit.store(mine);
    g_bare_parts = pass.applied && mine.bare.any() ? mine.parts : 0;
    auto* set = g_set_mesh_shown.load();
    if (!set) return;
    // Under a suit the game hides his own two hands. They stand in for it, and go again when it comes back. What the game has
    // to say about them itself follows later in this pass.
    const bool shown = pass.applied && !decima::ModelHidden(mine.model);
    g_setting = true;
    for (std::size_t i = 0; i < pass.before.size(); ++i) {
        const bool bare = pass.applied && mine.bare[i];
        if (bare || pass.before[i]) set(pass.meshes.Part(i), bare && shown);
    }
    g_setting = false;
}

// The game shows that hand by itself from now on, so nobody has to hide it afterwards.
void GiveBack(const void* part) {
    const auto list = g_bare_parts.load(std::memory_order_relaxed), at = reinterpret_cast<std::uintptr_t>(part);
    if (!list || at < list || at - list >= decima::GloveMeshes::kCapacity * decima::GloveMeshes::kPartBytes) return;
    auto fit = g_glove_fit.load();
    fit.bare.reset((at - list) / decima::GloveMeshes::kPartBytes);
    g_glove_fit.store(fit);
    if (g_mesh_pass) g_mesh_pass->fit.bare = fit.bare;
}

void OnSetMeshShown(live::Original<decima::SetMeshShown>& original, void* part, bool shown) {
    auto* pass = g_mesh_pass;
    const auto index = pass ? pass->meshes.Index(part) : std::nullopt;
    if (index && !pass->started) Begin(*pass);
    if (shown && !g_setting) GiveBack(part);
    const bool bare = index && pass->applied && pass->fit.bare[*index] && !decima::ModelHidden(pass->fit.model);
    original(part, shown || bare);
}

void OnSetMeshShadowOnly(live::Original<decima::SetMeshShadowOnly>& original, void* part, bool shadow_only) {
    auto* pass = g_mesh_pass;
    const auto index = pass ? pass->meshes.Index(part) : std::nullopt;
    if (!index) return original(part, shadow_only);
    const bool first = !pass->started;
    if (first) Begin(*pass);
    if (!pass->applied) return original(part, shadow_only);
    original(part, shadow_only || pass->meshes.body[*index]);
    if (!first) return;
    // The root has already set the native shadow rule for all meshes. Refine only the player's owned geometry
    // here, under the same render update. The game's hierarchy and its glove visibility decisions stay in place.
    for (std::size_t i = 0; i < pass->meshes.size; ++i) {
        if (i != *index && pass->meshes.body[i]) original(pass->meshes.Part(i), true);
    }
}

void ResolveModelWithGloves(live::Original<decima::ApplyModelVisibility>& original, void* component, MeshPass& pass) {
    auto* previous = g_mesh_pass;
    g_mesh_pass = &pass;
    __try {
        original(component);
    } __finally {
        g_mesh_pass = previous;
    }
}

void ResolveModel(live::Original<decima::ApplyModelVisibility>& original, void* component) {
    const auto previous = g_glove_fit.load();
    decima::GloveReport report;
    const auto before = previous.model == component && decima::OwnsParts(previous.player, previous.parts) ? previous.bare : AppliedGloves::Parts{};
    auto [player, gloves] = g_mesh_tables ? PartsToLeaveOut(HandsOnly(GetTickCount64()), component, *g_mesh_tables, &report, before) : LeftOut{};
    if (gloves && gloves->bare.any() && !g_set_mesh_shown.load()) gloves.reset();
    if (report.state != decima::GloveState::OtherModel) g_glove_report.store(report);
    if (gloves) {
        MeshPass pass{{component, player, gloves->parts, gloves->resource, gloves->item, gloves->body, gloves->bare}, *gloves, before};
        // Something else in the game can hide such a hand again. Asked once for each time, or a part that cannot be shown would
        // have the resolver go over everything in every frame.
        const bool hidden_again = report.dark && g_bare_seen.exchange(false);
        if (report.bare && !report.dark) g_bare_seen = true;
        if ((pass.fit != previous || hidden_again) && !decima::RefreshPlayerMeshes(component, player, *g_mesh_tables))
            return original(component);
        return ResolveModelWithGloves(original, component, pass);
    }
    if (g_mesh_tables && previous.model == component && previous.player &&
        decima::RefreshPlayerMeshes(component, previous.player, *g_mesh_tables)) {
        g_glove_fit.store({});
        if (before.any()) {  // his own hands go under the suit again
            const decima::GloveMeshes meshes{0, previous.parts, 0, before.size(), 0, AppliedGloves::Parts{}.set(), {}, {}};
            MeshPass pass{{}, meshes, before};
            return ResolveModelWithGloves(original, component, pass);
        }
    }
    return original(component);
}

// The game's first person draws the player as a shadow only on the board, on the floating carrier and while the breath is held.
// In the headset he stays, whole or with the gloves only. A scope and the game's other views keep the rule.
void OnModelVisibility(live::Original<decima::ApplyModelVisibility>& original, void* component) {
    const auto* player = g_in_sight.load(std::memory_order_relaxed) && !AnotherCamera() ? PlayerEntity() : nullptr;
    if (!player || !(WalkersView() || RidingBoard(reinterpret_cast<std::uintptr_t>(player)))) return ResolveModel(original, component);
    if (decima::ApplyShownBody(component, player, [](void* model, void* context) {
            ResolveModel(*static_cast<live::Original<decima::ApplyModelVisibility>*>(context), model);
        }, &original)) g_body_kept.fetch_add(1, std::memory_order_relaxed);
}

std::optional<LocalRide> RideAt(std::uint64_t now) {
    const auto local = g_local.load();
    if (local.player && local.player == PlayerEntity() && !AnotherCamera() &&
        RideCamera() == (local.sample.bike ? 181u : 182u) && now >= local.at && now - local.at <= kRideLastsMs) return local;
    return {};
}

std::optional<LocalRide> TruckAt(std::uint64_t now) {
    const auto local = RideAt(now);
    return local && !local->sample.bike ? local : std::nullopt;
}

bool SameRide(const LocalRide& local) {
    const auto current = g_local.load();
    return current.player == local.player && current.sample.entity == local.sample.entity &&
           current.sample.driver == local.sample.driver;
}

std::string DescribeTruck() {
    const auto now = GetTickCount64();
    const auto local = TruckAt(now);
    auto reading = local ? decima::ReadTruckCabin(local->sample, g_movers) : decima::TruckCabin{};
    if (local && !SameRide(*local)) reading = {};
    constexpr std::array states{"driver", "resource", "model", "pose", "stick", "sampled"};
    core::Json json;
    json.Add("ok", reading.sample.has_value()).Add("state", states[reading.state]).Add("tick", now);
    if (!reading.sample) return json.Text();
    const auto& [truck, stick, index, steering, angle, drive, longitudinal] = *reading.sample;
    const auto frame = [](const decima::BodyFrame& pose) {
        const auto vec = [](core::Vec3 axis) { return views::Numbers(std::array{axis.x, axis.y, axis.z}); };
        return core::Json().Raw("position", views::Numbers(pose.position)).Raw("right", vec(pose.right))
            .Raw("forward", vec(pose.forward)).Raw("up", vec(pose.up)).Text();
    };
    const auto cap = decima::TruckHandle(*reading.sample);
    return json.Add("camera", 182).Add("index", index).Add("steering", steering).Add("angle", angle)
        .Raw("handle", cap ? views::Numbers(*cap) : "null")
        .Add("drive", drive).Add("longitudinal", longitudinal).Raw("truck", frame(truck)).Raw("stick", frame(stick)).Text();
}

}  // namespace

void ObserveRide(const void* state, const void* player) {
    if (!g_in_sight.load(std::memory_order_relaxed)) return;
    const auto sample = decima::DrivenVehicle(state, player, g_movers);
    if (!sample) {
        g_local.store({});
        return;
    }
    g_local.store({*sample, player, GetTickCount64()});
    ++(sample->bike ? g_bike : g_truck).samples;
}

std::optional<LocalCab> LocalTruckCab(std::uint64_t now) {
    const auto local = TruckAt(now);
    if (!local) return {};
    const auto cab = decima::ReadTruckStick(local->sample, g_movers);
    if (!cab || !SameRide(*local)) return {};
    return LocalCab{local->sample.entity, *cab};
}

std::optional<LocalBars> LocalBikeBars(std::uint64_t now, const std::optional<LocalBars>& before) {
    const auto local = RideAt(now);
    if (!local || !local->sample.bike) return {};
    const bool known = before && before->bike == local->sample.entity;
    const auto bars = decima::ReadBikeBars(local->sample, g_movers, known ? std::optional(before->sample.index) : std::nullopt);
    if (!bars.sample || !SameRide(*local)) return {};
    return LocalBars{local->sample.entity, *bars.sample};
}

std::optional<std::array<std::optional<decima::RideWeapon>, 2>> RideWeapons() {
    const auto local = RideAt(GetTickCount64());
    return local ? decima::ReadRideWeapons(local->sample, g_movers) : std::nullopt;
}

core::RideGauge FollowBattery(std::uint64_t now) {
    static const auto tables = decima::ResolveBatteryTables();
    const auto local = RideAt(now);
    return WristBattery().Follow(now, local ? std::optional(local->sample) : std::nullopt, [](const decima::DrivenSample& ride) {
        return tables ? decima::ReadRideBattery(ride, g_movers, *tables)
                      : decima::RideBattery{.state = decima::BatteryState::Tables, .bike = ride.bike};
    });
}

// Why only the gloves are in sight, or why the whole body still is.
std::string DescribeGloves() {
    constexpr std::array states{"shown", "not seen yet", "no part list", "no hand parts", "one hand", "hands hidden", "no body parts",
                                "shared geometry"};
    const auto now = GetTickCount64();
    const bool chosen = PlayerFit().On(core::FitKey::GlovesOnly), on = chosen || HandsOnly(now);
    const auto report = g_glove_report.load();
    const char* state = !on ? "off" : !g_mesh_tables ? "no game table" : !g_in_sight.load() || AnotherCamera() ? "another camera"
        : !HandsOnly(now) ? "not on foot" : states[static_cast<std::size_t>(report.state)];
    constexpr std::array<const char*, static_cast<std::size_t>(decima::PartUnread::Count)> reasons{"part", "no_mesh", "mesh", "skeleton", "joint"};
    core::Json unread;
    for (std::size_t i = 0; i < reasons.size(); ++i) if (report.unread[i]) unread.Add(reasons[i], report.unread[i]);
    std::string fingers;  // of every part that carries some: its index, what else it brings, whose, and what is done with it
    for (const auto& part : std::span(report.fingers).first(report.finger_parts)) {
        constexpr std::array reach{"hand", "arm", "body"};
        constexpr std::array sides{"", "left", "right", "both"};
        fingers += (fingers.empty() ? "" : ", ") + core::Json().Add("part", part.part).Add("reach", reach[static_cast<std::size_t>(part.reach)])
            .Add("side", sides[part.sides]).Add("shown", part.shown).Add("shadow", part.shadow).Add("kept", part.kept).Text();
    }
    return core::Json().Add("on", chosen).Add("state", state).Add("aside_deg", g_aside.load()).Add("folded", now < g_folded_until.load()).Add("body_hidden", g_glove_fit.load().player && report.state == decima::GloveState::Shown)
        .Add("item", report.item).Add("parts", report.parts).Add("covers", report.covers).Add("body", report.body).Add("gloves", report.gloves)
        .Add("hands", report.hands).Add("bare", report.bare).Raw("unread", unread.Text()).Raw("fingers", "[" + fingers + "]").Raw("worn", DescribeWornRow()).Text();
}

void NoteEyes(const decima::ViewFrustum& neutral, const core::Pose& head, bool folded) {
    const auto to_world = [&](core::Vec3 v) {
        std::array<float, 3> at{};
        for (std::size_t i = 0; i < 3; ++i) at[i] = neutral.axis_right[i] * v.x + neutral.axis_up[i] * v.y - neutral.axis_forward[i] * v.z;
        return core::Vec3{at[0], at[1], at[2]};
    };
    const auto off = to_world(head.position);
    const auto axis = [&](core::Vec3 v) { return to_world(core::Rotate(head.orientation, v)); };
    const auto& at = neutral.position;
    const HeadNow now{{at[0] + off.x, at[1] + off.y, at[2] + off.z}, axis({1, 0, 0}), axis({0, 1, 0}), axis({0, 0, -1})};
    g_eyes.store({now, GetTickCount64()});
    static OverShoulder over;  // only the thread that steers the camera comes here
    g_over_shoulder.store(over.Follow(now, PlayerBody()), std::memory_order_relaxed);
    g_aside.store(over.aside(), std::memory_order_relaxed);
    constexpr std::uint64_t kSlowFrameMs = 250;
    const auto tick = GetTickCount64();
    if (folded) g_folded_until.store(tick + kSlowFrameMs, std::memory_order_relaxed);
    if (OnlyHands(tick)) {
        HideShoulderSensor(tick + kSlowFrameMs);
        HideWornRow(tick + kSlowFrameMs);
    }
    static std::array<ArmLook, 2> looks;
    for (std::size_t arm = 0; arm < looks.size(); ++arm) {
        const float aside = g_arm_aside[arm].exchange(kNotAsked);
        g_arm_shown[arm].store(looks[arm].Follow(aside < kNotAsked ? std::optional(aside) : std::nullopt, tick), std::memory_order_relaxed);
    }
}

void NoteHands(std::uint64_t now, const std::array<std::optional<core::Vec3>, 2>& palms) {
    PalmsNow noted{{}, {}, now};
    for (std::size_t side = 0; side < palms.size(); ++side)
        if (palms[side]) noted.at[side] = *palms[side], noted.tracked[side] = true;
    g_palms.store(noted);
}

// Each piece on his back and what the last second made of it, one that nobody asked about too, then what else was asked about.
std::string DescribeGear() {
    static const auto tables = decima::ResolveHandTables();
    const auto now = GetTickCount64();
    std::array<const void*, 24> back{};
    const auto count = tables ? decima::PiecesOnBack(reinterpret_cast<std::uintptr_t>(PlayerEntity()), *tables, back) : 0;
    std::array<GearTrace, 24> traced;
    {
        const std::lock_guard lock(g_lock);
        traced = g_traced;
    }
    std::string rows;
    const auto add = [&](const void* entity, const GearTrace* trace, bool on_back) {
        core::Json row;
        row.Add("id", static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(entity) >> 4)).Add("back", on_back).Add("pack", trace && trace->pack).Add("why", trace ? trace->why : "no box on him");
        const auto hangs = decima::HangsFrom(entity);
        std::string above;
        for (int i = 0; i < hangs.count; ++i)
            above += (i ? ", " : "") + (hangs.above[i] == PlayerEntity() ? "\"him\"" : std::to_string(static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(hangs.above[i]) >> 4)));
        row.Raw("above", "[" + above + "]").Add("placed", hangs.placed).Raw("box", views::Numbers(hangs.box)).Add("mover", static_cast<unsigned>(hangs.mover));
        if (trace) row.Add("light", trace->seen.light).Add("inside_deg", trace->seen.inside).Add("off_cm", 100 * trace->seen.off)
                      .Add("links", trace->links).Add("least", trace->least).Add("came", trace->came).Add("own", trace->own).Add("left", trace->left)
                      .Add("arm", trace->arm == 0 ? "left" : trace->arm == 1 ? "right" : trace->arm == HeldPieces::kWaist ? "waist" : "").Raw("hands_cm", views::Numbers(std::array{100 * trace->hands[0], 100 * trace->hands[1]}));
        rows += (rows.empty() ? "" : ", ") + row.Text();
    };
    const auto lately = [&](const GearTrace& trace) { return trace.entity && now - trace.at <= kFreshMs; };
    const auto mine = std::span(back).first(count);
    for (const auto* entity : mine) {
        const auto found = std::ranges::find_if(traced, [&](const GearTrace& trace) { return trace.entity == entity && lately(trace); });
        add(entity, found == traced.end() ? nullptr : &*found, true);
    }
    for (const auto& trace : traced)
        if (lately(trace) && std::ranges::find(mine, trace.entity) == mine.end()) add(trace.entity, &trace, false);
    return "[" + rows + "]";
}

std::string VehicleFades() {
    const auto gear = [](GearCounts& counts) {
        const auto worst = counts.worst.load();
        return core::Json().Add("messages", counts.messages.load()).Add("faded", counts.faded.load()).Add("light", worst.seen.light)
            .Add("inside_deg", worst.seen.inside).Add("off_cm", 100 * worst.seen.off).Add("links", worst.links).Text();
    };
    const auto stats = [](const auto& counts) {
        return core::Json().Add("unknown", counts[Fade::Unknown].load()).Add("invisible", counts[Fade::Invisible].load())
            .Add("partial", counts[Fade::Partial].load()).Add("opaque", counts[Fade::Opaque].load()).Text();
    };
    const auto local = g_local.load();
    const auto age = GetTickCount64() - local.at;
    core::Json driver;
    driver.Add("camera_set", RideCamera()).Add("truck_samples", g_truck.samples.load());
    driver.Add("hook", g_mesh_hook.load()).Add("messages", g_truck.messages.load()).Add("restored", g_truck.restored.load());
    driver.Add("bike_samples", g_bike.samples.load()).Add("bike_messages", g_bike.messages.load()).Add("bike_restored", g_bike.restored.load());
    driver.Add("asked_visible", g_asked_visible.load());
    if (local.at) driver.Add("age_ms", age);
    if (local.at && age <= 100 && g_in_sight.load()) driver.Add("opacity", local.sample.opacity);
    const auto carrier = core::Json().Add("messages", g_carrier_messages.load()).Add("restored", g_carrier_restored.load())
        .Add("kept", g_carrier_kept.load()).Text();
    return core::Json().Raw("truck", stats(g_fades[0])).Raw("motorbike", stats(g_fades[1])).Raw("driver", driver.Text())
        .Raw("carrier", carrier).Raw("backpack", gear(g_pack)).Raw("load", gear(g_load)).Raw("pieces", DescribeGear()).Add("body_kept", g_body_kept.load())
        .Raw("gloves", DescribeGloves()).Text();
}

void StartNearPeople(const live::Host& host) {
    auto* place = Find(host, decima::kNearCameraTest);
    g_movers = decima::PeoplesMoversAt(place);
    if (!g_movers.tables[0] || !live::Hook<OnNearCamera>::Set(host, place)) {
        host.log("near people: people fade near the eyes, as the game has it");
    }
    auto* alpha = Find(host, decima::kVehicleMeshAlpha);
    g_mesh_hook = g_movers.vehicles[0] && decima::IsVehicleMeshAlpha(alpha) &&
                   live::Hook<OnVehicleMeshAlpha>::Set(host, alpha);
    if (!g_mesh_hook) host.log("vehicle: mesh opacity handler unavailable, keeping the original response");
    auto* fade = Find(host, decima::kVehicleCameraFade);
    if (!g_movers.vehicles[0] || !decima::IsVehicleCameraFade(fade) || !live::Hook<OnVehicleCameraFade>::Set(host, fade))
        host.log("vehicle: camera fade unavailable, a parked vehicle can vanish as the camera leans over it");
    auto* carrier = Find(host, decima::kCarrierMeshAlpha);
    if (!decima::IsCarrierMeshAlpha(carrier) || !live::Hook<OnCarrierMeshAlpha>::Set(host, carrier))
        host.log("carrier: mesh opacity handler unavailable, the floating carrier vanishes under its rider");
    auto* pack = Find(host, decima::kBackpackMeshAlpha);
    auto* cargo = Find(host, decima::kCargoMeshAlpha);
    if (!decima::IsBackpackMeshAlpha(pack) || !decima::IsCargoMeshAlpha(cargo) ||
        !live::Hook<OnBackpackMeshAlpha>::Set(host, pack) || !live::Hook<OnCargoMeshAlpha>::Set(host, cargo))
        host.log("own gear: opacity handlers unavailable, the backpack can cover a corner of the view");
    StartWornRow(host);
    auto* visibility = Find(host, decima::kApplyModelVisibility);
    if (!decima::IsApplyModelVisibility(visibility) || !live::Hook<OnModelVisibility>::Set(host, visibility)) {
        host.log("body: player model visibility unavailable, so he vanishes on the board, on a carrier and with the breath held");
    } else {
        auto* mesh_shadow = Find(host, decima::kSetMeshShadowOnly);
        const auto tables = decima::PlayerMeshTablesAt(mesh_shadow);
        if (tables && live::Hook<OnSetMeshShadowOnly>::Set(host, mesh_shadow)) g_mesh_tables = tables;
        auto* shown = Find(host, decima::kSetMeshShown);
        if (tables && shown && live::Hook<OnSetMeshShown>::Set(host, shown)) g_set_mesh_shown = reinterpret_cast<decima::SetMeshShown*>(shown);
        else host.log("gloves only: hands under a suit cannot be shown, so such a suit stays in sight");
    }
}

void KeepPeopleInSight(bool on) { g_in_sight.store(on, std::memory_order_relaxed); }

void KeepBodyInSight(bool outside) {
    if (const auto* player = PlayerEntity()) g_own_body.store(player, std::memory_order_relaxed);
    g_outside.store(outside, std::memory_order_relaxed);
}

void StopNearPeople() {
    const auto gloves = g_glove_fit.exchange({});
    if (g_mesh_tables && gloves.player && gloves.model) decima::RefreshPlayerMeshes(gloves.model, gloves.player, *g_mesh_tables);
    g_mesh_tables.reset();
    g_set_mesh_shown = nullptr;
    g_bare_parts = 0;
    g_local.store({});
    g_carrier.store({});
    g_eyes.store({});
    g_palms.store({});
    g_over_shoulder = false;
    g_folded_until = 0;
    StopWornRow();
    g_mesh_hook = false;
    g_in_sight = false;
    g_outside = false;
    g_own_body = nullptr;
    g_watched_until = 0;
}

bool NearPeopleCommand(std::string_view request, char* answer, std::size_t size) {
    if (request == "people cabin") {
        std::snprintf(answer, size, "%s", DescribeTruck().c_str());
        return true;
    }
    if (constexpr std::string_view bars = "people bars "; request.starts_with(bars)) {
        std::uint64_t after = 0;
        const auto number = request.substr(bars.size());
        if (std::from_chars(number.data(), number.data() + number.size(), after).ec != std::errc{}) return false;
        std::snprintf(answer, size, "%s", BarFrames(after).c_str());
        return true;
    }
    if (request != "people") return false;
    const auto now = GetTickCount64();
    g_watched_until = now + kWatchMs;
    const auto body = PlayerBody();
    double nearest = INFINITY, left = 0, ride = INFINITY;
    std::string motorcycle = "null";
    if (body) {
        const std::lock_guard lock(g_lock);
        for (const auto& seen : g_parked) {
            if (!seen.entity || now - seen.at > kFreshMs) continue;
            const double metres = core::Length(body->Point(seen.place));
            if (metres >= ride) continue;
            ride = metres;
            motorcycle = core::Json().Add("m", metres).Raw("place", views::Numbers(seen.place))
                             .Raw("right", views::Numbers(std::array{seen.right.x, seen.right.y, seen.right.z})).Text();
        }
        for (const auto& seen : g_seen) {
            if (!seen.entity || now - seen.at > kFreshMs) continue;
            const auto at = body->Point(seen.place);
            if (const double metres = std::hypot(at.x, at.y); metres < nearest) {
                nearest = metres;
                left = std::atan2(-at.x, at.y) * 180 / std::numbers::pi;
            }
        }
    }
    char place[64] = "null";
    if (std::isfinite(nearest)) std::snprintf(place, sizeof place, R"({"m": %.2f, "left": %.1f})", nearest, left);
    std::snprintf(answer, size, R"({"ok": true, "in_sight": %s, "kept": %llu, "vehicles": %llu, "body_kept": %llu, "outside_others": %llu, "nearest": %s, "motorcycle": %s})",
                  g_in_sight ? "true" : "false", static_cast<unsigned long long>(g_kept.load()),
                  static_cast<unsigned long long>(g_vehicles.load()), static_cast<unsigned long long>(g_outside_kept.load()),
                  static_cast<unsigned long long>(g_outside_others.load()), place, motorcycle.c_str());
    return true;
}

}  // namespace ds2
