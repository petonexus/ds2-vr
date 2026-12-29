#include "ds2/arm_pace.h"

#include <windows.h>

#include <cmath>

#include "decima/breath_hold.h"
#include "decima/player_run.h"
#include "decima/run_rate.h"
#include "ds2/find.h"
#include "ds2/player_fit.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kFreshMs = 200;
std::atomic<std::uint64_t> g_arms_at = 0;
decima::RunRate g_rate;  // on the thread that updates the player, as the factor
float g_factor = 1;
const std::atomic<double>* g_low = nullptr;

int Millimetres(float metres) { return std::isfinite(metres) ? static_cast<int>(std::lround(std::clamp(metres, 0.f, 99.f) * 1000)) : -1; }
unsigned Percent(bool raised, float factor) { return raised ? static_cast<unsigned>(std::lround(factor * 100)) : 100; }

decima::StickWish* OnMoveWish(live::Original<decima::MoveWish>& original, void* request, decima::StickWish* stick, bool alternate) {
    auto* answer = original(request, stick, alternate);
    if (alternate || !stick || answer != stick || AnotherCamera()) return answer;
    const auto* player = PlayerEntity();
    if (player && decima::BreathHeld(reinterpret_cast<std::uintptr_t>(player)) && decima::CrouchedWish(request, player, *stick))
        ++g_breath_sticks;
    return answer;
}

void OnMovementLimit(live::Original<decima::MovementLimit>& original, void* parameters, int slot, float part, float rise, float hold, float fall, float step) {
    if (slot == 6 && !AnotherCamera()) part = decima::BreathLimit(parameters, PlayerEntity(), slot, part);
    original(parameters, slot, part, rise, hold, fall, step);
}

void OnRunRate(live::Original<decima::RunRateUpdate>& original, void* parameters, float seconds) {
    g_rate.Restore(parameters);
    original(parameters, seconds);
    const bool own = !AnotherCamera();
    const void* player = PlayerEntity();
    const bool arms = own && GetTickCount64() - g_arms_at.load(std::memory_order_relaxed) <= kFreshMs;
    // The game's own word, so a breath held by the button counts as one held by the hand at the mouth.
    const bool breath = own && player && decima::BreathHeld(reinterpret_cast<std::uintptr_t>(player));
    const auto fit = PlayerFit();
    g_factor = PaceNow(g_factor, arms && !breath, fit.Get(core::FitKey::RunPace), seconds);
    const auto speed = breath ? decima::RunRate::Read(parameters, player) : decima::RunRate::Speeds{};
    const bool runs = !breath && g_factor > 1 && g_rate.Raise(parameters, player, g_factor);
    g_breath_speed.own.store(Millimetres(speed.made), std::memory_order_relaxed);
    g_breath_speed.moved.store(Millimetres(speed.moved), std::memory_order_relaxed);
    g_breath_speed.asked.store(Millimetres(speed.made), std::memory_order_relaxed);
    g_arm_pace.store(Percent(runs, g_factor), std::memory_order_relaxed);
}

}  // namespace

void StartArmPace(const live::Host& host) {
    g_low = host.value("breath.low", 1);
    auto* run = Find(host, decima::kRunRate);
    if (!run || !live::Hook<OnRunRate>::Set(host, run)) host.log("run: the arms go as fast as the game does");
    auto* wish = Find(host, decima::kMoveWish);
    if (!wish || !live::Hook<OnMoveWish>::Set(host, wish)) host.log("breath: using the game's own stick cap");
    auto* limit = Find(host, decima::kMovementLimit);
    if (!decima::HasBreathLimitCall(limit) || !live::Hook<OnMovementLimit>::Set(host, limit)) host.log("breath: using the game's own walk limit");
}

bool BreathKeepsLow() {
    const auto player = !AnotherCamera() && g_low && g_low->load() != 0 ? reinterpret_cast<std::uintptr_t>(PlayerEntity()) : 0;
    if (!player || !decima::BreathHeld(player)) return false;
    const auto run = decima::ReadPlayerRun(player);
    return run && run->crouched;  // a run stands him up, also with the breath held
}

void WantArmPace(bool arms, std::uint64_t now) {
    if (arms) g_arms_at.store(now, std::memory_order_relaxed);
}

}  // namespace ds2
