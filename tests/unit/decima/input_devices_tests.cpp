#include "decima/input_devices.h"

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

using decima::Device;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", what);
    std::exit(1);
}

void Lock(decima::InputManager*, int, Device) {}
void Other(decima::InputManager*, int, Device) {}

// The manager as far as it is known: a table, and the devices of its players.
struct alignas(8) Manager {
    std::array<std::byte, decima::kPlayerDevices + decima::kPlayers * decima::kPlayerDevicesApart> bytes{};
    std::array<void*, decima::kLockDeviceSlot / sizeof(void*) + 1> table{};

    explicit Manager(void* lock) {
        table[decima::kLockDeviceSlot / sizeof(void*)] = lock;
        void* first = table.data();
        std::memcpy(bytes.data(), &first, sizeof first);
    }
    decima::InputManager* get() { return reinterpret_cast<decima::InputManager*>(bytes.data()); }
    void Put(std::size_t at, std::int32_t value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
    std::int32_t At(std::size_t at) const {
        std::int32_t value;
        std::memcpy(&value, bytes.data() + at, sizeof value);
        return value;
    }
};

decima::InputManager* g_global = nullptr;

void TestSlot() {
    // mov rcx, [rip + displacement], with the displacement counted from the end of the instruction.
    alignas(8) static std::array<unsigned char, 7> load{0x48, 0x8B, 0x0D};
    const auto displacement = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(&g_global) -
                                                        reinterpret_cast<std::intptr_t>(load.data() + load.size()));
    std::memcpy(load.data() + 3, &displacement, sizeof displacement);
    Check(decima::InputManagerSlot(load.data()) == &g_global, "the load names the game's global");
    Check(decima::InputManagerSlot(nullptr) == nullptr, "without the load there is no global");
}

void TestManager() {
    Manager manager(reinterpret_cast<void*>(&Lock)), stranger(reinterpret_cast<void*>(&Other));
    decima::InputManager* slot = nullptr;
    Check(!decima::ReadInputManager(&slot, &Lock), "before the game makes its manager there is none");
    slot = manager.get();
    Check(decima::ReadInputManager(&slot, &Lock) == manager.get(), "the manager is the one whose table locks devices");
    slot = stranger.get();
    Check(!decima::ReadInputManager(&slot, &Lock), "another object in the global is left alone");
    Check(!decima::ReadInputManager(nullptr, &Lock) && !decima::ReadInputManager(&slot, nullptr), "nothing found, nothing read");
}

void TestDevices() {
    Manager manager(reinterpret_cast<void*>(&Lock));
    const auto second = decima::kPlayerDevices + decima::kPlayerDevicesApart;
    manager.Put(second, 1);
    manager.Put(second + 4, 2);
    const auto devices = decima::ReadDevices(manager.get(), 1);
    Check(devices && devices->last == Device::Keyboard && devices->lock == Device::Gamepad, "each player has its own devices");
    Check(!decima::ReadDevices(manager.get(), decima::kPlayers) && !decima::ReadDevices(manager.get(), -1) &&
              !decima::ReadDevices(nullptr, 0), "a player the manager does not have has none");
    Check(decima::FreeDevice(manager.get(), 1) && manager.At(second + 4) == 0 && manager.At(second) == 1,
          "freeing a player changes the lock alone");
    Check(!decima::FreeDevice(manager.get(), decima::kPlayers), "and never writes past the players");
}

// The bytes that find the game's own lock also hold where it writes, so a game that moves them is not written to.
void TestSignatureHoldsTheLayout() {
    const auto spelled = [](std::size_t offset) {
        char text[16];
        std::snprintf(text, sizeof text, "%02X %02X 00 00", static_cast<unsigned>(offset & 0xFF), static_cast<unsigned>(offset >> 8));
        return std::string(text);
    };
    const std::string pattern(decima::kLockDevice.pattern);
    Check(pattern.find(spelled(decima::kPlayerDevices + offsetof(decima::PlayerDevices, lock))) != std::string::npos &&
              pattern.find(spelled(decima::kPlayerDevices + offsetof(decima::PlayerDevices, last))) != std::string::npos,
          "the lock and the last device are where the game's own code writes them");
    Check(pattern.find("8D 0C 80") != std::string::npos && pattern.find("89 A4") != std::string::npos &&
              decima::kPlayerDevicesApart == 5 * 4, "players are five words apart");
}

}  // namespace

int main() {
    TestSlot();
    TestManager();
    TestDevices();
    TestSignatureHoldsTheLayout();
    return 0;
}
