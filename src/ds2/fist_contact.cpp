#include "ds2/fist_contact.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "core/fists.h"
#include "core/live.h"
#include "decima/balance.h"
#include "decima/melee.h"
#include "ds2/blow_gate.h"
#include "ds2/cargo_throw.h"
#include "ds2/find.h"
#include "ds2/fist_blows.h"
#include "ds2/fist_touch.h"
#include "ds2/hand_cargo.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

FistBlows g_blows;
std::atomic<std::uint64_t> g_danger = 0;
decima::MeleeTables g_tables{};  // written once, before g_ready
std::atomic<bool> g_ready = false, g_tried = false;
thread_local bool g_in_blow = false;  // this thread is inside the game's update of the player's blow
thread_local bool g_lent = false;     // and the game is in none, but the mod has begun that update for a fist
std::atomic<std::uint64_t> g_left = 0;  // when such an update last ran, while what it has made is still there
std::atomic<std::uintptr_t> g_made = 0;  // and that
decima::GloveBlow* g_glove = nullptr;  // as g_tables
decima::GloveJointPose* g_glove_pose = nullptr;  // set before the effect hook is installed
std::array<std::atomic<unsigned>, 2> g_glove_effects{};
std::array<std::atomic<unsigned>, 2> g_glove_hits{};
std::array<std::atomic<float>, 2> g_glove_damage{};  // what the game's sphere receives in a sweep that hits
decima::RowBegin* g_row = nullptr;

// How far the nearest enemy that the game lists is from a place in the world, on the same floor.
std::optional<float> EnemyGap(const std::array<double, 3>& at) {
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    const auto enemies = g_ready && player ? decima::ReadMeleeTargets(player, g_tables) : std::nullopt;
    std::optional<float> nearest;
    for (std::size_t i = 0; enemies && i < enemies->count; ++i) {
        core::Vec3 to{};
        for (const auto [part, axis] : {std::pair{&to.x, 0}, {&to.y, 1}, {&to.z, 2}}) *part = static_cast<float>(enemies->at[i][axis] - at[axis]);
        const auto gap = core::FistGap(to, {});
        if (gap && (!nearest || *gap < *nearest)) nearest = gap;
    }
    return nearest;
}

// On the thread that updates the player, which is the game's own for this. One detour for the bare hands, one for the glove, one for a crate.
template <int>
void Combo(live::Original<decima::ComboUpdate>& original, void* state, float seconds) {
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    g_in_blow = false;
    if (!g_ready || !player || AnotherCamera()) return original(state, seconds);
    g_blows.Update(GetTickCount64(), state, player, g_tables, [&] {
        g_in_blow = true;
        original(state, seconds);
        g_in_blow = false;
    }, g_lent);
}

// Whether the blow that the game begins is one of the power glove. Its row has no kick, that of the bare hands has one also with a glove on.
bool Glove(live::Original<decima::GloveBlow>& original, const void* state) {
    return original(state) && !(g_ready && g_blows.Kicks(GetTickCount64()));
}

std::uintptr_t GloveEffect(live::Original<decima::JointEffect>& original, void* parameters, std::uint8_t effect, std::int32_t joint,
                           const float* direction, const void* pose) {
    const auto hand = g_in_blow && g_lent ? g_blows.LentGloveHand() : std::nullopt;
    const auto player = hand ? reinterpret_cast<std::uintptr_t>(PlayerEntity()) : 0;
    if (!decima::IsGloveEffectCall(parameters, player, effect, joint)) return original(parameters, effect, joint, direction, pose);
    std::int32_t right = -1;
    alignas(32) decima::JointEffectPose right_pose{};
    alignas(16) std::array<float, 4> right_direction{};
    const bool moved = *hand == 1 && decima::ReadRightGloveEffect(player, *g_glove_pose, right, right_pose, right_direction);
    const auto shown = moved ? original(parameters, effect, right, right_direction.data(), right_pose.data()) :
                              original(parameters, effect, joint, direction, pose);
    if (shown && (*hand == 0 || moved)) g_glove_effects[*hand].fetch_add(1, std::memory_order_relaxed);
    return shown;
}

