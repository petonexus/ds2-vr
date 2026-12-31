#include "ds2/arm_probe.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>

#include "core/body_request.h"
#include "core/grenade_state.h"
#include "core/json.h"
#include "core/lean_pull.h"
#include "decima/arm_pose.h"
#include "decima/balance.h"
#include "decima/clung.h"
#include "decima/camera_look.h"
#include "decima/grenade_spawn.h"
#include "decima/gun_aim.h"
#include "decima/gun_ammo.h"
#include "decima/gun_holds.h"
#include "decima/gun_sights.h"
#include "decima/gun_select.h"
#include "decima/hand_state.h"
#include "decima/menu.h"
#include "decima/near_camera.h"
#include "decima/placement.h"
#include "decima/reload_gate.h"
#include "decima/ride_offer.h"
#include "decima/zipline.h"
#include "ds2/arm_report.h"
#include "ds2/arm_sample_trial.h"
#include "ds2/balance_probe.h"
#include "ds2/blow_gate.h"
#include "ds2/board_return.h"
#include "ds2/boomerang.h"
#include "ds2/care_hands.h"
#include "ds2/cargo_hold.h"
#include "ds2/cargo_label.h"
#include "ds2/drawn_body.h"
#include "ds2/drink_action.h"
#include "ds2/equipment_probe.h"
#include "ds2/find.h"
#include "ds2/fist_contact.h"
#include "ds2/guard_probe.h"
#include "ds2/hand_magazine.h"
#include "ds2/jump.h"
#include "ds2/grenade_probe.h"
#include "ds2/gun_aim.h"
#include "ds2/placement_aim.h"
#include "ds2/hand_cargo.h"
#include "ds2/ladder_hands.h"
#include "ds2/ledge_hands.h"
#include "ds2/load_settle.h"
#include "ds2/near_people.h"
#include "ds2/one_eye.h"
#include "ds2/ride_pickup.h"
#include "ds2/room_view.h"
#include "ds2/rope_report.h"
#include "ds2/round_count.h"
#include "ds2/shoulder_sensor.h"
#include "ds2/steering.h"
#include "ds2/trigger_pair.h"
#include "ds2/view_probe.h"
#include "ds2/vital_watch.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kObserveMs = 5000, kCadenceMs = 100;
struct Report {
    unsigned sampled = 0, invalid = 0, unmapped = 0, posed = 0;
    bool context_lost = false;
    std::optional<Observation> first, last;
    std::optional<Observation> written, shown;  // read again after the tracked hands moved it, and what the game had there
    bool readback_current = false;  // this exact evaluation, even when adjacent ticks round to the same millisecond
    std::optional<decima::HandState> held;
    std::optional<NativeSupportHand> support_hand;
    bool board = false, wheeled = false;
    unsigned ride_camera = 0;
    std::uint64_t held_at = 0, effort_at = 0;
    std::uintptr_t held_player = 0;
    std::optional<std::size_t> correction;
    std::optional<float> lean;  // the balance while something pulls him over, positive to the right
    core::WaterLevels water;
    unsigned paused = 0;
    std::optional<decima::Gun> firearm, grenade, builder;
    std::optional<std::uint16_t> known_firearm;
    bool reloading = false, long_gun = false, upright_handle = false, heavy_gun = false, cord = false, grenades_spent = false; std::optional<bool> spray;
    std::uintptr_t last_reported_gun = 0, last_reported_grenade = 0, last_reported_builder = 0;
    std::optional<core::Vec3> lever;  // the cap of the truck's lever in this evaluation, as the session says a grip
};

bool g_hooked = false;  // commands and mod stop are serialized by the host
std::atomic<std::uint64_t> g_generation = 0;  // odd while the observation is armed
std::atomic<std::uint64_t> g_next = 0;
std::atomic<bool> g_driving = false;  // tracked hands move the model on every update
std::mutex g_lock;
std::uint64_t g_until = 0;
const void *g_menu_ui = nullptr, *g_menu_update = nullptr;
decima::ArmPoseTables g_tables{};
std::optional<decima::HandTables> g_hand_tables;
std::optional<decima::GunTables> g_gun_tables;
std::optional<decima::ArmJointMap> g_map;
decima::ArmPoses g_poses;  // the scratch space of Observe, protected by g_lock
std::optional<decima::BodyFrame> g_last_body;  // where the body was when the game made its latest camera
CabLever g_lever;
BarHands g_bars;
LadderHands g_ladder;
LedgeHands g_ledge;
CareHands g_care;
std::atomic<bool> g_pod_left = false;  // for the next evaluation of the player's model, which gives the pod back
Report g_report;
ArmSampleTrial g_trial;
core::LastGrenade g_last_grenade;
std::optional<TriggerPair> g_trigger;  // only from a readback of the very same posed skeleton

struct RecentPose { const void* player = nullptr; std::uint64_t tick = 0; };
std::atomic<RecentPose> g_posed{};

// The player's own camera must identify the same owner both when the pose is
// written and when another model arrives. A model switch still gets checked.
const void* PosedPlayer(std::uint64_t now) {
    const auto posed = g_posed.load();
    if (!posed.player || now < posed.tick || now - posed.tick > 50 || AnotherCamera()) return nullptr;
    return PlayerEntity() == posed.player ? posed.player : nullptr;
}

void DisarmLocked() {
    if (g_driving) LoseCargoHands();
    ForgetMagazineMount();
    g_care.Drop();
    g_pod_left = g_care.left();
    g_trigger.reset();
    g_driving = false;
    if (g_generation & 1U) ++g_generation;
    g_map.reset();
    g_last_body.reset();
    g_posed.store({});
    g_trial.Cancel();
    ClearPlacementAim();
    ClearGrenadeInput();
}

