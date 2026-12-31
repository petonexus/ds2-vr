#include "ds2/hand_magazine.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <bit>
#include <cstdio>
#include <mutex>
#include <string>

#include "decima/gun_bolt.h"
#include "decima/gun_magazine.h"
#include "decima/gun_select.h"
#include "decima/gun_sights.h"
#include "decima/reload_gate.h"
#include "ds2/find.h"
#include "ds2/gun_aim.h"
#include "ds2/hidden_optics.h"
#include "ds2/player_fit.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

using core::MagazinePlace;
using core::MagazineStep;
using core::MagazineWish;

// How long without a word from the hands before nothing new begins, and how much of the game's own time before the gun is made
// whole again. A menu stops that time, so a magazine in the middle of a reload waits for the player to come back.
constexpr std::uint64_t kHereMs = 250;
constexpr float kGoneSeconds = 4;
// A gun is updated once a frame while it is out. After this long without one, something else is in the hand.
constexpr std::uint64_t kOutMs = 500;

// Where the fresh magazine lies in the closed hand, in the axes of the joint that the game hangs it from: in the palm, along the
// thumb, turned to the hand as it is to the fist at the gun. Measured in the simulator with model 158.
constexpr core::Pose kInPalm{{.9942f, -.0179f, .0001f, .1058f}, {.026f, -.0853f, -.0543f}};

constexpr std::array kPlaces{"in", "out", "out", "hand", "bolt"};
constexpr std::array kSteps{"none", "loosen", "drop", "take", "back", "seat", "click", "slide", "rack", "restore"};
struct WishName {
    std::string_view name;
    MagazineWish wish;
};
constexpr std::array kWishes{WishName{"drop", MagazineWish::Drop}, WishName{"take", MagazineWish::Take},
                             WishName{"back", MagazineWish::Back}, WishName{"seat", MagazineWish::Seat},
                             WishName{"click", MagazineWish::Click}, WishName{"pull", MagazineWish::Pull},
                             WishName{"bolt", MagazineWish::Bolt}};

const live::Host* g_host = nullptr;
std::atomic<bool> g_on = false;
std::atomic<unsigned> g_optics = 0;  // how many times a part of an optic was hidden
std::atomic<unsigned> g_optics_back = 0;  // how many guns got theirs back
decima::GunTables g_guns{};
std::optional<decima::MagazineTables> g_tables;
std::optional<decima::BoltCalls> g_bolt;  // only what is seen and heard: without it the reload still works

std::mutex g_lock;  // never held while the engine is called
core::HandMagazine g_magazine;
HiddenOptics g_hidden;
std::uint64_t g_heard = 0;
std::uintptr_t g_heard_gun = 0;
float g_silence = 0;
bool g_by_hand = false;
std::optional<decima::GunMagazine> g_seen;  // the last update of the gun in the hand
std::uint64_t g_seen_at = 0;
MagazineStep g_last = MagazineStep::None;
std::array<unsigned, kSteps.size()> g_count{};

core::Pose InFrame(const decima::BodyFrame& base, const decima::BodyFrame& part) {
    return {core::FromAxes(base.Direction(part.right), base.Direction(part.forward), base.Direction(part.up)), base.Point(part.position)};
}

// Read only on the weapon update, while the game owns the validated pair of loose entities. Only the poses cross threads.
struct MagazineMount {
    std::uintptr_t weapon = 0, behavior = 0;
    std::array<std::uintptr_t, 2> pieces{};
    std::uint64_t cycle = 0;
    core::Pose socket{};
    std::optional<decima::BodyFrame> gun, spare;

