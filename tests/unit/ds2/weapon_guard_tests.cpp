// The jolt of a blow on the taut cord (issue 144) against a made-up guard of the game. The file under test is taken in whole.
#include "ds2/weapon_guard.cpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>

namespace {

decima::GuardDamage* g_detour = nullptr;
bool g_steered = true, g_camera = false, g_counts = true;
std::uintptr_t g_owner[2]{};
std::atomic<std::int32_t> g_inside = 0;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "weapon guard: %s\n", why);
    std::exit(1);
}

// As 0xF83870 does it: the push and three strengths, each by a rate of the weapon.
void Game(void*, void* attack) {
    if (!g_counts) return;
    for (const auto at : {0x20u, 0x24u, 0x28u, 0x2Cu, 0x90u, 0x94u, 0x98u}) {
        float value;
        std::memcpy(&value, static_cast<std::byte*>(attack) + at, sizeof value);
        value *= .25f;
        std::memcpy(static_cast<std::byte*>(attack) + at, &value, sizeof value);
    }
}

// The two hands feel it, or neither does.
bool Blow(const void* player, std::array<float, 4> push = {1, 0, 0, 0}) {
    std::array<std::byte, 0xA0> attack{};
    const std::uint16_t kind = 475;
    const std::array strength{30.f, 20.f, 10.f};
    std::memcpy(attack.data(), &kind, sizeof kind);
    std::memcpy(attack.data() + 0x20, &push, sizeof push);
    std::memcpy(attack.data() + 0x90, &strength, sizeof strength);
    std::uintptr_t context[4]{reinterpret_cast<std::uintptr_t>(player)};
    ds2::g_feel = {};  // the rest between two blows is a matter of core::GuardFeel
    g_detour(context, attack.data());
    float left;
    std::memcpy(&left, attack.data() + 0x90, sizeof left);
    Check(left == (g_counts ? 7.5f : 30.f), "the game's own guard has run, once");
    const auto ticks = ds2::TakeWeaponGuardTicks(GetTickCount64());
    Check(ticks[0].amplitude == ticks[1].amplitude && ticks[0].again_ms == ticks[1].again_ms, "both hands hold the cord and feel the same");
    Check(!ds2::TakeWeaponGuardTicks(GetTickCount64())[0].Any(), "once");
    return ticks[0].Any();
}

}  // namespace

namespace ds2 {
bool Steered(std::uint64_t) { return g_steered; }
bool AnotherCamera() { return g_camera; }
const void* PlayerEntity() { return &g_owner[0]; }
}  // namespace ds2

int main() {
    live::Host host{};
    static int target;
    host.log = [](const char*) {};
    host.inside = &g_inside;
    host.guard = [](void (*body)(void*), void* context) { return body(context), true; };
    host.find = [](const char* name, const char*) -> void* { return name == decima::kWeaponGuardReducer.name ? &target : nullptr; };
    host.hook = [](void* place, void* detour, void** original) {
        Check(place == &target, "only the weapon's guard is hooked");
        g_detour = reinterpret_cast<decima::GuardDamage*>(detour);
        *original = reinterpret_cast<void*>(&Game);
        return true;
    };
    ds2::StartWeaponGuard(host);

    for (const auto push : {std::array{1.f, 0.f, 0.f, 0.f}, {-1.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {0.f, 0.f, 0.f, 0.f}})
        Check(Blow(&g_owner[0], push), "a stopped blow is felt from every side");
    Check(!Blow(&g_owner[1]), "the guard of somebody else is not his");
    g_counts = false;
    Check(!Blow(&g_owner[0]), "a blow that went through is no jolt");
    g_counts = true, g_camera = true;
    Check(!Blow(&g_owner[0]), "nor is one in a scene of the game");
    g_camera = false, g_steered = false;
    Check(!Blow(&g_owner[0]), "nor one outside VR");
    const auto report = ds2::WeaponGuardJson();
    Check(report == R"({"ready": true, "hits": 5, "stopped": 4, "felt": 4, "last": 475})", report.c_str());
}