void CheckTrialContextLocked(std::uint64_t now) {
    if (g_trial.Refresh(now) && decima::ExplorationMenuClear(g_menu_ui, g_menu_update) != true) {
        g_report.context_lost = true;
        DisarmLocked();
    }
}

std::optional<ArmAnchor> EyeAnchor(std::uint64_t now) {
    const auto camera = NeutralCamera(now);
    if (!camera || !g_last_body) return {};
    const auto axis = [&](const std::array<float, 3>& a) { return g_last_body->Direction({a[0], a[1], a[2]}); };
    return ArmAnchor{g_last_body->Point(camera->position), axis(camera->axis_right), axis(camera->axis_up),
                     axis(camera->axis_forward) * -1.0f};
}

// A gun with a scope and nothing to fire: its magazine is out, or empty. Not in the frames of a shot.
bool EmptyScope(const decima::Gun& gun) {
    if (!decima::HasScope(gun.id) || (gun.state != 2 && gun.state != 4)) return false;
    if (MagazineAway()) return true;
    static const auto types = decima::ResolveGunAmmoTables();
    const auto ammo = types ? decima::ReadGunAmmo(g_report.held_player, *g_gun_tables, *types) : std::nullopt;
    static RoundsLeft left;  // under g_lock, as all of the reply
    const bool known = ammo && ammo->entity == gun.weapon;
    return left.Empty(gun.weapon, known ? std::optional(ammo->consumes_rounds ? ammo->loaded : UINT32_MAX) : std::nullopt, PlayersShots());
}

Equipment HeldEquipment(std::uintptr_t player) {
    constexpr std::int32_t kOnFoot = 1;
    if (!g_report.held || !decima::WeaponOut(*g_report.held) || g_report.held->action != kOnFoot || !g_gun_tables) return {};
    const auto gun = decima::PlayersGun(player, *g_gun_tables);
    if (!gun) return {};
    const auto grip = decima::GripOf(*gun);
    if (grip == decima::WeaponGrip::Pistol || grip == decima::WeaponGrip::LongGun) {
        constexpr std::uint8_t kDrawing = 1, kReloading = 8;
        const bool ready = core::GunHeld(gun->state);
        if (gun->id && (ready || gun->state == kDrawing || gun->state == kReloading)) g_report.known_firearm = gun->id;
        g_report.reloading = gun->state == kReloading && gun->weapon == g_report.last_reported_gun;
        if (ready) {
            g_report.firearm = gun;
            g_report.long_gun = grip == decima::WeaponGrip::LongGun;
        }
    }
    if ((grip == decima::WeaponGrip::Grenade && gun->id && core::GrenadeInHand(gun->state)) || BoomerangByHand(*gun, grip, GetTickCount64())) {
        g_report.grenade = gun;
        const auto stock = decima::ReadGrenadeStock(*gun);
        g_report.grenades_spent = stock && g_last_grenade.Spent(GetTickCount64(), gun->weapon, gun->state, stock->loaded, stock->reserve,
                                                                !decima::GrenadesGone(*gun));
    } else if (grip == decima::WeaponGrip::Other && decima::PlacementTool(*gun)) g_report.builder = gun;
    const auto detail = decima::ReadFirearmDetail(*gun);
    const bool long_gun = grip == decima::WeaponGrip::LongGun, launcher = detail == decima::FirearmDetail::GrenadeLauncher;
    const bool heavy = BarrelAlongThumb(gun->id).value_or(detail == decima::FirearmDetail::HeavyMachineGun);
    g_report.cord = grip == decima::WeaponGrip::Cord, g_report.spray = grip == decima::WeaponGrip::Other ? decima::SprayOnSelf(*gun) : std::nullopt;
    g_report.upright_handle = long_gun && launcher;
    g_report.heavy_gun = long_gun && heavy;
    return {gun->weapon, grip, long_gun && launcher, gun->id, gun->state == 4 || core::GrenadeThrowing(gun->state), heavy,
            long_gun ? BarrelInHand(gun->id) : std::nullopt, long_gun ? ModelHold(gun->id) : std::nullopt};
}

std::array<bool, 2> HandsForPose(Equipment weapon, std::uint64_t now) {
    if (!g_report.held || RoomActing()) return RoomHands({});
    if (g_care.holds()) return {true, true};  // the game's fingers lie around the pod
    const auto& hands = *g_report.held;
    const auto occupied = RoomHands(decima::OnLadder(hands) ? hands.cargo : decima::HoldingHands(hands, g_report.board && !g_report.wheeled));
    const bool supporting = g_report.firearm && g_trial.Supports(weapon);
    const auto resolved = supporting ? decima::FirearmSupportHands(hands) : occupied;
    if (occupied[0] && weapon.entity) {
        g_report.support_hand = NativeSupportHand{now, hands, !resolved[0], g_report.firearm ? g_report.firearm->state : 0u};
    }
    return {resolved[0] || CanteenInHand(now), resolved[1]};
}

