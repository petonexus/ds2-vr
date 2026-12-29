#include "decima/input_devices.h"

#include <windows.h>

#include <cstring>

namespace decima {
namespace {

template <typename T>
bool Read(const T* source, T& value) noexcept {
    __try {
        value = *source;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool Write(Device* target, Device value) noexcept {
    __try {
        *reinterpret_cast<volatile Device*>(target) = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

InputManager* const* InputManagerSlot(const void* load) noexcept {
    if (!load) return nullptr;
    const auto* bytes = static_cast<const std::byte*>(load);
    std::int32_t displacement;
    std::memcpy(&displacement, bytes + 3, sizeof displacement);  // mov rcx, [rip + displacement]: 7 bytes
    return reinterpret_cast<InputManager* const*>(bytes + 7 + displacement);
}

InputManager* ReadInputManager(InputManager* const* slot, LockDevice* lock) noexcept {
    InputManager* manager = nullptr;
    void* const* table = nullptr;
    void* method = nullptr;
    if (!slot || !lock || !Read(slot, manager) || !manager ||
        !Read(reinterpret_cast<void* const* const*>(manager), table) || !table ||
        !Read(table + kLockDeviceSlot / sizeof(void*), method) || method != reinterpret_cast<void*>(lock)) {
        return nullptr;
    }
    return manager;
}

std::optional<PlayerDevices> ReadDevices(InputManager* manager, int player) noexcept {
    PlayerDevices devices;
    if (!manager || player < 0 || player >= kPlayers || !Read(DevicesOf(manager, player), devices)) return {};
    return devices;
}

bool FreeDevice(InputManager* manager, int player) noexcept {
    return manager && player >= 0 && player < kPlayers && Write(&DevicesOf(manager, player)->lock, Device::Free);
}

}  // namespace decima