// The bare-hand plugin's own update, on the same thread. This is where a fist has its blow, with no move of the player.
void Fight(live::Original<decima::FightUpdate>& original, void* plugin) {
    g_lent = false;
    original(plugin);
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    if (!g_ready || !player || AnotherCamera()) return;
    constexpr std::uint64_t kLeavesMs = 300;  // a hit has long been dealt with then
    const auto now = GetTickCount64();
    if (!g_blows.Lends(now)) {
        if (g_left && now - g_left > kLeavesMs && decima::LentBlow::End(plugin, player, g_tables, g_row, g_made)) g_left = 0;
        return;
    }
    if (auto blow = decima::LentBlow::Begin(plugin, player, g_tables, g_glove, g_row)) {
        g_lent = true, g_left = now;
        blow->Run();  // through Combo
        g_made = decima::LentBlow::Made(plugin);
        g_lent = false;
    }
    g_blows.Refuse(now);  // says nothing about a fist that has it
}

// Everybody's attacks come through here, on any thread. Only the player's own blow looks along the fist, hits the part nearest
// to it, and pushes the way the fist went, away from the side that it met. Then the rest of that blow hits nobody.
std::int32_t Sphere(live::Original<decima::SphereAttack>& original, void* attack, const double* at, float radius, float damage,
                    const void* filter, const void* unused, const void* asked, void* asker, const void* source, const float* push,
                    std::int32_t pushes, float scale, std::uint32_t layers, void* found, std::int32_t most) {
    std::int32_t hit = 0;
    const auto look = [&](const FistBlows::Glance& glance) {
        core::Vec3 along{push[0], push[1], push[2]};
        const float length = core::Length(glance.way), strength = core::Length(along);
        if (length > .01f && std::isfinite(strength)) along = glance.way * (strength / length);
        alignas(16) const std::array<float, 4> given{along.x, along.y, along.z, along.z};  // the game fills the fourth with the third
        const auto query = [&](decima::HitAsked* ours, void* pass) {
            return decima::LookAfresh(filter, g_tables, [&] {
                return original(attack, glance.at.data(), radius * glance.size, damage, filter, unused, reinterpret_cast<const void*>(ours), pass, source,
                                given.data(), pushes, scale, layers, found, most);
            });
        };
        if (!glance.hits) return SeeNearest(glance.at, query);
        std::optional<FistTouch> touch;
        hit += HitNearest(glance.at, along, reinterpret_cast<decima::HitAsked*>(const_cast<void*>(asked)), asker, query, touch, glance.aim);
        return touch;
    };
    const auto hand = g_in_blow && g_lent ? g_blows.LentGloveHand() : std::nullopt;
    if (!(g_in_blow && push && !found && g_blows.Follow(asker, {at[0], at[1], at[2]}, radius, look)))
        hit = original(attack, at, radius, damage, filter, unused, asked, asker, source, push, pushes, scale, layers, found, most);
    if (hand && hit > 0 && std::isfinite(damage)) {
        g_glove_damage[*hand].store(damage, std::memory_order_relaxed);
        g_glove_hits[*hand].fetch_add(static_cast<unsigned>(hit), std::memory_order_relaxed);
    }
    return hit;
}

