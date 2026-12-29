// Which way the game's own preview sends a launcher's round, driven through the hook as the game calls it.
#include "ds2/launch_preview.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "decima/grenade_spawn.h"

namespace {

using Bytes = std::array<std::byte, 0x2600>;
using Velocity = decima::GrenadeVelocity;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "launch preview: %s\n", why);
    std::exit(1);
}
void Put(auto& bytes, std::size_t offset, const auto& value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
std::uintptr_t At(const auto& bytes) { return reinterpret_cast<std::uintptr_t>(bytes.data()); }

std::atomic<std::int32_t> g_inside;
Velocity* g_game = nullptr;  // as the game's table has it: the hook while the mod runs
constexpr float kRound = 44;

// The game's own slot 55: the direction it was given times the speed of the round.
float* Native(void*, float* output, const float* direction) {
    for (int i = 0; i != 4; ++i) output[i] = direction[i] * kRound;
    return output;
}

live::Host MakeHost(bool found) {
    live::Host host{};
    host.log = [](const char*) {};
    host.inside = &g_inside;
    host.guard = [](void (*body)(void*), void* context) {
        body(context);
        return true;
    };
    host.hook = [](void* target, void* detour, void** original) {
        *original = target;
        g_game = reinterpret_cast<Velocity*>(detour);
        return true;
    };
    host.find = found ? [](const char*, const char*) { return reinterpret_cast<void*>(&Native); }
                      : [](const char*, const char*) -> void* { return nullptr; };
    return host;
}

struct Weapon {
    alignas(16) Bytes entity{}, behaviour{};
    std::array<std::byte, 0x200> params{};
    std::array<std::byte, 0x40> reticle{};
    decima::Gun gun;

    explicit Weapon(std::uint16_t id, std::uint8_t detail) : gun{At(entity), 4, id} {
        Put(params, 0x39, std::uint8_t{1});
        Put(params, 0x3A, detail);
        Put(entity, 0x2180, At(params));
        Put(entity, 0x2188, id);
        Put(entity, 0x21C0, At(behaviour));
        Put(behaviour, 0x50, At(entity));
        Put(reticle, 0x20, At(entity) + 0x20);
    }
};

struct Frame {
    std::array<double, 3> position{10, 20, 3};
    std::array<core::Vec3, 3> axes;  // right, forward, up
};
// A barrel turned to the left of north, in the game's axes.
Frame Barrel(float degrees) {
    const float turn = degrees * 3.14159265f / 180;
    return {{10, 20, 3}, {{{std::cos(turn), std::sin(turn), 0}, {-std::sin(turn), std::cos(turn), 0}, {0, 0, 1}}}};
}

core::Vec3 Launch(Weapon& weapon) {
    alignas(16) std::array camera{0.f, 1.f, 0.f, 0.f}, out{0.f, 0.f, 0.f, 0.f};  // what the camera looks at is straight ahead
    Check(g_game(weapon.behaviour.data(), out.data(), camera.data()) == out.data(), "the answer is the caller's buffer");
    return {out[0], out[1], out[2]};
}
bool Along(core::Vec3 launched, float degrees) {
    return core::Length(launched - Barrel(degrees).axes[1] * kRound) < .001f;
}

}  // namespace

int main() {
    Weapon launcher(61, 13), rifle(12, 4);
    auto host = MakeHost(true);
    g_game = &Native;
    ds2::StartLaunchPreview(host);
    Check(g_game != &Native, "the launch is hooked");

    Check(Along(Launch(launcher), 0), "outside a preview the game's own direction stays");
    for (const float degrees : {-40.f, 28.f}) {
        const auto barrel = Barrel(degrees);
        {
            const ds2::LaunchPreview scope(launcher.reticle.data(), launcher.gun);
            Check(Along(Launch(launcher), 0), "until the game has resolved the barrel its direction stays");
            ds2::NoteLauncherBarrel(launcher.behaviour.data(), &barrel);
            Check(Along(Launch(launcher), degrees) && Along(Launch(launcher), degrees), "then every launch of this preview goes along the barrel");
            Check(Along(Launch(rifle), 0), "and one of another weapon does not");
        }
        Check(std::abs(ds2::BarrelPreviews().turned - std::abs(degrees)) < .1f, "the report says how far the camera was off");
        Check(Along(Launch(launcher), 0), "after the preview the game's own direction is back");
    }
    Check(ds2::BarrelPreviews().count == 4, "and how many it turned");

    const auto barrel = Barrel(28);
    const auto stays = [&](Weapon& weapon, const void* reticle, std::optional<decima::Gun> held, const char* why) {
        const ds2::LaunchPreview scope(reticle, held);
        ds2::NoteLauncherBarrel(weapon.behaviour.data(), &barrel);
        Check(Along(Launch(weapon), 0), why);
    };
    stays(launcher, launcher.reticle.data(), {}, "a hand out of the cameras leaves the preview to the game");
    stays(launcher, rifle.reticle.data(), launcher.gun, "so does the preview of somebody else's weapon");
    stays(rifle, rifle.reticle.data(), rifle.gun, "a rifle is no launcher");
    auto swapped = launcher.gun;
    swapped.id = 64;
    stays(launcher, launcher.reticle.data(), swapped, "a launcher that has just been changed is not the one in the hand");
    auto broken = barrel;
    broken.axes[1] = {0, 0, 0};
    {
        const ds2::LaunchPreview scope(launcher.reticle.data(), launcher.gun);
        ds2::NoteLauncherBarrel(launcher.behaviour.data(), &broken);
        Check(Along(Launch(launcher), 0), "a barrel without a direction turns nothing");
    }

    ds2::StopLaunchPreview();
    stays(launcher, launcher.reticle.data(), launcher.gun, "a stopped mod turns nothing");
    host = MakeHost(false);
    ds2::StartLaunchPreview(host);
    stays(launcher, launcher.reticle.data(), launcher.gun, "nor one whose launch was not found");
}
