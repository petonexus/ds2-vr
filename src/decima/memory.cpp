#include "decima/memory.h"

#include <windows.h>

#include <array>
#include <cstring>

#include "decima/record.h"

namespace decima {

bool ReadMemory(std::uintptr_t address, void* out, std::size_t size) noexcept {
    SIZE_T copied = 0;
    return address && size <= UINTPTR_MAX - address &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), out, size, &copied) &&
           copied == size;
}

bool IsPrimaryTable(std::uintptr_t table, std::uintptr_t record, unsigned size) noexcept {
    std::uintptr_t method = 0;
    std::array<std::uint8_t, 8> code{};
    std::uint8_t kind = 0;
    std::uint32_t actual_size = 0;
    if (!ReadMemory(table, method) || !ReadMemory(method, code) || code[0] != 0x48 || code[1] != 0x8D || code[2] != 0x05 ||
        code[7] != 0xC3 || !ReadMemory(record + offsetof(Record, kind), kind) || kind != 4 ||
        !ReadMemory(record + offsetof(Record, size), actual_size) || actual_size != size) return false;
    std::int32_t displacement;
    std::memcpy(&displacement, code.data() + 3, sizeof displacement);
    return method + 7 + static_cast<std::uintptr_t>(displacement) == record;
}

}  // namespace decima
