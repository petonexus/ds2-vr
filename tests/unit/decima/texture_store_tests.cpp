// The cap of the game's textures goes down while the mod wants the room and comes back as the game had it.
#include "decima/texture_store.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "texture_store: %s\n", why);
    std::exit(1);
}

using namespace decima::store;
constexpr std::uint64_t kOurs = 4500 * kMegabyte;

struct Device {
    std::vector<std::byte> bytes = std::vector<std::byte>(0x84A5B0 + 8);
    std::uintptr_t pointer = reinterpret_cast<std::uintptr_t>(bytes.data());

    Device(std::uint64_t textures, std::uint64_t meshes = 3000 * kMegabyte, std::uint8_t capped = 1) {
        Set(0x8D8, capped), Set(0x8E0, meshes), Set(0x8E8, textures);
        const std::uint64_t kept = 3545 * kMegabyte;
        std::memcpy(bytes.data() + 0x84A5B0, &kept, sizeof kept);
    }
    void Set(std::size_t field, auto value) { std::memcpy(bytes.data() + 0xEA488 + field, &value, sizeof value); }
    std::uint64_t Textures() const {
        std::uint64_t value;
        std::memcpy(&value, bytes.data() + 0xEA488 + 0x8E8, sizeof value);
        return value;
    }
    std::uintptr_t Global() const { return reinterpret_cast<std::uintptr_t>(&pointer); }
};

void Places() {
    unsigned char code[64]{0x48, 0x8B, 0x2D};
    const std::int32_t away = 40;
    std::memcpy(code + 3, &away, 4);
    Check(DeviceOf(code) == reinterpret_cast<std::uintptr_t>(code) + 47, "the device is after the load");
    Check(!DeviceOf(nullptr), "no code, no device");
}

void Holding() {
    Device device(kVeryHigh);
    Check(Hold(device.Global(), kOurs, true) == kOurs && device.Textures() == kOurs, "it goes down");
    Check(Hold(device.Global(), kOurs, true) == kOurs && device.Textures() == kOurs, "and stays");
    device.Set(0x8E8, kVeryHigh);
    Check(Hold(device.Global(), kOurs, true) == kOurs && device.Textures() == kOurs, "also after the game applied its options again");
    const auto store = Read(device.Global(), kOurs);
    Check(store && store->most == kOurs && store->kept == 3545 * kMegabyte, "what is kept is read beside it");
    Check(Hold(device.Global(), kOurs, false) == kVeryHigh && device.Textures() == kVeryHigh, "and comes back");
}

void LeftAlone() {
    for (const auto own : {2000ull, 2400ull, 3400ull}) {
        Device device(own * kMegabyte);
        Check(Hold(device.Global(), kOurs, true) == own * kMegabyte && device.Textures() == own * kMegabyte, "a lower quality keeps its own cap");
    }
    Device high(3400 * kMegabyte), very(kVeryHigh);
    Check(Hold(high.Global(), 3400 * kMegabyte, false) && high.Textures() == 3400 * kMegabyte, "a number of the game's own is never taken for the mod's");
    Check(Hold(very.Global(), 3400 * kMegabyte, true) && very.Textures() == kVeryHigh, "and never written");
    Device strange(5000 * kMegabyte), meshes(kVeryHigh, 1234), off(kVeryHigh, 3000 * kMegabyte, 0);
    Check(!Hold(strange.Global(), kOurs, true) && strange.Textures() == 5000 * kMegabyte, "a number that is not the game's is left alone");
    Check(!Hold(meshes.Global(), kOurs, true) && meshes.Textures() == kVeryHigh, "so is a place whose neighbour is strange");
    Check(!Hold(off.Global(), kOurs, true) && off.Textures() == kVeryHigh, "and caps that do not count");
    const std::uintptr_t none = 0, gone = 0x10;
    Check(!Hold(reinterpret_cast<std::uintptr_t>(&none), kOurs, true) && !Hold(reinterpret_cast<std::uintptr_t>(&gone), kOurs, true) && !Hold(0, kOurs, true), "nothing without a device");
}

}  // namespace

int main() {
    Places();
    Holding();
    LeftAlone();
    std::puts("texture_store: all passed");
}
