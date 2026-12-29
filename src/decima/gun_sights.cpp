#include "decima/gun_sights.h"

#include <algorithm>
#include <array>
#include <optional>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kBehaviorOwner = 0x50, kModel = 0xD8, kModelResource = 0x30, kParts = 0x58;
constexpr std::size_t kPartStride = 0x30, kPartShown = 0x2C, kNameCount = 0x88, kNames = 0x90;
constexpr std::int32_t kMostParts = 64;  // the player's guns have up to 25

// CRC-32C of the part's name without its top bit, as the model's own resource lists them.
constexpr std::array<std::uint32_t, 10> kOptics{
    0x5C0F1F69,  // MESH_LampSight, the lit mark in the glass
    0x68EC086B,  // MESH_LampSightAPV
    0x4E6CDF65,  // MESH_RDlampSight
    0x5364765A,  // MESH_Optics
    0x65410819,  // MESH_OpticsAPV
    0x72B39FAD,  // MESH_Lv1Optics
    0x09C25D7C,  // MESH_LvUpOptics
    0x5FB50E81,  // MESH_Scope1
    0x4CE5FD75,  // MESH_Scope2
    0x719F319A,  // the body of the light machine gun's optic, whose name is not known
};

Address Pointer(Address at) noexcept {
    Address value = 0;
    return ReadMemory(at, value) ? value : 0;
}

// Which parts of the gun are optics, a bit each, and where the parts are.
struct Optics {
    Address parts = 0;
    std::uint64_t which = 0;
};
std::optional<Optics> Find(const Gun& gun, const MagazineTables& tables) noexcept {
    if (!tables.calls.part || Pointer(gun.weapon) != tables.ammo.weapon) return {};
    const auto model = Pointer(gun.weapon + kModel);
    const auto resource = model ? Pointer(model + kModelResource) : 0;
    const auto parts = model ? Pointer(model + kParts) : 0;
    const auto names = resource ? Pointer(resource + kNames) : 0;
    std::int32_t count = 0;
    if (!parts || !names || !ReadMemory(resource + kNameCount, count) || count <= 0 || count > kMostParts) return {};
    std::array<std::uint32_t, kMostParts> name{};
    if (!ReadMemory(names, name.data(), static_cast<std::size_t>(count) * sizeof(std::uint32_t))) return {};
    Optics optics{parts};
    for (std::int32_t i = 0; i < count; ++i)
        if (std::ranges::find(kOptics, name[i]) != kOptics.end()) optics.which |= std::uint64_t{1} << i;
    return optics;
}

// Asks the game for those of these parts that are not so yet, and says which they were.
std::uint64_t Turn(const Gun& gun, const Optics& optics, bool visible, const MagazineTables& tables) noexcept {
    std::uint64_t turned = 0;
    for (std::int32_t i = 0; i < kMostParts; ++i) {
        std::uint8_t shown = 0;
        if (!(optics.which >> i & 1) || !ReadMemory(optics.parts + i * kPartStride + kPartShown, shown) || (shown != 0) == visible) continue;
        tables.calls.part(reinterpret_cast<void*>(gun.weapon), i, visible);
        turned |= std::uint64_t{1} << i;
    }
    return turned;
}

}  // namespace

std::uint64_t HideOptics(const void* behaviour, const Gun& gun, const MagazineTables& tables) noexcept {
    const auto behavior = reinterpret_cast<Address>(behaviour);
    if (!behavior || Pointer(behavior + kBehaviorOwner) != gun.weapon) return 0;
    const auto optics = Find(gun, tables);
    return optics ? Turn(gun, *optics, false, tables) : 0;
}

bool ShowOptics(const Gun& gun, std::uint64_t parts, const MagazineTables& tables) noexcept {
    auto optics = Find(gun, tables);
    if (!optics) return false;
    optics->which &= parts;
    Turn(gun, *optics, true, tables);
    return true;
}

}  // namespace decima
