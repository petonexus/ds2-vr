#include "loader/vr_graphics.h"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <optional>

#include "decima/graphics_options.h"
#include "loader/gate.h"
#include "loader/secondary_views.h"

namespace ds2vr {
namespace {

std::atomic<void*> load_graphics{}, save_graphics{};
std::uintptr_t graphics_table{};
std::optional<std::array<int, 8>> ultra_graphics;

bool ReadGraphics(void* settings, void* options, std::uint8_t profile) {
    const auto read = reinterpret_cast<decima::LoadGraphicsOptions*>(load_graphics.load());
    const bool loaded = read(settings, options, profile);
    if (profile != decima::kDesktopGraphicsProfile || !settings || !options) return loaded;
    ++graphics_trial.loads;
    std::uintptr_t table{};
    std::memcpy(&table, settings, sizeof table);
    if (table == graphics_table && decima::ApplyGraphicsOff(
            {static_cast<std::byte*>(options), decima::kGraphicsOptionsBytes}, profile, loaded,
            advanced_graphics_requested, ultra_graphics ? &*ultra_graphics : nullptr)) {
        ++graphics_trial.applied;
    }
    return loaded;
}

bool KeepDesktopGraphics(void* settings, const void* options, std::uint8_t profile) {
    if (profile == decima::kDesktopGraphicsProfile) {
        ++graphics_trial.suppressed;
        return true;
    }
    const auto write = reinterpret_cast<decima::SaveGraphicsOptions*>(save_graphics.load());
    return write(settings, options, profile);
}

}  // namespace

bool PrepareGraphics(std::string& why, const std::array<int, 8>* ultra) {
    const Range image = RangeOf(GetModuleHandleW(nullptr));
    auto* base = reinterpret_cast<std::uint8_t*>(image.from);
    if (!base || !image.Has(image.from + decima::kGraphicsServiceTable)) return false;
    const auto sites = decima::LocateGraphicsOptions({base, image.size}, why);
    if (!sites) return false;
    graphics_table = image.from + decima::kGraphicsServiceTable;
    // Capture these values before installing the hooks. Reloads in this process use the same choices.
    if (ultra) ultra_graphics = *ultra;
    // The desktop preferences must stay private even after a reload or a late save at exit.
    return Patch(base + sites->save, reinterpret_cast<void*>(KeepDesktopGraphics), save_graphics, why) &&
           Patch(base + sites->load, reinterpret_cast<void*>(ReadGraphics), load_graphics, why);
}

}  // namespace ds2vr
