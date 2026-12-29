// Generate a closed-fist motion from its starting point, duration and target in tracking space.
#pragma once

#include "thrown_punch.h"

#include <algorithm>
#include <cmath>

namespace {

// The way of a fist, as the headset gives it: up from the side to the chest, a rest, the blow, and home again.
inline RecordedPunch Blow(std::size_t side, int form, core::Vec3 to, int took, int dwell_ms = 0) {
    const float out = side ? 1.f : -1.f;
    const core::Vec3 guard{.16f * out, -.26f, -.25f}, rest{-.16f * out, -.26f, -.25f};
    const core::Vec3 from = form == 2 ? core::Vec3{.20f * out, -.56f, -.20f} : guard;
    core::Vec3 bend = (from + to) * .5f;  // a curve through here
    if (form == 1) bend = bend + core::Vec3{.24f * out, 0, -.02f};
    if (form == 2) bend = {to.x + .03f * out, from.y - .04f, to.z * .8f};
    const auto smooth = [](float u) { return u * u * u * (10 + u * (6 * u - 15)); };
    RecordedPunch punch{side, RecordedPunch::Missed, 700, {}};
    for (int i = 0; i * 1000 / 90 < 1500; ++i) {
        const int ms = i * 1000 / 90;
        const auto t = static_cast<float>(ms);
        core::Vec3 fist = guard;
        if (t < 700) fist = guard + (from - guard) * smooth(std::clamp((t - 100) / 450, 0.f, 1.f));
        else {
            const float u = t < 700 + took ? smooth((t - 700) / took) : 1 - smooth(std::clamp((t - 700 - took - dwell_ms) / 280, 0.f, 1.f));
            fist = from * ((1 - u) * (1 - u)) + bend * (2 * u * (1 - u)) + to * (u * u);
        }
        const auto mm = [](float m) { return static_cast<short>(std::lround(m * 1000)); };
        const auto &l = side ? rest : fist, &r = side ? fist : rest;
        punch.poses.push_back({static_cast<short>(ms), 0, 0, 0, 0, 0, mm(l.x), mm(l.y), mm(l.z), mm(r.x), mm(r.y), mm(r.z), 1, 1});
    }
    return punch;
}

// Public runs exercise both hands, different reach distances and different speeds.
inline const auto& PracticePunches() {
#ifdef DS2VR_WITH_REPLAYS
    return kRecordedPunches;
#else
    static const auto samples = [] {
        std::vector<RecordedPunch> result;
        for (const std::size_t side : {0u, 1u})
            for (const int ms : {145, 180, 210})
                for (const float reach : {.70f, .81f})
                    for (const int dwell_ms : {0, 50})  // immediate recoil and a short pause on contact
                        result.push_back(Blow(side, 0, {side ? .12f : -.12f, -.24f, -reach}, ms, dwell_ms));
        return result;
    }();
    return samples;
#endif
}

}  // namespace
