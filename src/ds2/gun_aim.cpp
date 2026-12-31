#include "ds2/gun_aim.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <utility>

#include "core/gun_hand.h"
#include "core/gun_feel.h"
#include "core/json.h"
#include "decima/gun_aim.h"
#include "decima/gun_ammo.h"
#include "decima/gun_select.h"
#include "decima/gun_sights.h"
#include "decima/muzzle.h"
#include "ds2/ammo_panel.h"
#include "ds2/barrel_lines.h"
#include "ds2/construction_witness.h"
#include "ds2/drink_action.h"
#include "ds2/find.h"
#include "ds2/gun_feel.h"
#include "ds2/gun_slap.h"
#include "ds2/hand_magazine.h"
#include "ds2/launch_preview.h"
#include "ds2/placement_aim.h"
#include "ds2/placement_probe.h"
#include "ds2/pcc_selection.h"
#include "ds2/reload_gate.h"
#include "ds2/round_count.h"
#include "ds2/scope_gate.h"
#include "ds2/sign_action.h"
#include "ds2/steering.h"
#include "ds2/view_report.h"
#include "ds2/wheel_take.h"

namespace ds2 {
namespace {

constexpr float kDegrees = 180.0f / std::numbers::pi_v<float>;

const char* Kind(const decima::Gun& gun) {
    switch (decima::GripOf(gun)) {
        case decima::WeaponGrip::Pistol: return "pistol";
        case decima::WeaponGrip::LongGun: return "long";
        case decima::WeaponGrip::Cord: return "cord";
        case decima::WeaponGrip::Grenade: return "grenade";
        case decima::WeaponGrip::MechanicalDog: return "mechanical_dog";
        case decima::WeaponGrip::Boomerang: return "boomerang";
        default: return "other";
    }
}

// A direction in degrees to the left and up, in the axes of the body.
struct Way {
    float left, up;
};

struct Shot {
    std::array<double, 3> start;
    float speed;
    Way way;
    std::optional<Way> reticle;   // where the reticle would have sent it
    std::optional<float> apart;   // the angle between the two
};

bool g_hooked = false;  // commands and mod stop are serialized by the host
std::atomic<bool> g_ready = false;
std::mutex g_lock;
std::optional<decima::GunTables> g_tables;
decima::GunSelector g_selector;
struct WristRequest {
    bool open = false;
    bool accepted = false;
    std::optional<core::GearList> rows;
    unsigned slot = 0;
    bool take = false;  // the item of that slot goes into the hand as a piece of cargo
    unsigned page = 0;
    core::GearTab tab = core::GearTab::Weapons;
    core::SignGroup group = core::SignGroup::Latest;  // of the signs
    std::uint64_t at = 0;
    std::uintptr_t project_weapon = 0;
};
WristRequest g_gear;  // under g_lock, shared with the headset
std::uintptr_t g_player = 0;
std::optional<decima::BodyFrame> g_body;
std::uint64_t g_felt_at = 0;
bool g_right = false;  // the right hand is tracked, so the gun is in it
GunGrip g_grip{};
std::atomic<bool> g_muzzle_hooked = false, g_watching_muzzle = false;
MuzzleView g_muzzle;
BarrelLines g_barrels;  // of every gun aimed so far
std::uint64_t g_muzzle_reads = 0;
std::atomic<std::uint32_t> g_barrel{0};  // twice the model of the last gun, and one more when its barrel was along the thumb
thread_local bool g_describing = false;  // exclude any nested native muzzle request made to form a projectile
std::uint64_t g_calls = 0, g_own = 0, g_launches = 0;
RoundCount g_rounds;
core::GunEvents g_shots;  // the player's gun's bullets, whatever the hands do, for the hands to feel
std::optional<Shot> g_last;
std::uintptr_t g_ammo_entity = 0;
std::uint64_t g_ammo_instance = 0, g_ammo_feed = 0;
std::uintptr_t g_ammo_mode = 0, g_ammo_parameters = 0;

core::Vec3 Unit(core::Vec3 v) {
    const auto length = core::Length(v);
    return length > 0 ? v * (1 / length) : core::Vec3{};
}

Way WayOf(core::Vec3 body) { return {std::atan2(-body.x, body.y) * kDegrees, std::asin(std::clamp(body.z, -1.0f, 1.0f)) * kDegrees}; }

void Note(const decima::BodyFrame& body, const decima::Reticle& taken, const decima::Bullet& bullet,
          std::uint64_t now, const GunGrip& grip) {
    const core::Vec3 velocity{bullet.velocity[0], bullet.velocity[1], bullet.velocity[2]};
    const auto speed = core::Length(velocity);
    if (speed <= 0) return;
    const auto shot = velocity * (1 / speed);
    Shot noted{bullet.start, speed, WayOf(body.Direction(shot)), {}, {}};
    if (taken.point) {
        const auto& at = *taken.point;
        const auto toward = Unit({static_cast<float>(at[0] - bullet.start[0]), static_cast<float>(at[1] - bullet.start[1]),
                                  static_cast<float>(at[2] - bullet.start[2])});
        noted.reticle = WayOf(body.Direction(toward));
        noted.apart = std::acos(std::clamp(core::Dot(shot, toward), -1.0f, 1.0f)) * kDegrees;
    }
    std::uint64_t number = 0;
    {
        const std::lock_guard lock(g_lock);
        number = ++g_own;
        g_last = noted;
    }
    TracedShots().Fired(now, number, grip, body, taken, bullet);
}

// Both the native aiming update and the projectile path request this transform.
// Pass through the original call and its result unchanged. Never invoke a helper ourselves.
void* Muzzle(live::Original<decima::MuzzleTransform>& original, void* behaviour, void* output) {
    auto* returned = original(behaviour, output);
    if (returned != output || g_describing || !g_watching_muzzle.load(std::memory_order_relaxed)) return returned;
    const auto now = GetTickCount64();
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    if (!player || AnotherCamera() || !Steered(now)) return returned;
    const std::unique_lock guard(g_lock, std::try_to_lock);
    if (!guard || !g_ready || !g_watching_muzzle || player != g_player || !g_right || !g_body) return returned;
    const auto source = decima::ReadMuzzle(behaviour, output, g_grip.gun);
    if (source && g_muzzle.Observe(now, player, g_grip, *g_body, *source)) {
        ++g_muzzle_reads;
        if (const auto seen = g_muzzle.Read(now, player, g_grip, g_grip.gun.id)) {
            if (!seen->supported) g_barrel = seen->id * 2u + (seen->line.forward.z < -.7f);
            g_barrels.See(*seen, g_grip);
        }
    }
    return returned;
}

void* OnMuzzle(live::Original<decima::MuzzleTransform>& original, void* behaviour, void* output) {
    return Muzzle(original, behaviour, output);
}

void* OnLauncherMuzzle(live::Original<decima::MuzzleTransform>& original, void* behaviour, void* output) {
    auto* returned = Muzzle(original, behaviour, output);
    if (returned && returned == output) NoteLauncherBarrel(behaviour, output);
    return returned;
}

struct Aim {
    std::optional<decima::BodyFrame> body;
    GunGrip grip;
    std::optional<decima::Reticle> taken;  // from the block, until the shot is formed
    bool fired = false;                    // a round of the player's own gun leaves, and nobody only asks for its line
};

// Counts a shot of the player's own gun. While its hand is tracked, takes out what would send it where the camera points.
Aim AimAlongBarrel(const void* behaviour, std::uint64_t now, decima::Projectile kind) {
    Aim aim;
    std::uintptr_t player = 0, anyone = 0;
    {
        const std::lock_guard lock(g_lock);
        ++g_calls;
        anyone = g_player;
        if (core::GunFollowsHand(now, g_felt_at, g_right)) {
            player = g_player;
            aim.body = g_body;
            aim.grip = g_grip;
        }
    }
    if (anyone && decima::PlayersBullet(behaviour, anyone, *g_tables)) {
        const auto gun = decima::PlayersGun(anyone, *g_tables);
        const std::lock_guard lock(g_lock);
        aim.fired = g_rounds.Fired(gun && decima::HasScope(gun->id), decima::LaunchDue(behaviour), now);
        if (aim.fired) {
            g_shots.Push(now, player && aim.body ? 1u : 0u);
            if (kind == decima::Projectile::Launched) ++g_launches;
        }
    }
    if (player && aim.body) aim.taken = decima::TakeReticle(behaviour, player, *g_tables, kind);
    return aim;
}

// The grenade launcher never reaches OnBullet: its own function reads the same block and forms the grenade.
std::uint64_t OnLaunch(live::Original<decima::LauncherShot>& original, void* behaviour, void* update) {
    if (!decima::LaunchDue(behaviour)) return original(behaviour, update);
    const auto aim = AimAlongBarrel(behaviour, GetTickCount64(), decima::Projectile::Launched);
    const auto answer = original(behaviour, update);
    if (aim.taken) decima::GiveBackReticle(*aim.taken);
    return answer;
}

// Nor does the bola gun, which has its own function too and knows no velocity.
std::uint64_t OnBola(live::Original<decima::LauncherShot>& original, void* behaviour, void* update) {
    if (!decima::LaunchDue(behaviour)) return original(behaviour, update);
    const auto aim = AimAlongBarrel(behaviour, GetTickCount64(), decima::Projectile::Bullet);
    const auto answer = original(behaviour, update);
    if (aim.taken) decima::GiveBackReticle(*aim.taken);
    return answer;
}

// Once for each pull of a rocket or missile launcher.
std::uint64_t OnMissile(live::Original<decima::BulletDescription>& original, void* behaviour, void* description) {
    const auto aim = AimAlongBarrel(behaviour, GetTickCount64(), decima::Projectile::Launched);
    const auto answer = original(behaviour, description);
    if (aim.taken) decima::GiveBackReticle(*aim.taken);
    return answer;
}

// On the weapon's thread, for each bullet and each question for its line. A bullet of the player's own gun, while its hand is tracked, goes along the barrel.
std::uint64_t OnBullet(live::Original<decima::BulletDescription>& original, void* behaviour, void* description) {
    const auto now = GetTickCount64();
    const auto [body, grip, taken, fired] = AimAlongBarrel(behaviour, now, decima::Projectile::Bullet);
    const auto outer = g_describing;
    g_describing = true;
    const auto answer = original(behaviour, description);
    g_describing = outer;
    if (taken) {
        decima::GiveBackReticle(*taken);
        if (const auto bullet = decima::ReadBullet(description); bullet && fired) Note(*body, *taken, *bullet, now, grip);
    }
    return answer;
}

std::string Describe(const Way& way) { return core::Json().Add("left", way.left).Add("up", way.up).Text(); }

std::string Describe(const Shot& shot) {
    core::Json json;
    json.Raw("start", core::Json().Add("x", shot.start[0]).Add("y", shot.start[1]).Add("z", shot.start[2]).Text())
        .Add("speed", shot.speed).Raw("shot", Describe(shot.way));
    if (shot.reticle) json.Raw("reticle", Describe(*shot.reticle)).Add("apart", *shot.apart);
    return json.Text();
}

// A scope can take over the ordinary walking camera while the gun stays aimed. Only for the read-only
// trial reports, accept a fresh scope and the exact same tracked weapon in the player's selected slot.
bool ScopedReading(std::uint64_t now, std::uintptr_t player, const decima::Gun& gun) {
    if (!g_scope_gate.Showing(now) || !decima::HasScope(gun.id) || !core::GunAimed(gun.state)) return false;
    const auto tracked = GunInTrackedHand(now);
    return tracked && tracked->weapon == gun.weapon && tracked->id == gun.id && tracked->state == gun.state &&
           decima::HeldEquipmentSlot(player, *g_tables, gun).has_value();
}

std::string GunSlotReport() {
    const auto unavailable = core::Json().Add("ok", true).Add("available", false).Text();
    const auto* actor = PlayerEntity();
    const auto now = GetTickCount64();
    if (!g_ready || !actor || AnotherCamera() || (!Steered(now) && !g_scope_gate.Showing(now))) return unavailable;
    const auto player = reinterpret_cast<std::uintptr_t>(actor);
    const auto gun = decima::PlayersGun(player, *g_tables);
    if (!gun || (!Steered(now) && !ScopedReading(now, player, *gun))) return unavailable;
    const auto slot = decima::OfferedGunSlot(player, *g_tables, *gun);
    if (!slot || PlayerEntity() != actor || AnotherCamera()) return unavailable;
    return core::Json().Add("ok", true).Add("available", true).Add("slot", *slot)
        .Add("model", gun->id).Add("state", gun->state).Add("kind", Kind(*gun)).Text();
}

std::string AmmoReport() {
    const auto unavailable = [](const char* reason) {
        return core::Json().Add("ok", true).Add("available", false).Add("reason", reason).Text();
    };
    const auto* actor = PlayerEntity();
    const auto now = GetTickCount64();
    if (!g_ready || !actor) return unavailable("no current player");
    if (AnotherCamera()) return unavailable("another camera is active");
    const bool scoped = !Steered(now);
    if (scoped && !g_scope_gate.Showing(now)) return unavailable("no recent steering or scope");
    static const auto types = decima::ResolveGunAmmoTables();
    if (!types) return unavailable("native ammunition layout is unavailable");

    const auto shots = PlayersShots();
    const auto player = reinterpret_cast<std::uintptr_t>(actor);
    const auto ammo = decima::ReadGunAmmo(player, *g_tables, *types);
    if (scoped && ammo && !ScopedReading(now, player, {ammo->entity, ammo->state, ammo->id}))
        return unavailable("no matching tracked gun in the scope");
    if (!ammo || PlayerEntity() != actor || AnotherCamera()) return unavailable("no stable supported firearm");

    const std::lock_guard guard(g_lock);
    if (shots != g_shots.count()) return unavailable("shot during sample");
    if (g_ammo_entity != ammo->entity) {
        g_ammo_entity = ammo->entity;
        ++g_ammo_instance;
        g_ammo_mode = 0;
    }
    if (g_ammo_mode != ammo->mode || g_ammo_parameters != ammo->parameters) {
        g_ammo_mode = ammo->mode;
        g_ammo_parameters = ammo->parameters;
        ++g_ammo_feed;
    }
    const auto part = [](const std::optional<bool>& present) {
        return present ? (*present ? "true" : "false") : "null";
    };
    const bool has_grip = g_player == player && g_grip.gun.weapon == ammo->entity && g_grip.tick &&
                          core::GunFollowsHand(now, g_felt_at, g_right);
    return core::Json().Add("ok", true).Add("available", true).Add("tick_ms", now)
        .Add("model", ammo->id).Add("instance", g_ammo_instance).Add("feed", g_ammo_feed).Add("state", ammo->state)
        .Add("loaded", ammo->loaded).Add("reserve", ammo->reserve).Add("capacity", ammo->capacity)
        .Add("consumes_rounds", ammo->consumes_rounds).Add("consumes_reserve", ammo->consumes_reserve)
        .Raw("magazine_count", ammo->magazine_count ? std::to_string(*ammo->magazine_count) : "null")
        .Raw("magazine_slots", std::string("[") + part(ammo->magazine[0]) + ", " + part(ammo->magazine[1]) + "]")
        .Raw("support", has_grip ? (g_grip.supported ? "true" : "false") : "null").Add("shots", shots)
        .Add("reload_refused", RefusedReloads()).Add("empty_clicks", EmptyClicks()).Add("magazine_ends", MagazineEnds())
        .Raw("magazine_sample", MagazineSample()).Text();
}

}  // namespace

void StartGunAim(const live::Host& host) {
    if (g_hooked) return;
    g_tables = decima::ResolveGunTables();
    auto* place = Find(host, decima::kBulletDescription);
    g_hooked = true;  // tried once for each run of the mod
    if (g_tables) {
        StartPlacementAim(host, *g_tables);
        StartConstructionWitness(host, *g_tables);
        StartPccSelection(host, *g_tables);
        StartReloadGate(host, *g_tables);
        StartHandMagazine(host, *g_tables);
    }
    if (!g_tables || !place || !live::Hook<OnBullet>::Set(host, place)) {
        host.log("gun aim: the bullet is not described as this build has it, so shots go where the camera points");
        return;
    }
    auto* launcher = Find(host, decima::kLauncherShot);
    if (!launcher || !live::Hook<OnLaunch>::Set(host, launcher)) host.log("gun aim: the grenade launcher keeps the camera's target");
    auto* missile = Find(host, decima::kMissileDescription);
    if (!missile || !live::Hook<OnMissile>::Set(host, missile)) host.log("gun aim: rockets and missiles keep the camera's target");
    auto* bola = Find(host, decima::kBolaShot);
    if (!bola || !live::Hook<OnBola>::Set(host, bola)) host.log("gun aim: the bola gun keeps the camera's target");
    auto* muzzle = Find(host, decima::kMuzzleTransform);
    g_muzzle_hooked = muzzle && live::Hook<OnMuzzle>::Set(host, muzzle);
    if (!g_muzzle_hooked) host.log("gun aim: no matching muzzle helper, retaining the grip direction cue");
    auto* tube = Find(host, decima::kLauncherMuzzle);
    if (!g_muzzle_hooked || !tube || !live::Hook<OnLauncherMuzzle>::Set(host, tube))
        host.log("gun aim: a launcher keeps the grip direction cue");
    g_ready = true;
}

void StopGunAim() {
    TracedShots().Stop();
    StopPlacementProbe();
    StopConstructionWitness();
    StopPccSelection();
    StopReloadGate();
    StopHandMagazine();
    StopPlacementAim();
    g_ready = false;
    g_watching_muzzle = g_muzzle_hooked = false;
    g_hooked = false;
    const std::lock_guard lock(g_lock);
    g_muzzle = {};
    g_muzzle_reads = 0;
    g_selector = {};
    g_gear = {};
    g_felt_at = 0;
    g_player = 0;
    g_body.reset();
    g_grip = {};
    g_right = false;
    g_calls = g_own = g_launches = 0;
    g_shots = {};
    g_last.reset();
    g_ammo_entity = 0;
}

std::optional<core::GearList> WristGear(core::GearAction action, unsigned slot, std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    // Closing the watch cancels a pending request. A choice which the game
    // has already accepted still belongs to this gesture, even on that frame.
    const bool accepted = std::exchange(g_gear.accepted, false);
    if (action == core::GearAction::Open || action == core::GearAction::Cancel) {
        g_selector.Dismiss();
        g_gear = {};
        g_gear.open = action == core::GearAction::Open && g_ready;
        if (g_gear.open) g_gear.tab = core::TabOfOpen(slot);
        g_gear.at = now;
    }
    if (!g_gear.open) {
        core::GearList result;
        result.accepted = accepted && (action == core::GearAction::Poll || action == core::GearAction::Cancel);
        return result;
    }
    const bool switch_tab = action == core::GearAction::SwitchTab;
    const bool page = action == core::GearAction::NextPage && g_gear.rows && (g_gear.rows->more || g_gear.page);
    if (g_gear.rows && g_gear.rows->tab && !g_gear.slot && (switch_tab || page)) {
        // On the model thread only, request another read-only preview. Never carry a previous confirmation across.
        g_selector.Dismiss();
        if (switch_tab) g_gear.tab = core::NextTab(g_gear.tab, g_gear.rows->has_projects), g_gear.group = g_gear.rows->next_group;
        g_gear.page = !switch_tab && g_gear.rows->more ? g_gear.page + 1 : 0;
        g_gear.rows.reset();
        g_gear.at = now;
    }
    if ((action == core::GearAction::Choose || action == core::GearAction::Take) && slot && g_gear.rows && !g_gear.slot) {
        g_gear.slot = slot;
        g_gear.take = action == core::GearAction::Take;
        g_gear.at = now;
    }
    return g_gear.slot ? std::nullopt : g_gear.rows;
}

void FeelGunAim(std::uint64_t now, const HandsNow& hands, const GunGrip& grip) {
    const std::lock_guard lock(g_lock);
    if (!g_ready || !g_tables) return;
    const bool his = hands.held && hands.palms[1] && !AnotherCamera() && reinterpret_cast<std::uintptr_t>(PlayerEntity()) == hands.player;
    const bool active = his && core::GunFollowsHand(now, g_felt_at, g_right) && Steered(now);
    const bool at_wheel = active || (his && g_right && core::WheelWaits(now, g_felt_at) && SteeredLately(now));
    const bool advance = hands.palms[0] && hands.curls[0].grip >= 0.6f;
    if (active) ObservePlacement(now, hands.player, *g_tables);
    if (g_gear.open) {
        const auto idle = [](const core::HandCurl& fingers) {
            return fingers.grip < .2f && fingers.index <= core::kWheelTriggerReleased;
        };
        if (!at_wheel || !hands.palms[0] || !idle(hands.curls[0]) || !idle(hands.curls[1])) {
            if (g_gear.slot && g_gear.take) NoteWheel("X brings nothing, for a hand was lost or closed as the wheel shut");
            g_selector.Dismiss();
            g_gear = {};
        } else if (!g_gear.rows) {
            if (g_gear.tab == core::GearTab::Projects) {
                g_gear.rows = PccProjectWheel(hands.player, g_gear.page);
                const auto current = decima::PlayersGun(hands.player, *g_tables);
                g_gear.project_weapon = current ? current->weapon : 0;
            } else if (g_gear.tab == core::GearTab::Actions) {
                // On offer whenever the items are. Nothing of the game's own wheel has a part in them.
                const bool items = g_selector.Preview(hands.player, *g_tables, &*hands.held).tab.has_value();
                g_selector.Dismiss();
                const bool signs = items && SignsOffered(*hands.held);
                g_gear.rows = items ? core::ListActions(g_gear.page, [&](core::WheelAction action) {
                    return core::OpensTab(action) ? signs : core::Works(action);
                }) : core::GearList{};
            } else if (g_gear.tab == core::GearTab::Signs) {
                g_gear.rows = SignsOffered(*hands.held) ? SignWheel(g_gear.group, g_gear.page, now) : core::GearList{};
            } else {
                g_gear.rows = g_selector.Preview(hands.player, *g_tables, &*hands.held, g_gear.page, g_gear.tab);
                g_gear.rows->has_projects = PccProjectsAvailable(hands.player);
                if (g_gear.tab == core::GearTab::Tools && g_gear.rows->tab && !g_gear.page) NoteTools(*g_gear.rows);
                if (g_gear.tab == core::GearTab::Tools && g_gear.rows->tab)
                    if (const auto canteen = CanteenForWheel(hands.player)) core::AddCanteen(*g_gear.rows, canteen->percent, canteen->empty);
                // The tool that builds shows the structure chosen in it, read only while it is held.
                for (auto& row : g_gear.rows->rows)
                    if (row.kind == core::Gear::Cqp && row.equipped && !row.project_category) row.project_category = PccActiveCategory(hands.player);
            }
        }
    }
    if (g_gear.slot) {
        if (now >= g_gear.at) {
            bool accepted = false;
            if (core::WheelGoesOn(now, g_gear.at)) {
                if (g_gear.tab == core::GearTab::Projects) {
                    const auto& rows = *g_gear.rows;
                    const auto current = decima::PlayersGun(hands.player, *g_tables);
                    for (unsigned i = 0; i < rows.count; ++i)
                        if (current && current->weapon == g_gear.project_weapon &&
                            rows.rows[i].slot == g_gear.slot && !rows.rows[i].equipped)
                            RequestPccProject(hands.player, rows.rows[i].weapon, false);
                } else if (g_gear.tab == core::GearTab::Signs) {
                    PutSign(g_gear.slot, now);
                } else if (g_gear.take) {
                    const auto packed = g_selector.TakePacked(hands.player, *g_tables, &*hands.held, g_gear.slot);
                    TakeFromWheel(now, hands.player, packed ? packed->piece : 0, packed ? packed->id : 0);
                } else {
                    accepted = g_selector.SelectOnPress(hands.player, *g_tables, &*hands.held, false, g_gear.slot);
                }
            } else if (g_gear.take) {
                NoteWheel("X brings nothing, for the game took too long");
            }
            g_selector.Dismiss();
            g_gear = {};
            g_gear.accepted = accepted;
        }
    } else if (!DrawSlappedGun(now, hands, g_selector, *g_tables, active && !g_gear.open)) {
        g_selector.SelectOnPress(hands.player, *g_tables, active ? &*hands.held : nullptr, advance);
    }
    const bool watch = g_muzzle_hooked && active && !g_gear.open && !(hands.paused & 2) && grip.tick &&
                       core::GunAimed(grip.gun.state);
    if (!watch || hands.player != g_player || grip.gun.weapon != g_grip.gun.weapon || grip.supported != g_grip.supported)
        g_muzzle = {};
    g_watching_muzzle = watch;
    g_player = hands.player;
    g_body = hands.body;
    g_grip = grip;
    g_right = hands.palms[1].has_value();
    g_felt_at = now;
}

std::optional<MuzzleReading> CurrentMuzzle(std::uint16_t model) {
    if (!model || !g_watching_muzzle.load(std::memory_order_relaxed)) return {};
    const auto now = GetTickCount64();
    if (!Steered(now) || AnotherCamera()) return {};
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    const std::unique_lock guard(g_lock, std::try_to_lock);
    if (!guard || !g_ready || !g_watching_muzzle || player != g_player || !g_right) return {};
    return g_muzzle.Read(now, player, g_grip, model);
}

std::optional<core::BarrelLine> ScopedBarrel(std::uint16_t model) {
    if (const auto seen = CurrentMuzzle(model)) return seen->line;
    const std::unique_lock guard(g_lock, std::try_to_lock);
    if (!guard || !model || !g_grip.tick || g_grip.gun.id != model || !core::GunFollowsHand(GetTickCount64(), g_felt_at, g_right)) return {};
    return g_barrels.InController(model, g_grip);
}

std::optional<bool> BarrelAlongThumb(std::uint16_t model) {
    const auto seen = g_barrel.load();
    return model && seen / 2 == model ? std::optional((seen & 1) != 0) : std::nullopt;
}

std::optional<core::BarrelLine> BarrelInHand(std::uint16_t model) {
    const std::lock_guard lock(g_lock);
    return g_barrels.Of(model);
}

std::uint64_t PlayersShots() {
    const std::lock_guard lock(g_lock);
    return g_shots.count();
}

core::GunEvents RecentShots() {
    const std::lock_guard lock(g_lock);
    return g_shots;
}

std::optional<std::uint16_t> LoadedForHaptics(std::uintptr_t weapon, bool after_shot) {
    const auto* actor = PlayerEntity();
    if (!g_ready || !actor || !weapon || !Steered(GetTickCount64()) || AnotherCamera()) return {};
    static const auto types = decima::ResolveGunAmmoTables();
    const auto player = reinterpret_cast<std::uintptr_t>(actor);
    const auto ammo = types ? decima::ReadGunAmmo(player, *g_tables, *types) : std::nullopt;
    if (!ammo || !ammo->consumes_rounds || ammo->entity != weapon || ammo->loaded > UINT16_MAX ||
        (!core::GunCanShoot(ammo->state) && !(after_shot && ammo->state == 8)) ||
        PlayerEntity() != actor || AnotherCamera()) return {};
    return static_cast<std::uint16_t>(ammo->loaded);
}

std::optional<decima::Gun> GunInTrackedHand(std::uint64_t now) {
    std::uintptr_t player = 0;
    {
        const std::lock_guard lock(g_lock);
        if (core::GunFollowsHand(now, g_felt_at, g_right) && g_body) player = g_player;
    }
    return g_ready && player ? decima::PlayersGun(player, *g_tables) : std::nullopt;
}

std::optional<core::AmmoCount> AmmoInHand(std::uint64_t now) {
    const auto* actor = PlayerEntity();
    const auto gun = GunInTrackedHand(now);
    if (!actor || !gun || !gun->state || AnotherCamera()) return {};
    static const auto types = decima::ResolveGunAmmoTables();
    // A tool that builds counts its units the same way, but it is no gun.
    const auto ammo = types && decima::ReadFirearmDetail(*gun) ? decima::ReadGunRounds(reinterpret_cast<std::uintptr_t>(actor), *g_tables, *types) : std::nullopt;
    if (!ammo || !ammo->consumes_rounds || ammo->entity != gun->weapon) return {};
    return core::AmmoCount{ammo->loaded, ammo->capacity, ammo->consumes_reserve ? std::optional(ammo->reserve) : std::nullopt};
}

std::optional<decima::Gun> PlayersGunNow() {
    std::uintptr_t player = 0;
    {
        const std::lock_guard lock(g_lock);
        player = g_player;
    }
    return g_ready && player ? decima::PlayersGun(player, *g_tables) : std::nullopt;
}

bool GunAimCommand(std::string_view request, char* answer, std::size_t size) {
    if (PccCommand(request, answer, size)) return true;
    if (ConstructionCommand(request, answer, size)) return true;
    if (PlacementCommand(request, answer, size)) return true;
    if (HandMagazineCommand(request, answer, size)) return true;
    if (request == "gun equipment pcc" || request == "gun equipment builders") {
        const auto now = GetTickCount64();
        const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
        const auto read = g_ready && player && Steered(now) && !AnotherCamera()
                        ? decima::ReadBuilderInventory(player, *g_tables) : std::nullopt;
        core::Json json;
        json.Add("ok", read.has_value());
        if (read) {
            std::string models = "[";
            const auto count = request.ends_with("pcc") ? 3u : static_cast<unsigned>(read->carried.size());
            for (unsigned i = 0; i < count; ++i) {
                if (i) models += ", ";
                core::Json model;
                model.Add("id", decima::BuilderInventory::kFirst + i).Add("carried", read->carried[i]).Add("offered", read->offered[i]);
                if (const auto& units = read->units[i])
                    model.Add("loaded_units", units->loaded).Add("reserve_units", units->reserve).Add("finite_units", units->finite);
                models += model.Text();
            }
            json.Add("selector_available", read->selector_available).Raw("models", models + ']');
        }
        std::snprintf(answer, size, "%s", json.Text().c_str());
        return true;
    }
    if (request == "gun equipment") {
        const std::lock_guard lock(g_lock);
        core::Json json;
        json.Add("ok", true).Add("open", g_gear.open).Add("pending", g_gear.slot != 0);
        const auto& rows = g_gear.rows;
        if (rows && rows->tab) {
            constexpr const char* tabs[]{"weapons", "tools", "projects", "actions", "signs"};
            static_assert(std::size(tabs) == static_cast<std::size_t>(core::GearTab::Signs) + 1);
            json.Add("tab", tabs[static_cast<unsigned>(*rows->tab)]);
            json.Add("page", rows->page).Add("more", rows->more).Add("has_projects", rows->has_projects);
            std::string models = "[", slots = "[", takes = "[", refused = "[", named = "[", nameless = "[";  // takes: X puts that one into the hand
            for (unsigned i = 0; i < rows->count; ++i) {
                if (i) {
                    models += ", ";
                    slots += ", ";
                    takes += ", ";
                    refused += ", ";
                    named += ", ";
                }
                takes += rows->rows[i].takes ? "true" : "false";
                named += rows->rows[i].text[0] ? "true" : "false";
                models += std::to_string(rows->rows[i].weapon);
                slots += std::to_string(rows->rows[i].slot);
                refused += std::to_string(static_cast<unsigned>(rows->rows[i].refusal));
            }
            for (const auto model : rows->nameless)
                if (model) nameless += (nameless.size() > 1 ? ", " : "") + std::to_string(model);
            json.Raw("nameless", nameless + ']');
            json.Raw("models", models + ']').Raw("slots", slots + ']').Raw("takes", takes + ']').Raw("named", named + ']');
            if (rows->tab == core::GearTab::Signs) json.Add("group", static_cast<unsigned>(rows->group)).Raw("refused", refused + ']');
        }
        std::snprintf(answer, size, "%s", json.Text().c_str());
        return true;
    }
    if (request == "gun ammo" || request == "gun slot") {
        const auto report = request == "gun ammo" ? AmmoReport() : GunSlotReport();
        std::snprintf(answer, size, "%s", report.c_str());
        return true;
    }
    if (request == "gun rays" || request == "gun rays start" || request == "gun rays stop") {
        auto& trace = TracedShots();
        const auto now = GetTickCount64();
        if (request.ends_with("start")) trace.Start(now);
        if (request.ends_with("stop")) trace.Stop();
        const auto report = trace.Read(now);
        std::snprintf(answer, size, "%s", report.size() < size ? report.c_str() : R"({"ok":false,"why":"short gun trace reply"})");
        return true;
    }
    if (request == "gun guard") {
        std::uintptr_t player = 0;
        {
            const std::lock_guard lock(g_lock);
            player = g_player;
        }
        const auto gun = g_ready && player ? decima::PlayersGun(player, *g_tables) : std::nullopt;
        const auto guard = gun ? decima::ReadWeaponGuard(*gun) : std::nullopt;
        core::Json json;
        json.Add("ok", guard.has_value());
        if (guard) {
            json.Add("id", gun->id).Add("kind", Kind(*gun)).Add("state", gun->state).Add("allowed", guard->allowed)
                .Add("takes_damage", guard->takes_damage).Raw("rates", views::Numbers(guard->rates));
        } else {
            json.Add("why", gun ? "the parameters of the weapon cannot be read" : "no weapon in the hands");
        }
        std::snprintf(answer, size, "%s", json.Text().c_str());
        return true;
    }
    if (request != "gun") return false;
    std::uintptr_t player = 0;
    std::uint64_t calls = 0, own = 0, launches = 0, muzzle_reads = 0;
    std::optional<Shot> last;
    {
        const std::lock_guard lock(g_lock);
        player = g_player;
        calls = g_calls;
        own = g_own;
        launches = g_launches;
        muzzle_reads = g_muzzle_reads;
        last = g_last;
    }
    const auto gun = g_ready && player ? decima::PlayersGun(player, *g_tables) : std::nullopt;
    core::Json json;
    json.Add("ok", true).Add("ready", g_ready.load()).Add("calls", calls).Add("own", own).Add("launches", launches).Add("shots", PlayersShots());
    json.Add("muzzle_hook", g_muzzle_hooked.load()).Add("muzzle_reads", muzzle_reads);
    const auto previews = BarrelPreviews();
    json.Add("barrel_previews", previews.count).Add("preview_turned", previews.turned);
    if (gun) {
        core::Json held;
        held.Add("id", gun->id).Add("state", gun->state).Add("kind", Kind(*gun));
        if (const auto slot = decima::HeldEquipmentSlot(player, *g_tables, *gun)) held.Add("slot", *slot);
        if (const auto on_self = decima::SprayOnSelf(*gun)) held.Add("spray_self", *on_self);
        json.Raw("gun", held.Text());
    } else {
        json.Raw("gun", "null");
    }
    json.Raw("last", last ? Describe(*last) : "null");
    std::snprintf(answer, size, "%s", json.Text().c_str());
    return true;
}

}  // namespace ds2