    void Observe(const decima::GunMagazine& read, MagazineStep step, bool held, std::uint64_t now) {
        if (step == MagazineStep::Drop || weapon != read.weapon || behavior != read.behavior || pieces != read.loose) *this = {};
        gun.reset();
        spare.reset();
        if (cycle && step == MagazineStep::Take) cycle = now;  // a spare put back at the hip can be taken again
        const bool drop = step == MagazineStep::Drop;
        if (!drop && (!cycle || !held || step != MagazineStep::None)) return;
        const auto id = read.loose[drop ? 0 : 1];
        if (!decima::OnMagazineJoint(read, !drop)) return;
        const auto here = decima::ReadEntityFrame(reinterpret_cast<const void*>(read.weapon));
        const auto part = decima::ReadEntityFrame(reinterpret_cast<const void*>(id));
        if (!here || !part) return;
        if (drop) {
            socket = InFrame(*here, *part);
            if (!(core::Length(socket.position) < 1.f)) return;
            weapon = read.weapon;
            behavior = read.behavior;
            pieces = read.loose;
            cycle = now;
        } else {
            gun = here;
            spare = part;
        }
    }
} g_mount;

void Do(MagazineStep step, const decima::GunMagazine& gun, std::uintptr_t player) {
    // Before the call, a few times in a reload: a game that ends here says where.
    g_host->log((std::string("hand magazine: ") + kSteps[static_cast<std::size_t>(step)] + ", " + std::to_string(gun.loaded) + " loaded").c_str());
    switch (step) {
        case MagazineStep::Loosen: decima::LoosenMagazine(gun, *g_tables); return;
        case MagazineStep::Drop: decima::DropMagazine(gun, *g_tables); return;
        case MagazineStep::Take: decima::TakeMagazine(gun, player, *g_tables); return;
        case MagazineStep::Back: decima::PutMagazineAway(gun, *g_tables); return;
        case MagazineStep::Seat:
            decima::SeatMagazine(gun, *g_tables);
            if (g_bolt) decima::ClickEmpty(gun.weapon, *g_bolt);
            return;
        case MagazineStep::Click:
            if (g_bolt) decima::ClickEmpty(gun.weapon, *g_bolt);
            return;
        case MagazineStep::Slide:
            if (g_bolt) decima::SlideBolt(gun.weapon, *g_bolt);
            return;
        case MagazineStep::Restore: decima::RestoreMagazine(gun, *g_tables); return;
        case MagazineStep::None: case MagazineStep::Rack: return;
    }
}

void Hide(const void* behaviour, const decima::Gun& gun) {
    const auto parts = decima::HideOptics(behaviour, gun, *g_tables);
    if (!parts) return;
    g_optics += static_cast<unsigned>(std::popcount(parts));
    const std::lock_guard lock(g_lock);
    g_hidden.Add(gun, parts);
}

// The thread that updates the weapon, once a frame while it is out.
void OnGunUpdate(live::Original<decima::GunUpdate>& original, void* behaviour, float seconds) {
    original(behaviour, seconds);
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    if (!g_on.load(std::memory_order_acquire) || !player) return;
    const auto gun = decima::PlayersGun(player, g_guns);
    if (gun && Steered(GetTickCount64())) Hide(behaviour, *gun);
    const auto read = gun ? decima::ReadGunMagazine(behaviour, *gun, *g_tables) : std::nullopt;
    if (!read) return;
    const auto fit = PlayerFit();
    const auto grip = decima::GripOf(*gun);
    // A revolver has no part that a hand could carry. The game's own reload shows all it has, and that one is asked for with B.
    const bool by_hand = !fit.On(core::FitKey::AutoReload) && !read->drum && !decima::HasOwnReload(*gun) &&
                         (grip == decima::WeaponGrip::LongGun || grip == decima::WeaponGrip::Pistol);
    // The bolt of a pistol or of a heavy machine gun is not where a hand looks for it, so the seat makes them ready.
    const bool bolt = grip == decima::WeaponGrip::LongGun &&
                      !BarrelAlongThumb(gun->id).value_or(decima::ReadFirearmDetail(*gun) == decima::FirearmDetail::HeavyMachineGun);
    MagazineStep step;
    bool held = false;
    {
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        const bool here = g_heard_gun == read->weapon && now - g_heard <= kHereMs;
        g_silence = here ? 0 : g_silence + (seconds > 0 ? seconds : 0);
        step = g_magazine.Step({read->weapon, gun->state, read->loaded, read->dry, read->spare, read->loose[0] != 0, read->at_gun,
                                by_hand && g_silence < kGoneSeconds, here, bolt,
                                fit.On(core::FitKey::MagazineOnB), read->drum});
        if (g_mount.cycle && now - g_seen_at > kHereMs) g_mount = {};
        g_seen = read;
        g_seen_at = now;
        g_by_hand = by_hand;
        held = g_magazine.place() == MagazinePlace::Hand;
        // Derive each socket from this gun's attached magazine. Without both joints the ordinary guide remains in charge.
        if (by_hand && here && (bolt || grip == decima::WeaponGrip::Pistol) &&
            (held || g_magazine.place() == MagazinePlace::Out) && read->loose[0] && read->loose[1])
            g_mount.Observe(*read, step, held, now);
        else if (g_mount.cycle) g_mount = {};
        if (step == MagazineStep::None && !held) return;
        if (step != MagazineStep::None) {
            g_last = step;
            ++g_count[static_cast<std::size_t>(step)];
        }
    }
    if (step != MagazineStep::None) Do(step, *read, player);
    if (held) decima::PlaceMagazine(*read, kInPalm, *g_tables);
}

