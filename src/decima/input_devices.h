// Which device each player used last, keyboard and mouse or gamepad, as the game's input manager keeps it. DS2 1.10.89.0.
// With the keyboard or the mouse last the game sends its gamepad no vibration at all.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// The game asks its input manager what a player used, and sets its flags from the answer: one of them silences the
// gamepad's vibration. Thought to run once per frame. The player in ECX. Its answer, in AL, is not used by its one caller.
using DevicesUpdate = std::uint8_t(int player);
inline constexpr Signature kDevicesUpdate{
    "PlayerInput devices update",
    "40 53 48 83 EC 20 8B D9 48 8B 0D ?? ?? ?? ?? 8B D3 48 8B 01 FF 90 C0 00 00 00 84 C0 75 57"};
// The second load of the input manager in that update, out of reach of the bytes a hook moves.
inline constexpr Signature kInputManagerLoad{
    "PlayerInput devices update, input manager load",
    "48 8B 0D ?? ?? ?? ?? 8B D3 48 8B 01 FF 90 C8 00 00 00 84 C0 75 41"};

enum class Device : std::int32_t { Free = 0, Keyboard = 1, Gamepad = 2 };  // `Free` only as a lock

struct InputManager;  // only its table and the devices of its players are known

// Slot +0x90 of the input manager: locks a player to one device, which becomes the last one, or frees the player. The
// game itself never calls it. Locked to the gamepad the keyboard and the mouse cannot become the last device, and the
// mouse does not move. It may tell the game's states that the gamepad is active, so only the game's thread may call it.
using LockDevice = void(InputManager* manager, int player, Device lock);
inline constexpr Signature kLockDevice{
    "InputManager lock device",
    "48 63 C2 4C 8D 0C 80 46 89 84 89 A4 06 00 00 41 83 E8 01 74 14 41 83 F8 01 75 23 42 C7 84 89 A0 06 00 00 02 00 00 00"};
inline constexpr std::size_t kLockDeviceSlot = 0x90;

// The devices of a player, 0x14 bytes apart from +0x6A0. The bytes of kLockDevice hold both numbers.
struct PlayerDevices {
    Device last;
    Device lock;
    std::uint8_t changed;  // the game tells its states, then clears it
};
inline constexpr std::size_t kPlayerDevices = 0x6A0, kPlayerDevicesApart = 0x14;
inline constexpr int kPlayers = 20;  // the manager answers nothing for a player above 19

inline PlayerDevices* DevicesOf(InputManager* manager, int player) {
    return reinterpret_cast<PlayerDevices*>(reinterpret_cast<std::byte*>(manager) + kPlayerDevices +
                                            static_cast<std::size_t>(player) * kPlayerDevicesApart);
}

// Where the game keeps its input manager, from the instruction that loads it (kInputManagerLoad).
InputManager* const* InputManagerSlot(const void* load) noexcept;
// The manager in the slot, when there is one and its slot +0x90 is `lock`. None before the game made it.
InputManager* ReadInputManager(InputManager* const* slot, LockDevice* lock) noexcept;
// What a player used last, and the lock, read from any thread. None for a player the manager does not have.
std::optional<PlayerDevices> ReadDevices(InputManager* manager, int player) noexcept;
// Frees a player without the game's help: only the lock changes, so the game's states are not touched. For when the
// game's thread cannot do it.
bool FreeDevice(InputManager* manager, int player) noexcept;

}  // namespace decima
