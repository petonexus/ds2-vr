#include "decima/load_order.h"

#include <algorithm>

namespace decima {

bool CarriedLoad::SamePieces(const CarriedLoad& before) const noexcept {
    if (others != before.others || back.units != before.back.units || back.count != before.back.count || back.count > back.ids.size()) return false;
    auto now = back.ids, then = before.back.ids;
    std::sort(now.begin(), now.begin() + back.count);
    std::sort(then.begin(), then.begin() + back.count);
    return std::equal(now.begin(), now.begin() + back.count, then.begin());
}

std::optional<CarriedLoad> ReadCarriedLoad(std::uintptr_t player, const HandTables& tables) noexcept {
    const auto back = ReadSlotPieces(PlayerSlot(player, kBackSlot, tables));
    if (!back) return {};
    CarriedLoad load{*back, {}};
    constexpr std::array kinds{kRightArmSlot, kLeftArmSlot, kRightWaistSlot, kLeftWaistSlot, HandSlotKind(1), HandSlotKind(0)};
    for (std::size_t i = 0; i < kinds.size(); ++i) {
        const auto slot = PlayerSlot(player, kinds[i], tables);
        if (!slot) continue;
        const auto pieces = ReadSlotPieces(slot);
        if (!pieces) return {};
        load.others[i] = *pieces;
    }
    return load;
}

}  // namespace decima
