#include "ds2/gamepad.h"

#include <atomic>

#include "core/rumble.h"
#include "decima/input_devices.h"
#include "ds2/find.h"
#include "ds2/jump.h"
#include "ds2/ladder_top.h"

namespace ds2 {
namespace {

std::atomic<bool> g_tried = false, g_wanted = false;
std::atomic<decima::InputManager* const*> g_slot = nullptr;
std::atomic<decima::LockDevice*> g_lock = nullptr;
std::atomic<int> g_held = -1;
core::GamepadHold g_hold;  // on the game's thread, or once the game is out of the mod

// The game's own update, with the lock changed first, so that the flags it sets in this frame see it.
std::uint8_t OnDevices(live::Original<std::uint8_t(int)>& original, int player) {
    auto* lock = g_lock.load();
    if (auto* manager = decima::ReadInputManager(g_slot, lock)) {
        if (const auto step = g_hold.Next(g_wanted, player)) {
            lock(manager, step->player, step->gamepad ? decima::Device::Gamepad : decima::Device::Free);
            g_held = step->gamepad ? step->player : -1;
        }
    }
    return original(player);
}

}  // namespace

void FollowDevices(const live::Host& host) {
    StartJump(host);  // the jump's own first-person gate, hooked once with the devices
    StartLadderTop(host);
    if (g_tried) return;
    FollowDevices(host, {Find(host, decima::kDevicesUpdate), Find(host, decima::kInputManagerLoad), Find(host, decima::kLockDevice)});
}

void FollowDevices(const live::Host& host, const DevicePlaces& places) {
    if (g_tried.exchange(true) || !places.update || !places.load || !places.lock) return;
    g_slot = decima::InputManagerSlot(places.load);
    g_lock = reinterpret_cast<decima::LockDevice*>(places.lock);
    if (!live::Hook<OnDevices>::Set(host, places.update)) g_lock = nullptr;
}

void WantGamepad(bool wanted) { g_wanted = wanted; }

void StopDevices() {
    StopJump();
    StopLadderTop();
    if (const auto player = g_hold.Forget()) decima::FreeDevice(decima::ReadInputManager(g_slot, g_lock), *player);
    g_tried = g_wanted = false;
    g_slot = nullptr;
    g_lock = nullptr;
    g_held = -1;
}

GamepadReport ReportGamepad() {
    const int held = g_held;
    const auto devices = held < 0 ? std::nullopt : decima::ReadDevices(decima::ReadInputManager(g_slot, g_lock), held);
    return {held, devices ? static_cast<int>(devices->last) : -1};
}

}  // namespace ds2
