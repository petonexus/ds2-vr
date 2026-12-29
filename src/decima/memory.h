// Careful reads of the game's own memory, which may go away at any moment.
#pragma once

#include <cstddef>
#include <cstdint>

namespace decima {

bool ReadMemory(std::uintptr_t address, void* out, std::size_t size) noexcept;
bool ReadMemory(std::uintptr_t address, auto& value) noexcept { return ReadMemory(address, &value, sizeof value); }

// Whether this is the primary table of a type: its first method returns the type's own record. Nothing is called.
bool IsPrimaryTable(std::uintptr_t table, std::uintptr_t record, unsigned size) noexcept;

}  // namespace decima
