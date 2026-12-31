// Changing finger input on a repeated or older display timestamp must not arm a new gesture.
// The game tick advances on every call. A repeated game tick with a fresh pose is a separate case.
#include "core/punch_motion.h"
#include "core/reload_motion.h"

#include <cstdio>

namespace {

bool Punch(std::uint64_t open_at) {
    core::PunchMotion gesture;
    core::GripSample hands{100};
    hands.grips[0] = core::Pose{{}, {-.20f, -.45f, -.12f}};
    hands.grips[1] = core::Pose{{}, {.22f, -.28f, -.16f}};
    const auto sample = [&](std::uint64_t located, float grip) {
        hands.time += 20;
        hands.curls[1].grip = grip;
        return gesture.Press(located, {}, hands);
    };
    sample(1000, 1);
    sample(open_at, 0);
    for (int i = 0; i < 6; ++i) sample(1040 + 20 * i, 1);
    for (int i = 1; i <= 6; ++i) {
        hands.grips[1]->position.z = -.16f - .05f * i;
        if (sample(1140 + 20 * i, 1)) return true;
    }
    return false;
}

bool Reload(std::uint64_t open_at) {
    core::ReloadMotion gesture;
    core::GripSample hands{100};
    hands.curls[0].index = 1;
    hands.grips[0] = core::Pose{{}, {-.24f, -.68f, -.10f}};
    hands.grips[1] = core::Pose{{}, {.10f, -.20f, -.42f}};
    const auto sample = [&](std::uint64_t located, float grip) {
        hands.time += 20;
        hands.curls[0].grip = grip;
        return gesture.Press(located, {43, false}, {}, hands, true);
    };
    sample(1000, 1);
    sample(open_at, 0);
    sample(1040, 1);
    for (int i = 1; i <= 14; ++i) {
        const float f = i / 14.f;
        hands.grips[0]->position = {-.24f + .28f * f, -.68f + .32f * f, -.10f - .32f * f};
        sample(1040 + 20 * i, 1);
    }
    return sample(1340, 0);
}

}  // namespace

int main() {
    int failures = 0;
    for (const unsigned open_at : {1020u, 1000u, 980u}) {
        const bool fresh = open_at > 1000;
        // A fist needs no opening before it strikes, so an old or repeated opening changes nothing for it.
        const bool punch = Punch(open_at), reload = Reload(open_at);
        if (!punch || reload != fresh) {
            std::fprintf(stderr, "open at %u after 1000, expected %d, punch=%d reload=%d\n", open_at, fresh, punch, reload);
            ++failures;
        }
    }
    return failures ? 1 : 0;
}
