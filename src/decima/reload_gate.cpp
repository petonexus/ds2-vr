#include "decima/reload_gate.h"

#include "decima/gun_magazine.h"

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kStateControl = 0xA0, kStatePlugin = 0x190;
constexpr std::size_t kState = 0x118;
constexpr std::size_t kRequested = 0x11A;  // next state of the attack plugin, a u16 whose low byte is the state
constexpr std::size_t kPressed = 0x2B8, kLocked = 0x730C;
constexpr std::uint32_t kReloadInput = 1u << 28;  // input function 188
constexpr std::uint8_t kReady = 2, kReadyFire = 3, kAiming = 4, kAimedFire = 6, kReloading = 8;

}  // namespace

bool HasOwnReload(const Gun& gun) noexcept {
    const auto detail = ReadFirearmDetail(gun);
    return !detail || (detail == FirearmDetail::Handgun && !LoadsByHand(gun.weapon)) || detail == FirearmDetail::BloodHandgun ||
           detail == FirearmDetail::GrenadeLauncher || detail == FirearmDetail::RocketLauncher ||
           detail == FirearmDetail::MissileLauncher || detail == FirearmDetail::UndeployedTurret ||
           detail == FirearmDetail::DeployedTurret || SecondModeWithoutMagazine(gun.weapon);
}

std::optional<ReloadWatch> WatchReload(const void* state, std::uintptr_t player, const GunTables& tables) noexcept {
    const auto at = reinterpret_cast<Address>(state);
    Address plugin = 0, control = 0;
    if (!at || !ReadMemory(at + kStatePlugin, plugin) || !PlayersAttack(reinterpret_cast<const void*>(plugin), player, tables) ||
        !ReadMemory(at + kStateControl, control) || !control) return {};
    const auto gun = PlayersGun(player, tables);
    if (!gun || HasOwnReload(*gun)) return {};
    // The very test the game makes: pressed in this frame and not locked out.
    std::uint32_t pressed = 0, locked = 0;
    if (!ReadMemory(control + kPressed, pressed) || !ReadMemory(control + kLocked, locked) ||
        ((pressed & kReloadInput) && !(locked & kReloadInput))) return {};
    ReloadWatch watch{plugin, 0};
    std::uint8_t running = 0;
    if (!ReadMemory(plugin + kRequested, watch.instead) || !ReadMemory(plugin + kState, running) ||
        (watch.instead & 0xFF) == kReloading) return {};
    if (running == kReadyFire) watch.instead = kReady;
    if (running == kAimedFire) watch.instead = kAiming;
    return watch;
}

bool RefuseReload(const ReloadWatch& watch) noexcept {
    std::uint16_t now = 0;
    if (!ReadMemory(watch.plugin + kRequested, now) || (now & 0xFF) != kReloading) return false;
    *reinterpret_cast<volatile std::uint16_t*>(watch.plugin + kRequested) = watch.instead;
    return true;
}

}  // namespace decima
