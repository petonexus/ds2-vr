// A quick glance at 90 Hz. The portable case eases into a turn, then comes back to center.
#pragma once

#include "core/pose.h"
#include <cmath>
#include <vector>

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_look.h"
#endif

inline std::vector<core::Quat> QuickGlance() {
    std::vector<core::Quat> look;
#ifdef DS2VR_WITH_REPLAYS
    for (const auto& at : recorded::kQuickLook) look.push_back(recorded::Head(at));
#else
    constexpr float pi = 3.14159265f;
    for (int i = 0; i < 180; ++i) {
        const auto turn = [](int tick) {
            if (tick < 0 || tick >= 108) return 0.f;
            return .31f * (1.f - std::cos(2.f * pi * static_cast<float>(tick) / 108.f));
        };
        const float yaw = turn(i - 32);
        look.push_back({0, std::sin(yaw), 0, std::cos(yaw)});
    }
#endif
    return look;
}
