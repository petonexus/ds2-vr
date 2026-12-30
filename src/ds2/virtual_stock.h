// Dev trial only. Never writes controller poses or a native button.
#pragma once

#include <algorithm>
#include <cstdint>

#include "core/menu_switch.h"
#include "core/pose.h"

namespace ds2 {

inline core::MenuSwitch virtual_stock{false};

// Only the two assault rifle models in gun_holds.h. The rear pad is an estimate, 27 cm
// behind the shooting grip and 4 cm above it. Both inputs are in the neutral headset frame.
inline float StockContact(std::uint16_t id, const core::Pose& right, core::Vec3 shoulder) {
    if (id < 10 || id > 23) return 0;
    const auto pad = right.position + core::Rotate(right.orientation, {0, .27f, -.04f});
    const float distance = core::Length(pad - shoulder);
    constexpr float close = .06f, away = .18f;
    if (!(distance < away)) return 0;
    const float t = std::min(1.f, (away - distance) / (away - close));
    return t * t * (3 - 2 * t);
}

}  // namespace ds2