// The heavy machine gun has no part in what happens above. It only loses its scope.
void OnHeavyGunUpdate(live::Original<decima::GunUpdate>& original, void* behaviour, float seconds) {
    original(behaviour, seconds);
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    if (!g_on.load(std::memory_order_acquire) || !player || !Steered(GetTickCount64())) return;
    if (const auto gun = decima::PlayersGun(player, g_guns)) Hide(behaviour, *gun);
}

// Whether the last magazine read is that of the gun in the hand, in the fire mode in use. Its other mode may have none.
bool Known() { return g_seen && g_seen->weapon == g_heard_gun && decima::InUse(*g_seen); }

// Whether the gun in the hand reloads with its own magazine. Call both with the lock held.
bool Available() {
    return g_on && g_by_hand && Known() && g_magazine.gun() == g_heard_gun && !g_magazine.failed();
}

std::string Report() {
    const std::lock_guard lock(g_lock);
    core::Json json;
    const bool out = g_seen && GetTickCount64() - g_seen_at <= kOutMs;
    json.Add("ok", true).Add("available", out && Available()).Add("checked", g_on.load()).Add("optics", g_optics.load())
        .Add("optics_back", g_optics_back.load());
    if (!out) return json.Text();
    if (g_seen->loose[0]) json.Add("mount_captured", g_mount.cycle != 0);
    if (g_mount.gun && g_mount.spare) {
        const auto held = InFrame(*g_mount.gun, *g_mount.spare);
        const auto turn = core::Multiply(core::Conjugate(g_mount.socket.orientation), held.orientation);
        const auto delta = held.position - g_mount.socket.position;  // right, forward and up in this gun's frame
        json.Add("mount_error_mm", 1000.f * core::Length(delta))
            .Add("mount_right_mm", 1000.f * delta.x).Add("mount_forward_mm", 1000.f * delta.y).Add("mount_up_mm", 1000.f * delta.z)
            .Add("mount_rotation_cos", 2.f * turn.w * turn.w - 1.f);
    }
    std::string pieces = "[";
    for (const auto entity : g_seen->loose) {
        if (pieces.size() > 1) pieces += ", ";
        const auto piece = decima::ReadLooseMagazine(entity);
        pieces += piece ? core::Json().Add("visible", piece->visible).Add("motion", piece->motion).Add("x", piece->position[0])
                              .Add("y", piece->position[1]).Add("z", piece->position[2]).Text() : "null";
    }
    core::Json steps;
    for (std::size_t i = 1; i < kSteps.size(); ++i) steps.Add(kSteps[i], g_count[i]);
    return json.Add("place", kPlaces[static_cast<std::size_t>(g_magazine.place())]).Add("failed", g_magazine.failed())
        .Add("loaded", g_seen->loaded).Add("reserve", g_seen->reserve).Add("spare", g_seen->spare).Add("drum", g_seen->drum)
        .Add("last", kSteps[static_cast<std::size_t>(g_last)]).Raw("steps", steps.Text()).Raw("pieces", pieces + "]").Text();
}

}  // namespace

