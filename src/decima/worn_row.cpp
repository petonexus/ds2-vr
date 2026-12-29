#include "decima/worn_row.h"

#include <algorithm>

#include "decima/components.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr Address kPassAt = 0xF6E580, kShowAt = 0x1CC7E30, kMeshType = 0x4487B70, kLooseType = 0x421C9D0;
constexpr std::uint32_t kPassName = 0x2C3E768D;  // at 0x2E0A650
constexpr int kPieces = 19, kOnFirst = 6;        // the seventh piece may hang from the first, and the first from him
constexpr std::size_t kHandles = 0x58, kStride = 0x20, kInEntity = 0x20, kWearer = 0xB78;
constexpr std::size_t kParent = 0x80, kLooseBody = 0x50, kNames = 0x60;

Address Pointer(Address at) noexcept {
    Address value = 0;
    return at && ReadMemory(at, value) ? value : 0;
}

bool Hidden(Address mesh) noexcept {
    std::int32_t count = 0;
    if (!ReadMemory(mesh + kNames, count)) return false;
    const auto names = Pointer(mesh + kNames + 8);
    for (int i = 0; names && i < std::min(count, 64); ++i)
        if (std::uint32_t name = 0; ReadMemory(names + i * sizeof name, name) && name == kPassName) return true;
    return false;
}

}  // namespace

WornRow WornRowAt(const void* pass, void* show) noexcept {
    const auto at = reinterpret_cast<Address>(pass);
    if (at <= kPassAt || reinterpret_cast<Address>(show) != at - kPassAt + kShowAt) return {};
    return {reinterpret_cast<ShowMesh*>(show), at - kPassAt + kMeshType, at - kPassAt + kLooseType};
}

RowPieces FollowWornRow(const void* equipment, const void* player, const WornRow& row, bool hide) noexcept {
    const auto at = reinterpret_cast<Address>(equipment), wearer = reinterpret_cast<Address>(player);
    RowPieces pieces;
    if (!row || !wearer || Pointer(at + kWearer) != wearer) return pieces;
    Address first = 0;
    for (int i = 0; i < kPieces; ++i) {
        const auto handle = Pointer(at + kHandles + i * kStride);
        const auto entity = handle > kInEntity ? handle - kInEntity : 0;
        if (i == 0) first = entity;
        const auto parent = Pointer(entity ? entity + kParent : 0);
        if (!parent || (parent != wearer && (i != kOnFirst || parent != first))) continue;
        // The pass leaves out a piece with a body of its own, which has come off him.
        const auto loose = MappedComponent(entity, row.loose);
        if (loose && Pointer(loose + kLooseBody)) continue;
        const auto mesh = MappedComponent(entity, row.mesh);
        if (!mesh) continue;
        if (hide) row.show(reinterpret_cast<void*>(mesh), false, &kPassName);
        pieces.on_him |= 1u << i;
        if (Hidden(mesh)) pieces.hidden |= 1u << i;
    }
    return pieces;
}

}  // namespace decima
