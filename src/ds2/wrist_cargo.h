#pragma once

#include <algorithm>

#include "core/wrist_orders.h"
#include "decima/cargo_load.h"
#include "decima/hand_cargo.h"

namespace ds2 {

inline core::WristCargo WristCargoFrom(const std::array<std::optional<decima::SlotPieces>, 3>& slots,
                                       const decima::CargoLoad& load) {
    core::WristCargo result{{}, load.weight, load.capacity, load.warning_at};
    for (std::size_t i = 0; i < slots.size(); ++i) {
        if (!slots[i]) continue;
        const auto& here = *slots[i];
        const auto overlap = [&](std::size_t other) {
            if (other == i || !slots[other]) return false;
            return std::any_of(here.ids.begin(), here.ids.begin() + here.count,
                               [&](std::uint64_t id) { return slots[other]->Has(id); });
        };
        // Discard both ends of an inconsistent transfer, keeping independently confirmed sites.
        if (!overlap(0) && !overlap(1) && !overlap(2)) result.pieces[i] = here.count;
    }
    return result;
}

}  // namespace ds2
