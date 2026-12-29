#include "decima/strand_hair.h"

#include <windows.h>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr Address kHair = 0x40, kBody = 0x28;     // in what holds it: the hair, and what is drawn of the entity that has it
constexpr Address kEntity = 0x78, kParent = 0x80;  // of that body its entity, and of an entity the one it hangs from
constexpr Address kDrawn = 0x114F8;                // in the hair

}  // namespace

std::optional<Address> StrandHairTable(const void* site) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (!base || reinterpret_cast<Address>(site) != base + 0x22A6480 || !IsPrimaryTable(base + 0x3133F20, base + 0x41F6EA0, 0x11BC0)) return {};
    return base + 0x3133F20;
}

bool LeaveOutStrandHair(void* hair, const void* player, Address table) noexcept {
    const auto at = reinterpret_cast<Address>(hair), his = reinterpret_cast<Address>(player);
    Address found = 0, body = 0, entity = 0, parent = 0;
    if (at < kHair || !his || !table || !ReadMemory(at - kHair, found) || found != table || !ReadMemory(at - kHair + kBody, body) || !body ||
        !ReadMemory(body + kEntity, entity) || !entity) return false;
    if (entity != his && (!ReadMemory(entity + kParent, parent) || parent != his)) return false;
    *reinterpret_cast<volatile std::uint8_t*>(at + kDrawn) = 0;
    return true;
}

}  // namespace decima
