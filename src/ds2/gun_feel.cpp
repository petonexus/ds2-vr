#include "ds2/gun_feel.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>

#include "core/json.h"

#include "core/gun_feel.h"
#include "ds2/arm_probe.h"
#include "ds2/gun_aim.h"

namespace ds2 {
namespace {

std::uint32_t g_last_shots = 0;
std::atomic<std::uint64_t> g_empty_clicks{0};
std::atomic<std::uint64_t> g_magazine_ends{0};
struct EndSample {
    std::uint32_t shot = 0;
    std::uint8_t state = 0;
    bool usable = false;
    std::optional<std::uint16_t> at_shot;
};
std::mutex g_sample_lock;
EndSample g_sample;
core::DryPull g_trigger;
core::GunFeel g_feel;              // the session's thread only
std::uintptr_t g_weapon = 0;       // the gun it followed last
std::uint64_t g_last = 0;          // when it was asked last
constexpr std::uint8_t kRight = 1;
constexpr std::uint64_t kGapMs = 250;  // a session that paused or began again starts from the gun as it is

}  // namespace

std::array<core::Tick, 2> GunTicks(core::FireInput input) {
    const auto now = GetTickCount64();
    const auto gun = PlayersGunNow();
    const auto weapon = gun ? gun->weapon : 0;
    const auto shots = static_cast<std::uint32_t>(PlayersShots());
    // Another gun, or a session after a pause, counts from where it is: what happened meanwhile is not felt now.
    if (weapon != g_weapon || now < g_last || now - g_last > kGapMs) {
        g_feel.Reset();
        g_trigger = {};
        g_last_shots = shots;
        g_weapon = weapon;
    }
    g_last = now;
    core::GunSample sample;
    sample.state = gun ? gun->state : 0;
    sample.charged = gun && input.usable && decima::ReadGunCharge(*gun) == 1.f;
    sample.hand = kRight;
    sample.shots = shots;
    sample.both_hands = gun && sample.shots != g_last_shots && LeftHandOnGun();
    if (sample.shots > g_last_shots) {
        const auto at_shot = input.usable ? LoadedForHaptics(weapon, true) : std::nullopt;
        sample.rounds = at_shot;
        const std::lock_guard lock(g_sample_lock);
        g_sample = {shots, sample.state, input.usable, at_shot};
    }
    input.usable = input.usable && gun && core::GunCanShoot(sample.state) && sample.shots == g_last_shots;
    const auto rounds = g_trigger.NeedsRounds(input) ? LoadedForHaptics(weapon, false) : std::nullopt;
    if (g_trigger.Next(now, input, rounds)) {
        sample.fire_pressed = true;
        sample.rounds = 0;
    }
    g_last_shots = sample.shots;
    const auto ticks = g_feel.Next(sample);
    if (ticks[kRight] == core::kLastShot) g_magazine_ends.fetch_add(1, std::memory_order_relaxed);
    if (sample.fire_pressed && ticks[kRight] == core::kEmptyClick)
        g_empty_clicks.fetch_add(1, std::memory_order_relaxed);
    return ticks;
}

std::string MagazineSample() {
    const auto amount = [](const auto& n) { return n ? std::to_string(*n) : std::string("null"); };
    EndSample sample;
    {
        const std::lock_guard lock(g_sample_lock);
        sample = g_sample;
    }
    return core::Json().Add("shot", sample.shot).Add("state", sample.state).Add("usable", sample.usable)
        .Raw("at_shot", amount(sample.at_shot)).Text();
}

std::uint64_t MagazineEnds() {
    return g_magazine_ends.load(std::memory_order_relaxed);
}

std::uint64_t EmptyClicks() {
    return g_empty_clicks.load(std::memory_order_relaxed);
}

}  // namespace ds2