void Observe(std::uint64_t generation, const void* model) {
    const auto now = GetTickCount64();
    const bool driving = g_driving.load(std::memory_order_relaxed);
    if (!driving && now < g_next.load(std::memory_order_relaxed)) return;
    const auto* recent = driving ? PosedPlayer(now) : nullptr;
    if (!decima::IsPrimaryArmModel(model, g_tables, recent)) return;
    // The evaluation that just ran put the animation back. Whatever happens below, the camera goes by what this one leaves.
    struct Lift {
        float metres = 0;
        ~Lift() { NoteCameraLift(metres); }
    } camera_lift;
    // A missed frame would show the animation between two tracked poses, so a driven arm waits for the short lock.
    std::unique_lock lock(g_lock, std::defer_lock);
    if (driving) lock.lock();
    else if (!lock.try_lock()) return;
    if (g_generation != generation || (!driving && now < g_next.load(std::memory_order_relaxed))) return;
    if (now >= g_until) {
        DisarmLocked();
        return;
    }
    const bool due = now >= g_next.load(std::memory_order_relaxed);
    if (due) g_trigger.reset();
    if (due) g_next.store(now + kCadenceMs, std::memory_order_relaxed);
    if (decima::ExplorationMenuClear(g_menu_ui, g_menu_update) != true) {
        g_report.context_lost = true;
        DisarmLocked();
        return;
    }

    const auto player = decima::PlayerOf(model, g_tables);
    g_report.readback_current = false;
    g_report.firearm.reset();
    g_report.grenade.reset(), g_report.grenades_spent = false;
    g_report.builder.reset(), g_report.cord = false, g_report.spray.reset();
    g_report.known_firearm.reset();
    g_report.reloading = false, g_report.lever.reset();
    if (g_hand_tables) {
        g_report.held = decima::ReadHandState(player, *g_hand_tables);
        g_report.board = g_report.held && g_report.held->action == 14 && RidingBoard(player);
        g_report.wheeled = g_report.held && g_report.held->action == 14 && RidingWheeledVehicle(player);
        g_report.ride_camera = g_report.wheeled ? RideCamera() : 0;
        if (due || g_report.held_player != player) {
            g_report.effort_at = now;
            g_report.correction.reset(), g_report.lean.reset();
            g_report.water = {};
            if (driving && g_report.held && g_report.held->action == 1) {
                const auto balance = decima::ReadBalance(reinterpret_cast<const void*>(player));
                if (balance && balance->active && balance->first_person && !balance->load_skips && !balance->locked) {
                    const float lean = TrialLean().value_or(balance->lean);
                    if (std::abs(lean) >= core::LeanPull::kUntil) g_report.lean = std::clamp(lean, -1.f, 1.f);
                    if (balance->unstable && std::abs(balance->lean) > .75f && !decima::WeaponOut(*g_report.held))
                        g_report.correction = balance->lean > 0 ? 0 : 1;  // the native strap branch selects this trigger
                }
            }
            if (driving && g_report.held && g_report.held->action == 1 && !decima::WeaponOut(*g_report.held)) {
                const auto* actor = reinterpret_cast<const void*>(player);
                if (const auto life = PlayerVitals(actor); life && life->condition == core::StaminaState::Water) {
                    const auto levels = life->Levels();
                    if (levels.stamina <= 100) g_report.water.stamina = levels.stamina;
                    if (levels.breath <= 100) g_report.water.breath = levels.breath;
                }
            }
        }
        g_report.held_player = player;
        g_report.held_at = now;
        g_trial.Climb(RopeWall(player, g_report.held, now));
    }
    std::optional<decima::ArmPoseSample> pose;
    std::optional<HandsNow> hands;
    std::optional<decima::BodyFrame> placement_hand;
    std::uint64_t placement_tick = 0;
    GunGrip grip;
    const auto read = g_poses.ReadPlayerArms(model, g_tables, g_map, pose);
    if (read == decima::ArmRead::NoArmChain) {
        g_trial.ModelUnavailable();
        ++g_report.unmapped;
        g_next.store(now + 1000, std::memory_order_relaxed);
    } else if (read != decima::ArmRead::Sampled) {
        g_trial.ModelUnavailable();
        ++g_report.invalid;
    } else if (const auto finished = GetTickCount64(); finished < g_until) {
        const Observation sample{now, *pose}; ++g_report.sampled;
        if (RoomShown()) NoteRoomShoulders((pose->joints[0].model.z + pose->joints[3].model.z) * .5f);
        if (!g_report.first) g_report.first = sample;
        g_report.last = sample;
        const auto anchor = driving ? EyeAnchor(finished) : std::nullopt;
        const bool riding = (g_report.held && g_report.held->action == 14) || RidingWheeledVehicle(player);
        const auto arm_view = g_report.board ? ArmView::Board : riding && g_report.ride_camera ? ArmView::Cab : riding || RoomShown() ? ArmView::Vehicle : ArmView::OnFoot;
        const auto weapon = anchor ? HeldEquipment(player) : Equipment{};
        if (anchor && g_trial.LeavesMagazineGun(weapon)) ForgetMagazineMount();
        const auto ladder = anchor ? PlayersLadder(player, g_report.held) : std::nullopt;
        // The truck and its driver are read here together. On another thread the body can already be a frame ahead of the eyes.
        const auto seat = anchor && (g_report.ride_camera || ladder) ? decima::ReadBodyFrame(model, g_tables) : std::nullopt;
        const auto lever = seat ? g_lever.Follow(LocalTruckCab(now), *seat, now) : std::nullopt;
        if (lever) g_report.lever = anchor->FromEyes(lever->cap);
        if (anchor) g_bars.Follow(*pose, *anchor, g_report.held, g_report.ride_camera, now);
        if (anchor) g_ladder.Follow(ladder, *anchor, seat, g_trial, now);
        g_trial.ClimbLadder(ladder && seat ? RungsBefore(*ladder, *seat) : std::nullopt);
        if (anchor && g_last_body) g_ledge.Follow(StepUpBefore(player), g_report.held, *g_last_body, *anchor, g_trial.grips(), g_trial.bars(), now);
        g_trial.HoldCargo(CargoCurls());
        if (anchor && g_last_body) g_care.Follow(player, reinterpret_cast<std::uintptr_t>(model), g_report.held, *pose, *anchor, *g_last_body, g_trial.grips(), g_trial.grip_input(), now);
        g_trial.HoldPod(g_care.holds());
        const auto& handles = g_care.holds() ? g_care.handles() : ladder ? g_ladder.handles() : riding ? g_bars.handles() : g_ledge.handles();
        const auto magazine = g_last_body && weapon.CanFitMagazine() && g_trial.carrying_magazine()
            ? MagazineInBody(weapon.entity, *g_last_body) : std::nullopt;
        if (!anchor) g_trial.ModelUnavailable();
        else if (g_trial.Observe(*pose, *anchor, HandsForPose(weapon, finished), finished, weapon, arm_view, lever, handles, magazine)) {
            const auto& current = *g_trial.report().current;
            if (seat && g_report.ride_camera == 181) NoteBars(now, *seat, *pose, *anchor, g_bars.handles(), g_trial);
            if (g_trial.on_lever()) NoteLever(lever && current.arms[1] ? std::optional(current.arms[1]->missed) : std::nullopt, g_lever.apart());
            const auto moves = MovesOf(current, g_report.board, g_report.firearm.has_value());
            if (g_poses.PosePlayerBody(model, g_tables, pose->map, moves)) {
                ++g_report.posed;
                g_care.Place(reinterpret_cast<std::uintptr_t>(model));
                camera_lift.metres = current.lift ? current.lift->chest().z : 0;
                hands = HandsNow{player, {}, {}, current.curls, g_report.held};
                hands->grip_input = g_trial.grip_input(); hands->wrist_joints = {pose->map.indices[2], pose->map.indices[5]};
                hands->paused = g_report.paused;
                hands->elsewhere = g_trial.bars() | g_trial.straps(); hands->supporting = g_trial.Supporting();
                if (g_report.firearm && current.arms[1] && current.grips[1] && g_trial.right_input() && !(g_report.paused & 2) &&
                    (core::GunAimed(g_report.firearm->state) || TracedShots().Active(now))) {
                    const auto axes = core::FromAxes(anchor->right, anchor->up, anchor->back);
                    const auto orientation = core::Multiply(axes, current.gun_orientation.value_or(g_trial.right_input()->orientation));
                    const auto felt = core::Multiply(axes, g_trial.right_input()->orientation);
                    grip = {current.input_tick, *g_report.firearm, {orientation, *current.grips[1] + current.gun_aside}, g_trial.Supporting(), felt,
                            current.arms[1]->missed < .005f};
                }
                if (g_report.builder && current.grips[1] && g_trial.right_aim() && !g_report.paused) {
                    if (const auto camera = NeutralCamera(now)) {
                        const auto axis = [](const auto& a) { return core::Vec3{a[0], a[1], a[2]}; };
                        placement_hand = decima::PlacementHand({camera->position, axis(camera->axis_right),
                            axis(camera->axis_forward), axis(camera->axis_up)}, *g_trial.right_aim());
                        placement_tick = current.input_tick;
                    }
                }
                if (current.torso) {
                    hands->forward = current.torso->forward;
                    hands->up = current.torso->up;
                }
                for (std::size_t side = 0; side < moves.arms.size(); ++side) {
                    if (!current.arms[side]) continue;
                    hands->SetShoulder(side, current.arms[side]->shoulder, current.anchor.shoulders_lower);
                    if ((hands->palms[side] = current.grips[side]))
                        hands->drawn_palms[side] = DrawnPalm(*pose, *current.arms[side], side, *current.grips[side] + current.arms[side]->short_by);
                    if (const auto& glove = pose->hands[side])
                        hands->glove_knuckles[side] = core::Apply(current.arms[side]->ik.hand, glove->middle);
                    hands->swings[side] = current.swings[side];
                }
                if (const auto& head = g_trial.head()) {
                    const auto& at = head->position;
                    hands->room = core::Pose{core::FromAxes(anchor->right, anchor->up, anchor->back), anchor->eyes};
                    hands->head = core::Pose{core::Multiply(core::FromAxes(anchor->right, anchor->up, anchor->back), head->orientation),
                                             anchor->eyes + anchor->right * at.x + anchor->up * at.y + anchor->back * at.z};
                }
                hands->limbs = DrawnLimbs(current.arms, core::Cross(hands->forward, hands->up));
                std::optional<decima::ArmPoseSample> written;
                if (due && g_poses.ReadPlayerArms(model, g_tables, g_map, written) == decima::ArmRead::Sampled) {
                    g_report.written = Observation{now, *written, anchor};
                    g_report.shown = sample;
                    g_report.readback_current = hands->readback = true;
                    if (g_report.firearm && current.arms[1] && !(g_report.paused & 2)) {
                        const TriggerInput source{now, current.input_tick, player, *g_report.firearm, g_report.long_gun,
                                                  g_trial.Supporting(), hands->grip_input[1].index, current.curls[1].index,
                                                  current.own[1]};
                        g_trigger = ReadTriggerPair(source, *pose, *written);
                    }
                }
            }
        }
    }
    const auto* owner = hands ? reinterpret_cast<const void*>(hands->player) : nullptr;
    const bool matched = owner && !AnotherCamera() && PlayerEntity() == owner;
    // Reading the worn load does not need the retargeted grips or permission to grab a piece.
    if (driving && g_hand_tables && (matched || (!hands && player && !AnotherCamera() &&
        PlayerEntity() == reinterpret_cast<const void*>(player)))) {
        const auto left = g_report.spray && g_report.held ? std::optional(g_report.held->cargo[0]) : std::nullopt;
        NoteSprayLoad(now, player, *g_hand_tables, left);
    }
    if (matched && placement_hand && g_report.builder)
        FollowPlacementAim(player, *g_report.builder, placement_tick, *g_trial.right_aim(), *placement_hand);
    else ClearPlacementAim();
    if (!matched) g_report.readback_current = false;
    g_posed.store(matched ? RecentPose{owner, now} : RecentPose{});
    if (!matched) g_report.known_firearm.reset();
    if (!hands || !hands->palms[1]) g_report.firearm.reset();
    if (g_trigger && (!matched || !g_report.firearm || !g_trigger->Current(now, player, *g_report.firearm))) g_trigger.reset();
    if (driving) g_last_body = decima::ReadBodyFrame(model, g_tables), NoteLimbs(model, g_map, hands ? &*hands : nullptr, g_last_body);
    if (hands && g_last_body) {
        hands->body = *g_last_body;
        if (one_eye::Asked()) one_eye::TellArms(now, *hands);
        NoteHands(now, hands->palms); NoteArms(now, *hands); FeelHandCargo(now, *hands); FeelFists(now, *hands); FeelShoulderSensor(now, *hands); FeelCanteen(now, *hands); FeelGunAim(now, *hands, matched ? grip : GunGrip{});
    }
}

