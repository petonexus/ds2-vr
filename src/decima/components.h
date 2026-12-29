// The components of an entity, found by their type as the game finds them.
#pragma once

#include <cstdint>

namespace decima {

// The component of that type, or one made from it, by the address of the type's key in the process. Zero without one.
std::uintptr_t MappedComponent(std::uintptr_t entity, std::uintptr_t key) noexcept;

}  // namespace decima