void StartHandMagazine(const live::Host& host, const decima::GunTables& tables) {
    const auto find = [](void* context, const decima::Signature& signature) {
        return Find(*static_cast<const live::Host*>(context), signature);
    };
    g_host = &host;
    g_guns = tables;
    g_tables = decima::ResolveMagazineTables(find, const_cast<live::Host*>(&host));
    g_bolt = decima::ResolveBoltCalls(find, const_cast<live::Host*>(&host));
    auto* place = g_tables ? Find(host, decima::kGunUpdate) : nullptr;
    if (!place || !live::Hook<OnGunUpdate>::Set(host, place)) {
        host.log("hand magazine: the loose magazines are not as this build has them, so the game plays its own reload");
        return;
    }
    auto* heavy = Find(host, decima::kHeavyGunUpdate);
    if (!heavy || !live::Hook<OnHeavyGunUpdate>::Set(host, heavy)) host.log("hand magazine: the heavy machine gun keeps its scope");
    g_on.store(true, std::memory_order_release);
}

void ReturnOptics(std::uintptr_t player) {
    if (!g_on.load(std::memory_order_acquire) || !player || SteeredLately(GetTickCount64())) return;
    std::vector<std::pair<decima::Gun, std::uint64_t>> hidden;
    {
        const std::lock_guard lock(g_lock);
        hidden = g_hidden.Take();
    }
    for (const auto& [gun, parts] : hidden) {
        if (!decima::Carries(player, g_guns, gun)) continue;  // left somewhere: its entity may be gone
        if (decima::ShowOptics(gun, parts, *g_tables)) {
            ++g_optics_back;
            continue;
        }
        const std::lock_guard lock(g_lock);
        g_hidden.Add(gun, parts);
    }
}

void StopHandMagazine() {
    g_on = false;
    const std::lock_guard lock(g_lock);
    g_magazine = {};
    g_mount = {};
    g_hidden = {};
    g_heard = 0;
    g_heard_gun = 0;
    g_silence = 0;
    g_by_hand = false;
    g_seen.reset();
    g_seen_at = 0;
    g_last = MagazineStep::None;
    g_count = {};
}

bool DescribeHandMagazine(core::Json& reply, std::uintptr_t gun) {
    const std::lock_guard lock(g_lock);
    g_heard = GetTickCount64();
    g_heard_gun = gun;
    if (!Available()) {
        if (g_on && Known()) reply.Add(g_seen->drum ? "drum" : "own_empty", true);
        return false;
    }
    reply.Add("own_magazine", kPlaces[static_cast<std::size_t>(g_magazine.place())]).Add("spare", g_seen->spare);
    return g_magazine.place() == MagazinePlace::Bolt;
}

bool MagazineAway() {
    const std::lock_guard lock(g_lock);
    return Available() && g_magazine.place() != MagazinePlace::In;
}

void ForgetMagazineMount() {
    const std::lock_guard lock(g_lock);
    g_mount = {};
}

std::optional<core::MagazineReading> MagazineInBody(std::uintptr_t gun, const decima::BodyFrame& body) {
    const std::lock_guard lock(g_lock);
    if (gun != g_mount.weapon || !g_mount.gun || !g_mount.spare || g_magazine.place() != MagazinePlace::Hand) return {};
    return core::MagazineReading{g_mount.cycle, g_seen_at, core::Placed(InFrame(body, *g_mount.gun), g_mount.socket),
                                 InFrame(body, *g_mount.spare)};
}

bool HandMagazineCommand(std::string_view request, char* answer, std::size_t size) {
    constexpr std::string_view command = "gun magazine";
    if (!request.starts_with(command)) return false;
    request.remove_prefix(command.size());
    std::string report;
    if (request.empty()) report = Report();
    else for (const auto& [name, wish] : kWishes) {
        if (request.size() != name.size() + 1 || request[0] != ' ' || request.substr(1) != name) continue;
        const std::lock_guard lock(g_lock);
        g_magazine.Ask(wish);
        report = core::Json().Add("ok", true).Text();
    }
    if (report.empty()) report = core::Json().Add("ok", false).Add("why", "gun magazine [drop|take|back|seat|click|pull|bolt]").Text();
    std::snprintf(answer, size, "%s", report.c_str());
    return true;
}

}  // namespace ds2