void SettlePod(std::uintptr_t player) {
    const std::lock_guard lock(g_lock);
    if (g_pod_left.exchange(false)) g_care.Settle(player);
}

void OnModelEvaluate(live::Original<decima::SkinnedModelEvaluate>& original, void* model, float seconds) {
    const auto generation = g_generation.load(std::memory_order_relaxed);
    original(model, seconds);
    if (g_pod_left.load(std::memory_order_relaxed) && decima::IsPrimaryArmModel(model, g_tables)) {
        const DWORD error = GetLastError();
        SettlePod(decima::PlayerOf(model, g_tables));
        SetLastError(error);
    }
    if (generation & 1U) {
        const DWORD error = GetLastError();
        Observe(generation, model);
        SetLastError(error);
    } else if (CameraLift() != 0 && decima::IsPrimaryArmModel(model, g_tables)) NoteCameraLift(0);
}

const char* Start(const live::Host& host, std::optional<std::uint64_t> retarget_ms) {
    const bool retarget = retarget_ms.has_value();
    {
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        if (now < g_until && (g_generation & 1U)) {
            return retarget || g_trial.Refresh(now) ? "an arm observation is already active" : nullptr;
        }
        DisarmLocked();
    }
    auto* target = Find(host, decima::kSkinnedModelEvaluate);
    const auto tables = decima::ResolveArmPoseTables(target);
    if (!tables) return "the native arm observation site or its type records are unavailable";
    const auto* menu_ui = host.place("DSUISplashScreenMenuFunction title UI load");
    const auto* menu_update = host.place("DSUIRootMenuController update");
    if (decima::ExplorationMenuClear(menu_ui, menu_update) != true) return "enter exploration before sampling arms";
    if (!g_hooked && !live::Hook<OnModelEvaluate>::Set(host, target)) return "the arm observation hook was refused";
    g_hooked = true;
    if (retarget) {
        StartHandCargo(host);
        StartGunAim(host);
        StartGrenadeProbe(host);
        StartGuardProbe(host);
    }
    {
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        LARGE_INTEGER counter{};
        if (retarget && (!QueryPerformanceCounter(&counter) || counter.QuadPart <= 0 ||
                         !g_trial.Begin(now, static_cast<std::uint64_t>(counter.QuadPart), *retarget_ms))) {
            return "the arm trial clock is unavailable";
        }
        g_tables = *tables;
        g_hand_tables = decima::ResolveHandTables();
        g_gun_tables = decima::ResolveGunTables();
        g_menu_ui = menu_ui;
        g_menu_update = menu_update;
        g_report = {};
        g_next = 0;
        g_until = now + retarget_ms.value_or(kObserveMs);
        g_driving = retarget;
        ++g_generation;
    }
    return nullptr;
}

