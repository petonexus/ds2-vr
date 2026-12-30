#include "ds2/grenade_probe.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <utility>

#include "core/grenade_state.h"
#include "core/menu_switch.h"
#include "decima/grenade_spawn.h"
#include "decima/placement_aim.h"
#include "ds2/boomerang.h"
#include "ds2/find.h"
#include "ds2/gun_aim.h"
#include "ds2/launch_preview.h"
#include "ds2/player_fit.h"
#include "ds2/steering.h"
#include "ds2/view_probe.h"

namespace ds2 {
namespace {

bool g_hooked = false;
core::MenuSwitch g_pin{false};
std::atomic<bool> g_ready = false, g_throw_ready = false, g_fire_ready = false;
std::atomic<bool> g_preview_ready = false, g_limits_ready = false, g_mark_ready = false;
std::optional<decima::GunTables> g_tables;
std::mutex g_mutex;
const void* g_player = nullptr;
std::uint64_t g_calls = 0, g_created = 0, g_tick = 0, g_requests = 0, g_armed_requests = 0, g_matched_entry = 0, g_unmatched = 0;
std::optional<std::uint32_t> g_pending;
std::uint64_t g_fire_count = 0, g_fire_tick = 0;
std::uint16_t g_fire_model = 0;
std::uint64_t g_hand_velocities = 0, g_hand_places = 0, g_opened_limits = 0, g_early = 0;
std::array<double, 3> g_hand_place{};
core::AimRefusals g_refusals;
core::GrenadeTrace g_trace;
struct NativeThrow {
    const void* player;
    decima::Gun gun;
};
thread_local const NativeThrow* g_throw = nullptr;
std::optional<decima::GrenadeLaunch> g_last;
constexpr std::uint64_t kHandFreshMs = 100;
struct GrenadeInput {
    std::uintptr_t player, weapon;
    std::uint64_t sampled;
    core::Vec3 aim;
};
struct Preview {
    decima::Gun gun;
    core::Vec3 direction;
};
std::mutex g_input_mutex;
std::optional<GrenadeInput> g_input;
core::HiddenArc g_arc;
core::HandThrow g_hand_throw;
thread_local const Preview* g_preview = nullptr;

bool Immersive() { return PlayerFit().On(core::FitKey::ImmersiveGrenades); }

bool CurrentInput(std::uintptr_t player, const decima::Gun& gun, std::uint64_t now) {
    return g_input && g_input->player == player && g_input->weapon == gun.weapon &&
           now >= g_input->sampled && now - g_input->sampled <= kHandFreshMs;
}

float* OnVelocity(live::Original<decima::GrenadeVelocity>& original, void* behavior, float* output, const float* direction) {
    if (!g_preview || !decima::GrenadeOwnsBehavior(behavior, g_preview->gun))
        return original(behavior, output, direction);
    const auto v = g_preview->direction;
    alignas(16) const std::array held{v.x, v.y, v.z, 0.f};
    return original(behavior, output, held.data());
}

void OnPreview(live::Original<decima::GrenadePreview>& original, void* reticle, float seconds) {
    const auto now = GetTickCount64();
    const auto player = reinterpret_cast<std::uintptr_t>(g_preview_ready ? RestPlayer(now) : nullptr);
    std::optional<Preview> here;
    if (player) {
        const auto gun = decima::PlayersGun(player, *g_tables);
        const std::lock_guard lock(g_input_mutex);
        if (gun && decima::GrenadeOwnsPreview(reticle, *gun)) {
            const bool immersive = Immersive();
            if (g_arc.Skips(now, decima::PreviewDraws(reticle), immersive)) return;
            if (!immersive && CurrentInput(player, *gun, now)) here = Preview{*gun, g_input->aim};
        }
    }
    const LaunchPreview barrel(reticle, GunInTrackedHand(now));
    const auto* outer = std::exchange(g_preview, here ? &*here : nullptr);
    original(reticle, seconds);
    g_preview = outer;
}

std::optional<core::HandThrow::Thrown> TakeSwing(std::uintptr_t player, const decima::Gun& gun, std::uint64_t now) {
    const std::lock_guard lock(g_input_mutex);
    return g_hand_throw.Take({player, gun.weapon}, now);
}

void CurrentPlayer(const void* player) {
    if (player == g_player) return;
    g_player = player;
    g_created = g_calls = g_tick = g_requests = g_armed_requests = g_matched_entry = g_unmatched = 0;
    g_pending.reset();
    g_last.reset();
    g_fire_count = g_fire_tick = g_fire_model = 0;
    g_opened_limits = 0;
    g_refusals = {};
    g_hand_velocities = g_hand_places = g_early = 0;
    g_trace = {};
}

bool OnNativeFire(live::Original<decima::NativeFireIntent>& original, void* attack) {
    const bool accepted = original(attack);
    const auto now = GetTickCount64();
    const auto* player = accepted && g_fire_ready && Steered(now) && !AnotherCamera() ? PlayerEntity() : nullptr;
    const auto address = reinterpret_cast<std::uintptr_t>(player);
    if (!player || !decima::PlayersAttack(attack, address, *g_tables)) return accepted;
    const auto gun = decima::PlayersGun(address, *g_tables);
    if (!gun || !gun->id || !decima::ThrownByHand(decima::GripOf(*gun)) ||
        player != PlayerEntity() || !decima::PlayersAttack(attack, address, *g_tables)) return accepted;
    const std::lock_guard lock(g_mutex);
    CurrentPlayer(player);
    ++g_fire_count;
    g_fire_tick = now;
    g_fire_model = gun->id;
    return accepted;
}

// The hand's velocity replaces the game's aim, so while a hand's throw is on its way the aim may stand anywhere: the player
// looks and turns apart from the body. Any other throw keeps the limits, and the report says how far off a refused aim was.
void OnAimLimits(live::Original<decima::AimLimits>& original, void* attack, float* least_yaw, float* most_yaw, float* yaw_rest,
                 float* least_pitch, float* most_pitch, float* pitch_rest) {
    original(attack, least_yaw, most_yaw, yaw_rest, least_pitch, most_pitch, pitch_rest);
    const auto now = GetTickCount64();
    const auto* player = g_limits_ready && Steered(now) && !AnotherCamera() ? PlayerEntity() : nullptr;
    const auto address = reinterpret_cast<std::uintptr_t>(player);
    if (!player || !decima::PlayersAttack(attack, address, *g_tables)) return;
    const auto gun = decima::PlayersGun(address, *g_tables);
    if (!gun || !decima::ThrownByHand(decima::GripOf(*gun)) || !decima::AimRefusalCaller()) return;
    bool thrown = false;
    if (Immersive()) {
        const std::lock_guard lock(g_input_mutex);
        thrown = g_hand_throw.Waiting({address, gun->weapon}, now);
    }
    const auto aim = decima::ReadAimFromBody(attack, *gun);
    {
        const std::lock_guard lock(g_mutex);
        CurrentPlayer(player);
        if (aim) g_refusals.See(now, *aim, {*most_yaw, *most_pitch});
        if (thrown) ++g_opened_limits;
    }
    if (!thrown) return;
    *least_yaw = *least_pitch = -360;
    *most_yaw = *most_pitch = 360;
}

// The hand has opened, and the animation that the game waits for is not on show. So the grenade leaves in the first update of
// its throw, where the hand is, and not a third of a second later.
bool OnThrowState(live::Original<decima::ThrowState>& original, void* state) {
    const auto now = GetTickCount64();
    const auto* player = g_mark_ready && Immersive() && Steered(now) && !AnotherCamera() ? RestPlayer(now) : nullptr;
    const auto address = reinterpret_cast<std::uintptr_t>(player);
    const auto gun = player ? decima::PlayersGun(address, *g_tables) : std::nullopt;
    bool thrown = false;
    if (gun && decima::ThrowWaits(state, address, *gun, *g_tables)) {
        const std::lock_guard lock(g_input_mutex);
        thrown = g_hand_throw.Waiting({address, gun->weapon}, now);
    }
    if (!thrown || !decima::GrenadeMayGo(*gun)) return original(state);
    {
        const std::lock_guard lock(g_mutex);
        CurrentPlayer(player);
        ++g_early;
    }
    const decima::PassedMark mark(state);
    return original(state);
}

void OnThrow(live::Original<decima::GrenadeThrow>& original, void* behavior) {
    const auto now = GetTickCount64();
    const auto* player = g_throw_ready && Steered(now) && !AnotherCamera() ? PlayerEntity() : nullptr;
    const auto actor = reinterpret_cast<std::uintptr_t>(player);
    const auto gun = player ? decima::PlayersGun(actor, *g_tables) : std::nullopt;
    const auto pending = gun ? decima::ReadGrenadeThrowRequest(behavior, *gun) : std::nullopt;
    std::optional<NativeThrow> request;
    if (pending) {
        request = NativeThrow{player, *gun};
        const std::lock_guard lock(g_mutex);
        CurrentPlayer(player);
        ++g_requests;
        if (*pending) ++g_armed_requests;
        g_pending = pending;
    }
    const auto swing = pending && *pending && Immersive() && RestPlayer(now) == player
                           ? TakeSwing(actor, *gun, now) : std::nullopt;
    std::optional<std::array<double, 3>> from;
    if (const auto eyes = swing && swing->from ? NeutralCamera(now) : std::nullopt) {  // he may walk on meanwhile
        const auto way = *swing->from + core::FlownSince(swing->velocity, now > swing->at ? now - swing->at : 0);
        from = {eyes->position[0] + way.x, eyes->position[1] + way.y, eyes->position[2] + way.z};
    }
    const auto velocity = swing ? decima::TakeGrenadeVelocity(behavior, *gun, swing->velocity, from) : std::nullopt;
    if (velocity) {
        const std::lock_guard lock(g_mutex);
        ++g_hand_velocities;
        if (velocity->place) ++g_hand_places, g_hand_place = *from;
    }
    const auto* outer = std::exchange(g_throw, request ? &*request : nullptr);
    original(behavior);
    g_throw = outer;
    if (velocity && PlayerEntity() == player) {
        const auto remaining = decima::PlayersGun(actor, *g_tables);
        if (remaining && remaining->weapon == gun->weapon && decima::GrenadeOwnsBehavior(behavior, *remaining))
            decima::GiveBackGrenadeVelocity(*velocity);
    }
}

// The boomerang has a slot 46 of its own, and each hooked place needs a function of its own.
void OnBoomerangThrow(live::Original<decima::GrenadeThrow>& original, void* behavior) { OnThrow(original, behavior); }

void* OnCreate(live::Original<decima::GrenadeCreate>& original, const void* block) {
    const auto now = GetTickCount64();
    const auto* player = g_ready && Steered(now) && !AnotherCamera() ? PlayerEntity() : nullptr;
    const bool scoped = g_throw && g_throw->player == player;
    if (!player || (!scoped && !decima::GrenadeCreateCaller())) return original(block);
    const auto address = reinterpret_cast<std::uintptr_t>(player);
    const auto gun = scoped ? std::optional{g_throw->gun} : decima::PlayersGun(address, *g_tables);
    const auto launch = gun ? decima::ReadGrenadeLaunch(block, address, *gun) : std::nullopt;
    void* created = original(block);
    if (player != PlayerEntity() || AnotherCamera()) return created;

    const std::lock_guard lock(g_mutex);
    CurrentPlayer(player);
    if (scoped) ++g_matched_entry;
    if (!launch) {
        ++g_unmatched;
        return created;
    }
    ++g_calls;
    if (created) {
        ++g_created;
        g_tick = now;
        g_last = launch;
    }
    return created;
}

std::string Triple(const auto& value) {
    char text[96];
    std::snprintf(text, sizeof text, "[%.17g,%.17g,%.17g]", double(value[0]), double(value[1]), double(value[2]));
    return text;
}

}  // namespace

void StartGrenadeProbe(const live::Host& host) {
    if (g_hooked) return;
    g_pin = host.value ? host.value("grenade.pin", 0) : nullptr;
    g_hooked = true;
    g_tables = decima::ResolveGunTables();
    auto* target = Find(host, decima::kGrenadeCreate);
    g_ready = g_tables && decima::GrenadeCreateSite(target) && live::Hook<OnCreate>::Set(host, target);
    auto* slot = Find(host, decima::kGrenadeThrow);
    g_throw_ready = g_ready && decima::GrenadeThrowSite(slot) && live::Hook<OnThrow>::Set(host, slot);
    auto* boomerang = Find(host, decima::kBoomerangThrow);
    if (g_throw_ready && decima::BoomerangThrowSite(boomerang) && live::Hook<OnBoomerangThrow>::Set(host, boomerang)) StartBoomerang(host);
    auto* fire = Find(host, decima::kNativeFireIntent);
    g_fire_ready = g_ready && decima::NativeFireIntentSite(fire) && live::Hook<OnNativeFire>::Set(host, fire);
    auto* preview = Find(host, decima::kGrenadePreview);
    auto* velocity = Find(host, decima::kGrenadeVelocity);
    g_preview_ready = g_ready && decima::GrenadePreviewSite(preview) && decima::GrenadeVelocitySite(velocity) &&
                      live::Hook<OnVelocity>::Set(host, velocity) && live::Hook<OnPreview>::Set(host, preview);
    if (g_preview_ready) StartLaunchPreview(host);
    auto* limits = Find(host, decima::kAimLimits);
    g_limits_ready = g_throw_ready && decima::AimLimitsSite(limits) && live::Hook<OnAimLimits>::Set(host, limits);
    auto* state = Find(host, decima::kThrowState);
    g_mark_ready = g_throw_ready && decima::ThrowStateSite(state) && live::Hook<OnThrowState>::Set(host, state);
}

void StopGrenadeProbe() {
    g_pin = nullptr;
    g_ready = g_throw_ready = g_fire_ready = false;
    g_preview_ready = g_limits_ready = g_mark_ready = false;
    StopLaunchPreview();
    StopBoomerang();
    ClearGrenadeInput();
    g_hooked = false;
    const std::lock_guard lock(g_mutex);
    CurrentPlayer(nullptr);
}

void FollowGrenade(core::Json& reply, std::uintptr_t player, const decima::Gun& gun, std::uint64_t now,
                   const std::optional<core::Pose>& aim, const std::optional<core::Swing>& swing, const std::optional<core::Pose>& grip) {
    const auto camera = player == reinterpret_cast<std::uintptr_t>(RestPlayer(now)) ? NeutralCamera(now) : std::nullopt;
    std::optional<GrenadeInput> input;
    std::optional<core::HandThrow::Thrown> thrown;
    if (camera && (aim || swing)) {
        const auto axis = [](const auto& a) { return core::Vec3{a[0], a[1], a[2]}; };
        const decima::BodyFrame neutral{camera->position, axis(camera->axis_right), axis(camera->axis_forward), axis(camera->axis_up)};
        if (aim && g_preview_ready) {
            if (const auto hand = decima::PlacementHand(neutral, *aim)) input = GrenadeInput{player, gun.weapon, now, hand->forward};
        }
        if (g_throw_ready && swing && swing->Pending(now) && Immersive()) {
            const auto v = core::ThrownVelocity(swing->velocity, PlayerFit().Get(core::FitKey::ThrowStrength) / 100);
            const auto world = [&](core::Vec3 a) { return neutral.right * a.x + neutral.up * a.y - neutral.forward * a.z; };
            constexpr float kReach = 1.5f;  // nobody's hand is further from his eyes
            thrown = core::HandThrow::Thrown{world(v), {}, now};
            if (grip && core::Length(grip->position) <= kReach) thrown->from = world(grip->position);
        }
    }
    bool swinging = false;
    {
        const std::lock_guard lock(g_input_mutex);
        g_input = input;
        if (thrown) g_hand_throw.Give({player, gun.weapon}, swing->tick, *thrown);
        swinging = thrown && g_hand_throw.Waiting({player, gun.weapon}, now);
    }
    reply.Add("grenade", gun.id).Add("grenade_swing", swinging).Add("grenade_aimed", gun.state == 4)
        .Add("grenade_throwing", core::GrenadeThrowing(gun.state));
    const auto kind = decima::GripOf(gun);
    if (kind == decima::WeaponGrip::Boomerang) SayBoomerang(reply, now, true);
    else if (kind == decima::WeaponGrip::Grenade && g_pin.On() && Immersive()) reply.Add("grenade_pin", true);
    const std::lock_guard lock(g_mutex);
    CurrentPlayer(reinterpret_cast<const void*>(player));
    g_trace.See(now, gun.state);
}

void LoseGrenadeHand(std::uint64_t now) {
    {
        const std::lock_guard lock(g_input_mutex);
        g_input.reset();
    }
    const std::lock_guard lock(g_mutex);
    g_trace.See(now, 0);
}

void ClearGrenadeInput() {
    const std::lock_guard lock(g_input_mutex);
    g_input.reset();
    g_hand_throw.Clear();
}

std::string GrenadeReport() {
    if (!g_ready) return R"({"ok":false,"why":"no verified native throwable site"})";
    const auto now = GetTickCount64();
    const auto* player = RestPlayer(now);
    if (!player) return R"({"ok":false,"why":"no current local player"})";
    const auto opened = [] { const std::lock_guard lock(g_input_mutex); return g_hand_throw.taken(); }();
    const std::lock_guard lock(g_mutex);
    const bool matching = g_player == player;
    auto result = core::Json().Add("ok", true).Add("calls", matching ? g_calls : 0).Add("created", matching ? g_created : 0)
        .Raw("boomerang", BoomerangReport(now)).Add("throw_probe", g_throw_ready.load()).Add("requests", matching ? g_requests : 0)
        .Add("armed_requests", matching ? g_armed_requests : 0).Add("scoped_entries", matching ? g_matched_entry : 0).Add("unmatched", matching ? g_unmatched : 0);
    if (matching && g_pending) result.Add("last_pending", *g_pending);
    result.Add("fire_probe", g_fire_ready.load()).Add("fire_count", matching ? g_fire_count : 0);
    if (matching && g_fire_count) result.Add("fire_tick", g_fire_tick).Add("fire_model", g_fire_model);
    if (matching && g_hand_places) result.Raw("hand_place", Triple(g_hand_place));
    if (matching) result.Add("hand_velocities", g_hand_velocities).Add("hand_places", g_hand_places).Raw("states", g_trace.Text())
        .Add("mark_probe", g_mark_ready.load()).Add("early", g_early).Add("opened_tick", opened)
        .Add("limits_probe", g_limits_ready.load()).Add("opened_limits", g_opened_limits).Raw("refused_aim", g_refusals.Text());
    if (matching && g_last)
        result.Raw("last", core::Json().Add("model", g_last->model).Add("tick", g_tick)
            .Raw("start", Triple(g_last->start)).Raw("velocity", Triple(g_last->velocity)).Text());
    return result.Text();
}

}  // namespace ds2