void Start(const live::Host& host) {
    if (g_tried.exchange(true)) return;
    if (host.value) {
        g_blows.HearCrates(host.value("crate.blow", CrateBlowAtFirst()));
        g_blows.HearWait(host.value("punch.hurt_ms", HitWaitAtFirst()));
        g_blows.HearSingle(host.value("punch.single", SinglePunchAtFirst()));
        g_blows.HearCombo(host.value("punch.combo", ComboAtFirst()));
        g_blows.HearReach(host.value("punch.reach_cm", kReachCm));
    }
    auto* update = Find(host, decima::kComboUpdate);
    auto* glove = Find(host, decima::kGloveUpdate);
    auto* crate = Find(host, decima::kCrateUpdate);
    if (const auto tables = decima::ResolveMeleeTables(update, glove, crate)) {
        g_tables = *tables;
        g_ready = live::Hook<Combo<0>>::Set(host, update);
    }
    const bool gloves = g_ready && g_tables.glove && live::Hook<Combo<1>>::Set(host, glove);
    if (g_ready && !gloves) host.log("fists: a blow with a power glove stays the game's own");
    if (gloves) {
        auto* effect = Find(host, decima::kJointEffect);
        auto* pose = Find(host, decima::kGloveJointPose);
        g_glove_pose = reinterpret_cast<decima::GloveJointPose*>(pose);
        if (!decima::HasGloveEffectCalls(effect, pose) || !live::Hook<GloveEffect>::Set(host, effect)) host.log("fists: the power glove effect uses the game's hand");
    }
    if (g_ready && !(g_tables.crate && live::Hook<Combo<2>>::Set(host, crate)))
        host.log("fists: a blow with a crate stays the game's own");
    auto* fight = g_ready ? Find(host, decima::kFightUpdate) : nullptr;
    g_glove = reinterpret_cast<decima::GloveBlow*>(gloves ? Find(host, decima::kGloveBlow) : nullptr);
    if (g_glove && !live::Hook<Glove>::Set(host, reinterpret_cast<void*>(g_glove))) host.log("fists: with a power glove on no punch is a kick");
    g_row = reinterpret_cast<decima::RowBegin*>(g_ready ? Find(host, decima::kRowBegin) : nullptr);
    const auto* lends = host.value ? host.value("punch.lend", LendsAtFirst()) : nullptr;
    if (lends && g_glove && decima::IsFightUpdate(fight, g_tables) && live::Hook<Fight>::Set(host, fight)) g_blows.HearLend(lends);
    else if (g_ready) host.log("fists: each punch is an attack of the game, which moves the player, and waits for the end of a hit that holds him");
    auto* sphere = g_ready ? Find(host, decima::kSphereAttack) : nullptr;
    if (g_ready) ThrowsHearEnemies(&EnemyGap);
    if (g_ready && !(sphere && live::Hook<Sphere>::Set(host, sphere)))
        host.log("fists: a blow looks only where the fist is, not along its way");
    host.log(g_ready ? "fists: a blow hits where the tracked fist is"
                     : "fists: the game's blows are not as this build has them, so they hit when their animation does");
}

}  // namespace

double CrateBlowAtFirst() {
    wchar_t option[2]{};
    return GetEnvironmentVariableW(L"DS2VR_CRATE_BLOW", option, 2) == 1 && option[0] == L'0' ? 0 : 1;
}

double SinglePunchAtFirst() {
    wchar_t option[2]{};
    return GetEnvironmentVariableW(L"DS2VR_PUNCH_SINGLE", option, 2) == 1 && option[0] == L'0' ? 0 : 1;
}

double LendsAtFirst() {
    wchar_t option[2]{};
    return GetEnvironmentVariableW(L"DS2VR_PUNCH_LEND", option, 2) == 1 && option[0] >= L'0' && option[0] <= L'2' ? option[0] - L'0' : 2;
}

double ComboAtFirst() {
    wchar_t option[2]{};
    return GetEnvironmentVariableW(L"DS2VR_PUNCH_COMBO", option, 2) == 1 && option[0] >= L'0' && option[0] <= L'2' ? option[0] - L'0' : 0;
}

double HitWaitAtFirst() {
    wchar_t option[8]{}, *end = option;
    const auto length = GetEnvironmentVariableW(L"DS2VR_PUNCH_HURT_MS", option, 8);
    const double ms = length && length < 8 ? std::wcstod(option, &end) : 0;
    return end != option && !*end ? ms : static_cast<double>(core::ThrownFist::kHurtMs);
}

unsigned HitWait() { return g_blows.HitWait(); }