std::string Status() {
    Report report;
    ArmTrialReport trial;
    std::uint64_t id;
    unsigned empty_looks;
    bool active, armed, supporting;
    float left_pressure;
    {
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        if (now >= g_until) DisarmLocked();
        CheckTrialContextLocked(now);
        armed = (g_generation & 1U) != 0;
        report = g_report;
        empty_looks = g_last_grenade.empty_looks();
        active = g_trial.Refresh(now);
        supporting = active && g_trial.report().current && g_trial.Supporting();
        left_pressure = active ? g_trial.grip_input()[0].grip : 0.f;
        id = g_trial.id();
        trial = g_trial.report();
    }
    const auto retarget = core::Json().Add("id", id).Add("active", active).Add("packets", trial.packets)
        .Add("supporting", supporting).Add("paused", active ? report.paused : 0).Add("left_pressure", left_pressure)
        .Add("solved_left", trial.solved[0]).Add("solved_right", trial.solved[1])
        .Raw("support_open", Describe(trial.support_open)).Raw("support_close", Describe(trial.support_close))
        .Raw("support_block", Describe(trial.support_block)).Raw("support_confirm", Describe(trial.support_confirm))
        .Raw("support_native_edge", Describe(report.support_hand)).Raw("support_hold", HoldText(trial.hold))
        .Raw("barrel_hold", HoldText(trial.barrel))
        .Raw("first", DescribeTrialFrame(trial.first)).Raw("last", DescribeTrialFrame(trial.last))
        .Raw("current", DescribeTrialFrame(trial.current)).Text();
    const auto melee = FightingRequests();
    const auto now = GetTickCount64();
    const auto* player = PlayerEntity();
    core::Json status;
    if (player && !AnotherCamera() && report.held && report.held_player == reinterpret_cast<std::uintptr_t>(player) &&
        report.held_at <= now && now - report.held_at <= 2 * kCadenceMs)
        status.Add("clung", decima::Clung(player)).Add("held_at", report.held_at);
    return status.Add("ok", true).Add("armed", armed).Add("empty_grenade_looks", empty_looks).Add("sampled", report.sampled).Raw("melee", melee ? DescribeMelee(*melee, ReadEscapeChoices()) : "null")
        .Add("invalid", report.invalid).Add("unmapped", report.unmapped).Add("posed", report.posed).Add("context_lost", report.context_lost)
        .Raw("first", Describe(report.first)).Raw("last", Describe(report.last)).Raw("written", Describe(report.written))
        .Raw("before", Describe(report.shown))
        .Add("readback_current", report.readback_current && active && trial.current.has_value())
        .Raw("held", Describe(report.held, report.board))
        .Raw("cargo", HandCargoReport()).Raw("retarget", retarget).Text();
}

