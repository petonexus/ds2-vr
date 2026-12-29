// Whether the player's gun may reload by itself after its last round. Four states of the attack plugin ask for state 8 with no
// input at all when the magazine is empty: ready, firing from ready, aiming and firing while aiming. An automatic gun asks in
// the last one, while the trigger is still down. With automatic reload off that request is taken back, so the gun stays empty;
// the reload input (B, or the mod's own request, both input 188) is never touched.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/gun_aim.h"

namespace decima {

// Virtual slot 14 of the states, once a frame on the player's thread while the state runs, with the state object in RCX. Each
// writes the state that it wants next into the plugin and returns nothing.
using WeaponStateUpdate = void(void* state);
inline constexpr std::array kWeaponStateUpdates{
    Signature{"Ready weapon update", "48 89 5C 24 20 57 48 83 EC 20 80 B9 A9 01 00 00 00 48 8B D9"},
    Signature{"Ready weapon fire update", "48 8B 81 90 01 00 00 41 B8 C0 21 00 00 48 8B 90 48 01 00 00 48 85 D2"},
    Signature{"Aimed weapon update",
              "48 89 5C 24 10 48 89 74 24 18 57 41 56 41 57 48 83 EC 20 80 B9 A9 01 00 00 00 48 8B D9"},
    Signature{"Aimed weapon fire update",
              "48 89 5C 24 10 48 89 74 24 18 57 41 56 41 57 48 83 EC 20 80 B9 A9 01 00 00 00 48 8D B9 90 01 00 00"}};

// A launcher, a turret, a second fire mode without a magazine and a pistol that no hand can load keep the game's reload. Every
// other gun waits for a magazine by hand. Unreadable counts as its own.
bool HasOwnReload(const Gun& gun) noexcept;

struct ReloadWatch {
    std::uintptr_t plugin;
    std::uint16_t instead;  // the next state for a gun that does not reload
};

// Before the update. Nothing unless the state belongs to the player's own attack plugin, the gun in use is a firearm and
// the reload input is not pressed in this frame: only then can a request for state 8 be the game's own.
std::optional<ReloadWatch> WatchReload(const void* state, std::uintptr_t player, const GunTables& tables) noexcept;
// After the update. Puts another request in its place when the update asked for state 8 on its own: the shot that ended goes
// back to aiming or to ready, as it does with rounds left, and any other state goes on. True when it did.
bool RefuseReload(const ReloadWatch& watch) noexcept;

}  // namespace decima