void StopFists() {
    g_ready = g_tried = false;
    g_blows.HearCrates(nullptr);
    g_blows.HearWait(nullptr);
    g_blows.HearSingle(nullptr);
    g_blows.HearLend(nullptr);
    g_blows.HearCombo(nullptr);
    g_blows.HearReach(nullptr);
    g_left = 0;
    ForgetBlows();
    ThrowsHearEnemies(nullptr);
    g_blows.Forget();
    g_danger = 0;
}

bool AskForBlow(const void* player, const std::function<bool()>& ask) {
    if (!player || !g_blows.Thrown(GetTickCount64())) return ask();
    const decima::LeanAside upright(player);
    g_blows.Leans(upright.was());
    return ask();
}

void FeelFists(std::uint64_t now, const HandsNow& hands) {
    if (!g_ready) return;
    FistBlows::Hands felt{now, hands.player, hands.glove_knuckles, {}, false, {}, hands.body};
    felt.hurt = hands.held && decima::Hurt(*hands.held);
    for (std::size_t side = 0; side < felt.knuckles.size(); ++side)
        if (!felt.knuckles[side]) felt.knuckles[side] = hands.palms[side];
    if (const auto targets = decima::ReadMeleeTargets(hands.player, g_tables)) {
        felt.listed = targets->count;
        felt.enemies = *targets;
        for (std::size_t i = 0; i < targets->count; ++i) {
            const auto enemy = hands.body.Point(targets->at[i]);
            felt.in_reach |= core::InPunchingReach(enemy, felt.knuckles);
            for (std::size_t side = 0; side < felt.gaps.size(); ++side) {
                const auto gap = felt.knuckles[side] ? core::FistGap(enemy, *felt.knuckles[side]) : std::nullopt;
                if (gap && (!felt.gaps[side] || *gap < *felt.gaps[side])) felt.gaps[side] = gap;
            }
        }
    }
    if (felt.hurt || felt.enemies.count) g_danger.store(now, std::memory_order_relaxed);
    g_blows.Feel(felt);
}

bool RecentMelee(std::uint64_t now) {
    const auto at = g_danger.load(std::memory_order_relaxed);
    return at && (now < at || now - at < 3000);
}

bool FistCommand(const live::Host& host, const char* request, char* answer, std::size_t size) {
    // The search through the game's code belongs with the other hooks of the hands, not in the first punch.
    if (std::string_view(request).starts_with("arms begin")) Start(host);
    const auto now = GetTickCount64();
    if (std::string_view(request) == "fists status") {
        std::snprintf(answer, size, "%s", g_blows.Status(now).c_str());
        return true;
    }
    if (std::string_view(request) == "fists glove") {
        std::snprintf(answer, size, R"({"effects":[%u,%u],"hits":[%u,%u],"sphere_damage":[%g,%g]})",
                      g_glove_effects[0].load(), g_glove_effects[1].load(), g_glove_hits[0].load(), g_glove_hits[1].load(),
                      static_cast<double>(g_glove_damage[0].load()), static_cast<double>(g_glove_damage[1].load()));
        return true;
    }
    if (std::string_view(request) == core::kFistButton) {
        ToldOfBlow(now);
        std::snprintf(answer, size, "%s", R"({"ok": true})");
        return true;
    }
    if (constexpr std::string_view kNote = "fists note "; std::string_view(request).starts_with(kNote)) {
        host.log(("swing: " + std::string(std::string_view(request).substr(kNote.size()))).c_str());
        std::snprintf(answer, size, "%s", R"({"ok": true})");
        return true;
    }
    const auto order = core::ParseFists(request);
    if (!order) return false;
    if (const auto began = FightingRequests()) g_blows.Began(began->tick, began->request);
    std::string line;
    const auto report = g_blows.Answer(now, order->striking, line, order->crate);
    if (!line.empty()) host.log(line.c_str());
    std::snprintf(answer, size, "%s", core::FistReply(g_ready ? report : core::FistReport{}).c_str());
    return true;
}

}  // namespace ds2
