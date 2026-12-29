#pragma once

#include <cstdint>
#include <optional>

namespace decima {

struct ZiplineTables {
    std::uintptr_t controller, plugin;
};

struct ZiplineChoice {
    bool active = false;
    unsigned state = 0, count = 0;
    bool source = false, target = false, listed = false, gate = false;
    unsigned selected = 0;  // one-based position in the native list
    std::uint64_t target_id = 0;
};

// On-demand observation of the local selection plugin. Neither a list nor a highlighted target proves travel.
std::optional<ZiplineTables> ResolveZiplineTables() noexcept;
std::optional<ZiplineChoice> ReadZipline(std::uintptr_t player, const ZiplineTables& tables) noexcept;

}  // namespace decima
