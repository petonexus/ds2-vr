// The equipment on the player that is neither cargo nor his backpack: the pod on his chest, the canteen at his hip, the frame on his
// legs and more, 19 at the most. Each is an entity of its own, so none goes with the parts of his body. DS2 1.10.89.0.
#pragma once

#include <cstdint>

#include "decima/signatures.h"

namespace decima {

// Once per frame DSPlayerEquipmentManageComponent asks the mesh of every piece that hangs on him to show or to hide, always under the
// same name. It asks anew each time, so whatever is asked under that name after the pass lasts until the next one.
using WornPass = void(void* equipment, float seconds);
inline constexpr Signature kWornPass{"DSPlayerEquipmentManageComponent pieces shown",
                                     "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 41 54 41 55 41 56 41 57 48 83 EC 40 48 8B 81 78 0B 00 00"};
// Takes a name off the list of those that hide a DSMeshAlphaComponent, or puts it there.
using ShowMesh = void(void* mesh, bool shown, const std::uint32_t* name);
inline constexpr Signature kShowMesh{"DSMeshAlphaComponent shown",
                                     "48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 45 8B 08 49 8B F0 0F B6 EA 48 8B F9 41 81 F9 9F 38 17 65 "
                                     "0F 84 E0 00 00 00 4C 63 51 60 33 C0"};

// The function, and the types of the two components that decide about a piece, as addresses of the process.
struct WornRow {
    ShowMesh* show = nullptr;
    std::uintptr_t mesh = 0, loose = 0;
    explicit operator bool() const { return show && mesh && loose; }
};
WornRow WornRowAt(const void* pass, void* show) noexcept;  // empty when the two are not where this build has them

// One bit for each piece of the row: those that hang on him, and those of them that the game does not draw.
struct RowPieces {
    std::uint32_t on_him = 0, hidden = 0;
};
// After the pass, on its thread. Only the pieces that the pass itself has asked about, or the next one would not give them back.
RowPieces FollowWornRow(const void* equipment, const void* player, const WornRow& row, bool hide) noexcept;

}  // namespace decima