std::string Refuse(const char* why) { return core::Json().Add("ok", false).Add("why", why).Text(); }

std::string NativeOnFoot(const live::Host& host, bool stance) {
    const auto* menu_ui = host.place("DSUISplashScreenMenuFunction title UI load");
    const auto* menu_update = host.place("DSUIRootMenuController update");
    const auto* player = PlayerEntity();
    struct Context {
        decima::HandTables tables;
        std::uint64_t tick;
    };
    const auto current = [&]() -> std::optional<Context> {
        if (!player || AnotherCamera() || decima::ExplorationMenuClear(menu_ui, menu_update) != true) return {};
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        if (player != PlayerEntity() || AnotherCamera() || !g_hand_tables ||
            g_report.held_player != reinterpret_cast<std::uintptr_t>(player) || !g_report.held ||
            g_report.held->action != 1 || now < g_report.held_at || now - g_report.held_at > 2 * kCadenceMs) return {};
        return Context{*g_hand_tables, g_report.held_at};
    };
    const auto observed = current();
    if (!observed) return Refuse("no fresh local on-foot arm observation");
    if (stance) {
        const auto state = decima::ReadStance(reinterpret_cast<std::uintptr_t>(player), observed->tables);
        if (!state || !current()) return Refuse("no confirmed native on-foot stance");
        return core::Json().Add("ok", true).Add("tick", observed->tick)
            .Add("stance", static_cast<unsigned>(state->current))
            .Add("requested", static_cast<unsigned>(state->requested)).Text();
    }
    const auto gauges = PlayerVitals(player);
    if (!current()) return Refuse("the native on-foot vitals context changed");
    return VitalsJson(gauges);
}

std::string InputOffers(const live::Host& host) {
    const auto* menu_ui = host.place("DSUISplashScreenMenuFunction title UI load");
    const auto* menu_update = host.place("DSUIRootMenuController update");
    if (decima::ExplorationMenuClear(menu_ui, menu_update) != true) return Refuse("enter exploration before sampling inputs");
    const auto* player = PlayerEntity();
    const auto tables = decima::ResolveRideTables();
    if (!player || AnotherCamera() || !tables) return Refuse("no local pad with the supported types");
    const auto state = decima::ReadMechanicsOffers(reinterpret_cast<std::uintptr_t>(player), *tables);
    if (!state || player != PlayerEntity() || AnotherCamera() || decima::ExplorationMenuClear(menu_ui, menu_update) != true)
        return Refuse("no stable local pad selection");
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return DescribeOffers(*state, base, RidePickupReport());
}

