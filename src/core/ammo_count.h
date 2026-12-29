#pragma once

#include <cstdint>
#include <optional>

namespace core {

// What the gun in the hand still has: in its magazine, and beside it. No reserve when the gun does not use one up.
struct AmmoCount {
    std::uint32_t loaded = 0, capacity = 0;
    std::optional<std::uint32_t> reserve{};
    bool Low() const { return loaded <= capacity / 4; }  // near the end: a quarter of the magazine, or nothing
    bool operator==(const AmmoCount&) const = default;
};

}  // namespace core