std::string Run(const live::Host& host, std::string_view request) {
    if (request == "arms") return Status();
    if (request == "arms inputs") return InputOffers(host);
    if (request == "arms vitals") return NativeOnFoot(host, false);
    if (request == "arms stance") return NativeOnFoot(host, true);
    if (request == "arms jump") return JumpObservation();
    if (request == "arms guard") return GuardImpactReport();
    if (request == "arms equipment") return EquipmentCatalogJson();
    if (request == "arms ledge") { const std::lock_guard lock(g_lock); return g_ledge.Report(); }
    if (request == "arms ladder") { const std::lock_guard lock(g_lock); return g_ladder.Report(g_trial, GetTickCount64()); }
    if (request == "arms grenade") return GrenadeReport();
    if (request == "arms cargo") return HandCargoInventory();
    constexpr std::string_view track = "arms cargo track ", trace = "arms cargo trace ";
    if (request.starts_with(track)) return HandCargoTrace(request.substr(track.size()), true);
    if (request.starts_with(trace)) return HandCargoTrace(request.substr(trace.size()), false);
    if (request == "arms index") {
        std::optional<TriggerPair> sample;
        {
            const std::lock_guard lock(g_lock);
            const auto now = GetTickCount64();
            if (g_trigger && g_report.firearm && g_trial.right_input() && g_trial.report().current &&
                g_trigger->Current(now, reinterpret_cast<std::uintptr_t>(PosedPlayer(now)), *g_report.firearm)) sample = g_trigger;
        }
        return sample ? sample->Json() : core::Json().Add("ok", true).Add("available", false).Text();
    }
    if (request == "arms zipline") {
        const auto tables = decima::ResolveZiplineTables();
        const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
        const auto line = tables && player && !AnotherCamera() ? decima::ReadZipline(player, *tables) : std::nullopt;
        if (!line) return Refuse("no stable player and zipline observation");
        if (!line->active) return core::Json().Add("ok", true).Add("active", false).Text();
        return core::Json().Add("ok", true).Add("active", true).Add("state", line->state).Add("candidates", line->count)
            .Add("source", line->source).Add("target", line->target).Add("listed", line->listed).Add("gate", line->gate).Text();
    }
    if (request == "arms start") {
        const auto* why = Start(host, {});
        return why ? Refuse(why) : Status();
    }
    if (request.starts_with("arms begin")) {
        const auto duration = ParseArmDuration(request.substr(10));
        if (!duration) return Refuse("arms begin takes 1 to 120000 milliseconds");
        if (const auto* why = Start(host, duration)) return Refuse(why);
        const std::lock_guard lock(g_lock);
        return core::Json().Add("ok", true).Add("id", g_trial.id()).Text();
    }
    if (request == "arms drop") return DropFromBack() ? core::Json().Add("ok", true).Text() : Refuse("the tracked hands take no cargo now");
    if (request == "arms settle") return SettleLoadForTrial() ? core::Json().Add("ok", true).Text() : Refuse("the load cannot be settled now");
    if (request == "arms stop") {
        {
            const std::lock_guard lock(g_lock);
            DisarmLocked();
        }
        return Status();
    }
    if (request.starts_with("arms sample ")) {
        const auto packet = ParseArmPacket(request.substr(12));
        if (!packet) return Refuse("invalid arm sample");
        const std::lock_guard lock(g_lock);
        const auto now = GetTickCount64();
        if (packet->id == g_trial.id()) CheckTrialContextLocked(now);
        const auto reply = g_trial.Submit(*packet, now);
        if (reply == ArmPacketReply::Expired) return core::Json().Add("ok", false).Add("expired", true).Text();
        if (reply == ArmPacketReply::Stale) return core::Json().Add("ok", false).Add("stale", true).Text();
        g_report.paused = packet->paused;
        if (!packet->aim_right || packet->paused) ClearPlacementAim();
        if (!packet->grips[1] || (packet->paused & 2)) g_trigger.reset();
        LoseCargoHands(!packet->grips[0] || (packet->paused & 1), !packet->grips[1] || (packet->paused & 2));
        g_until = g_trial.until();
        const auto cargo = UpdateCargoSample(now, packet->swings);
        const auto& close = cargo.close;
        const bool reserved = cargo.reserved[0] || cargo.reserved[1];
        // and a hand on a gun aims with its grip, on foot only: a vehicle's left trigger is its brake
        const bool out = g_report.held && decima::WeaponOut(*g_report.held) && g_report.held->action == 1;
        const bool spent = out && g_report.grenades_spent, armed = out && !spent;  // the game holds on to the last one it threw
        const bool grenade_hand = (packet->grips[1] || packet->swings[1]) && !(packet->paused & 2);
        if (!armed || !g_report.grenade || !grenade_hand) LoseGrenadeHand(now);
        core::Json controls;
        controls.Add("ok", true).Raw("near", std::string("[") + (close[0] ? "true" : "false") + ", " +
                                      (close[1] ? "true" : "false") + "]");
        if (reserved) controls.Add("cargo_pending", true);
        // A vehicle camera can outlive its driver. Use the most recent player action instead.
        if (g_report.held && g_report.held_player == reinterpret_cast<std::uintptr_t>(PlayerEntity()) &&
            now >= g_report.held_at && now - g_report.held_at <= kCadenceMs * 2) {
            constexpr std::int32_t kVehicle = 14;
            const auto busy = decima::HoldingHands(*g_report.held);
            // Missing or stale hands cannot say that the player put the weapon away.
            controls.Add("weapon", armed).Add("aim", armed && g_trial.Supporting()).Add("vehicle", g_report.held->action == kVehicle);
            if (g_report.held->action == decima::kRideFloater) controls.Add("carrier", true);
            if (spent) controls.Add("grenades_spent", true);
            if (armed && busy[0]) controls.Add("reload_blocked", true);
            if (decima::OnZipline(*g_report.held)) controls.Add("zipline", true);
            if (HitWait() && decima::Hurt(*g_report.held) && !g_report.held->cargo[0] && !g_report.held->cargo[1]) controls.Add("hurt", true);
            if (decima::OnRope(*g_report.held)) AddRope(controls, g_report.held_player, now);
            if (now - g_report.held_at <= kCadenceMs && decima::UnstableBalance(*g_report.held)) controls.Add("unstable", true);
            if (decima::Clung(reinterpret_cast<const void*>(g_report.held_player))) controls.Add("clung", true);
            if (decima::OnLadder(*g_report.held) && !decima::WeaponOut(*g_report.held) &&
                !g_report.held->cargo[0] && !g_report.held->cargo[1]) g_ladder.Say(controls, now);
            g_ledge.Say(controls);
            if (g_report.board) controls.Add("board", true);
            else if (g_report.wheeled) {
                const bool current = now - g_report.held_at <= kCadenceMs && RideCamera() == g_report.ride_camera;
                const bool right = packet->grips[1] && !(packet->paused & 2);
                SayRide(controls, current ? g_report.ride_camera : 0, right ? g_report.lever : std::nullopt, g_bars.handles());
            }
            if (armed && g_report.builder) {
                const auto& builder = *g_report.builder;
                controls.Add("builder", builder.id).Add("builder_ready", (builder.state == 2 || builder.state == 4) &&
                             packet->grips[0] && packet->grips[1] && !packet->paused && !reserved);
                const bool placed = packet->aim_right && !reserved && !packet->paused &&
                                    PlacingByHand(g_report.held_player, builder, now, *packet->aim_right);
                controls.Add("builder_hand", placed);
                if (placed && builder.id >= 107 && builder.id <= 111 && g_gun_tables) {
                    const auto read = decima::ReadPlacement(g_report.held_player, *g_gun_tables);
                    controls.Add("builder_accepts", WouldBuild(read, builder));
                    if (const auto longer = LongLadder(read, builder)) controls.Add("builder_long", *longer);
                }
                if (placed && builder.id >= 104 && builder.id <= 106 && g_gun_tables) {
                    const auto read = decima::ReadPlacement(g_report.held_player, *g_gun_tables);
                    if (read && read->tool == builder.id && read->state == 4 && read->visible && read->angle &&
                        read->preview == decima::VisiblePlacementPreview(builder, *g_gun_tables) && !read->fire_queue)
                        controls.Add("builder_angle", read->project);
                }
                if (g_report.last_reported_builder && g_report.last_reported_builder != builder.weapon)
                    controls.Add("builder_changed", true);
                g_report.last_reported_builder = builder.weapon;
            } else if (armed && g_report.grenade && grenade_hand) {
                const auto& grenade = *g_report.grenade;
                const bool changed = g_report.last_reported_grenade && g_report.last_reported_grenade != grenade.weapon;
                FollowGrenade(controls, g_report.held_player, grenade, now, packet->aim_right,
                              changed ? std::nullopt : packet->swings[1], packet->grips[1]);
                if (changed) controls.Add("grenade_changed", true);
                g_report.last_reported_grenade = grenade.weapon;
            } else if (armed && g_report.firearm && packet->grips[1]) {
                const auto& gun = *g_report.firearm;
                controls.Add("firearm", gun.id).Add("sight", core::GunAimed(gun.state)).Add("charging", core::GunCharging(gun.state))
                    .Add("long_gun", g_report.long_gun).Add("launcher", decima::HasOwnReload(gun));
                if (g_report.upright_handle) controls.Add("upright_handle", true);
                if (g_report.long_gun && decima::RearMagazine(gun.id) && !decima::HasOwnReload(gun)) controls.Add("rear_magazine", true);
                if (g_report.heavy_gun) controls.Add("heavy_gun", true);
                // EDSWeaponId identifies the model. Two copies need separate trigger and magazine gestures.
                // Compare the entities under the arms lock and send only the change to the headset.
                if (g_report.last_reported_gun && g_report.last_reported_gun != gun.weapon) controls.Add("gun_changed", true);
                g_report.last_reported_gun = gun.weapon;
                g_trial.WaitForBolt(DescribeHandMagazine(controls, gun.weapon));
                if (EmptyScope(gun)) controls.Add("scope_empty", true);
                // Aimed or only ready in the hand, never while firing or charging (3, 5 and 6). A long gun may be supported meanwhile.
                if ((gun.state == 2 || gun.state == 4) && !busy[0] && !reserved && packet->grips[0] && !packet->paused &&
                    (g_report.long_gun || !g_trial.Supporting()))
                    controls.Add("magazine", gun.id);
            } else if (armed && (g_report.cord || g_report.spray)) {
                controls.Add(g_report.cord ? "cord" : "spray_self", g_report.spray.value_or(true));
            } else if (armed && g_report.known_firearm) {
                controls.Add("firearm_unready", *g_report.known_firearm);
                if (g_report.reloading) controls.Add("reloading", true);
            }
            const bool on_foot = g_report.held->action == 1 && !armed;
            if (on_foot) SayBoomerang(controls, now, false);
            const bool pack = decima::BackpackOn(*g_report.held);
            const bool fresh = now - g_report.held_at <= kCadenceMs;
            controls.Add("backpack", pack);
            const auto straps = decima::StrapHands(*g_report.held), guard = decima::GuardHands(*g_report.held), offered = decima::CargoOffered(*g_report.held);
            const auto hand = [&](std::size_t side) -> const char* {
                if (!packet->grips[side] || (packet->paused & (1u << side)) || !fresh) return "unknown";
                if (g_report.held->cargo[side] || cargo.reserved[side] || close[side]) return "cargo";
                if (pack && straps[side]) return "strap";
                if (!on_foot || (busy[side] && !(side && spent)) || guard[side]) return "busy";
                return cargo.known[side] ? "free" : "unknown";
            };
            const std::string_view left = hand(0), right = hand(1);
            controls.Raw("hands", "[" + core::JsonText(left) + ", " + core::JsonText(right) + "]");
            // Busy with nothing but a held trigger: the game tries to guard, and has not given the strap.
            const auto tries = [&](std::size_t side) { return on_foot && guard[side] && !busy[side]; };
            if (tries(0) || tries(1)) controls.Raw("guard", std::string("[") + (tries(0) ? "true, " : "false, ") + (tries(1) ? "true]" : "false]"));
            if (offered[0] || offered[1]) controls.Raw("offered", offered[0] && offered[1] ? "[true, true]" : offered[0] ? "[true, false]" : "[false, true]");
            const auto piece = [&](std::size_t side) -> std::string {
                if (!fresh || !cargo.held[side] || !packet->grips[side] || (packet->paused & (1u << side)) ||
                    !decima::CargoStrikeReady(*g_report.held, side)) return "null";
                return core::JsonText(std::to_string(*cargo.held[side]));
            };
            if (left == "cargo" || right == "cargo") controls.Raw("held_piece", "[" + piece(0) + ", " + piece(1) + "]");
            const bool effort_fresh = now >= g_report.effort_at && now - g_report.effort_at <= kCadenceMs * 2;
            if (pack && fresh && effort_fresh && g_report.correction && decima::UnstableBalance(*g_report.held))
                controls.Add("correction", *g_report.correction ? "right" : "left");
            if (fresh && effort_fresh && g_report.lean) controls.Add("lean", *g_report.lean);
            if (on_foot && fresh && effort_fresh) {
                if (g_report.water.stamina) controls.Add("water_stamina", *g_report.water.stamina);
                if (g_report.water.breath) controls.Add("water_breath", *g_report.water.breath);
            }
            controls.Add("bare", left == "free" && right == "free");
        }
        return controls.Text();
    }
    if (request.starts_with("arms end ")) {
        const auto id = ParseArmId(request.substr(9));
        if (!id) return Refuse("arms end needs a lease id");
        const std::lock_guard lock(g_lock);
        if (g_trial.End(*id)) DisarmLocked();
        return core::Json().Add("ok", true).Text();
    }
    return Refuse("arms [start|stop|begin|sample|end|drop]");
}

}  // namespace

bool LeftHandOnGun() {
    const std::lock_guard lock(g_lock);
    return g_trial.Supporting();
}

void StopArmProbe() {
    StopHandCargo();
    StopGunAim();
    StopGrenadeProbe();
    StopGuardProbe();
    {
        const std::lock_guard lock(g_lock);
        DisarmLocked();
    }
    SettlePod(reinterpret_cast<std::uintptr_t>(PlayerEntity()));  // no evaluation reaches the mod any more
    const std::lock_guard lock(g_lock);
    NoteCameraLift(0);
    g_hooked = false;
    g_report = {};
    g_trial = {};
}

bool ArmProbeCommand(const live::Host& host, std::string_view request, char* answer, std::size_t size) {
    if (request != "arms" && !request.starts_with("arms ")) return false;
    const auto report = Run(host, request);
    std::snprintf(answer, size, "%s", report.c_str());
    return true;
}

}  // namespace ds2
