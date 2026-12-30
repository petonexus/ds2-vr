// Dev trial only. Synthetic fixed planes in metres, no game query and no changes to a controller.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <optional>

#include "core/palm_contact.h"

namespace {
using core::Vec3;
using core::Length;
using core::PalmContact;
using core::PalmPlane;
constexpr float radius = PalmContact::kRadius;
constexpr PalmPlane Wall(std::uint64_t now) { return {{}, {0, 0, 1}, 1, now}; }

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "palm contact: %s\n", why);
    std::exit(1);
}

void PassThrough() {
    const Vec3 from{0, 0, .08f}, to{.06f, 0, -.07f};
    Check(from.z > radius && to.z < -radius, "neither endpoint overlaps the thin wall");
    PalmContact palm;
    palm.Follow(100, 1, from, true, Wall(100));
    const auto touch = palm.Follow(133, 1, to, true, Wall(133));
    const auto drawn = to + touch.offset;
    Check(std::abs(drawn.z - radius) < .0001f, "the swept palm stops one radius above the wall");
    Check(touch.hit && Length(*touch.hit - Vec3{.016f, 0, 0}) < .0001f, "the hit occurs partway through the segment");
    Check(touch.entered.Any() && core::StrongerTick(touch.entered, core::kPutDown) == core::kPutDown, "one low-priority entry cue");
    Check(drawn.x == to.x && to.z == -.07f, "tangential travel and the actual hand are unchanged");
    for (int i = 1; i <= 20; ++i) {
        const Vec3 slide{to.x + float(i) * .05f, 0, -.03f};
        const auto now = 133 + i * 16;
        const auto next = palm.Follow(now, 1, slide, true, Wall(now));
        Check(next.hit && !next.entered.Any() && Length(slide + next.offset - Vec3{slide.x, 0, radius}) < .0001f,
              "slide a metre without losing contact or buzzing again");
    }
    const Vec3 back{1.06f, 0, .09f};
    Check(!palm.Follow(470, 1, back, true, Wall(470)).hit, "immediate withdrawal");
    Check(palm.Follow(490, 1, Vec3{back.x, 0, .01f}, true, Wall(490)).entered.Any(), "the next approach can give a fresh cue");
    PalmContact arriving;
    arriving.Follow(100, 1, from, true, {});
    Check(arriving.Follow(133, 1, to, true, Wall(133)).entered.Any(), "a surface first found by the sweep still gives a cue");
    PalmContact changed;
    changed.Follow(100, 1, from, true, Wall(100));
    changed.Follow(120, 1, from, true, Wall(1));
    Check(!changed.Follow(133, 1, to, true, Wall(133)).hit, "a rejected old query breaks the sweep");
}

void Approaches() {
    for (unsigned i = 0; i < 20; ++i) {
        PalmContact palm, air;
        const Vec3 point{float(i) * .2f, -.4f, -1};
        const Vec3 n{i % 2 ? -.6f : .6f, .8f, 0};
        int ticks = 0;
        for (unsigned step = 0; step <= 10; ++step) {
            const unsigned now = step * 33;
            const float distance = .125f - .012f * float(step);
            const auto desired = point + n * distance;
            const auto clear = air.Follow(now, 1, desired, true, {});
            Check(!clear.hit && !clear.entered.Any() && Length(clear.offset) == 0, "no contact in empty space");
            const auto drawn = palm.Follow(now, 1, desired, true, PalmPlane{point, n, 1, now});
            ticks += drawn.entered.Any();
            const float shown = core::Dot(desired + drawn.offset - point, n);
            Check(std::abs(shown - std::max(distance, radius)) < .0001f, "stop against a tilted fixed face on either side");
        }
        Check(ticks == 1, "one contact per approach");
    }
}

void Interruptions() {
    for (int loss = 0; loss < 10; ++loss) {
        PalmContact palm;
        const Vec3 front{0, 0, .11f}, far{0, 0, -.05f};
        palm.Follow(100, 1, front, true, Wall(100));
        Check(palm.Follow(110, 1, far, true, Wall(110)).hit.has_value(), "begin in contact");
        auto wall = Wall(120);
        std::optional<Vec3> hand = far;
        std::uint64_t space = 1, now = 120;
        bool free = true;
        switch (loss) {
        case 0: free = false; break;  // cargo, a weapon, ladder, watch, strap or vehicle
        case 1: hand.reset(); break;
        case 2: wall.space = 2; break;
        case 3: space = wall.space = 2; break;
        case 4: wall.sampled = 30; break;
        case 5: wall.sampled = 121; break;
        case 6: wall.outward = {}; break;
        case 7: hand->x = std::numeric_limits<float>::quiet_NaN(); break;
        case 8: now = wall.sampled = 99; break;
        case 9: now = wall.sampled = 250; break;
        }
        const auto lost = palm.Follow(now, space, hand, free, wall);
        Check(!lost.hit && Length(lost.offset) == 0 && !lost.entered.Any(), "inactive hands and invalid samples never retain a correction");
        Check(!palm.Follow(270, 1, far, true, Wall(270)).hit, "tracking on the far side cannot pull the hand through a wall");
    }
    PalmContact overlap;
    const auto local = overlap.Follow(100, 1, Vec3{0, 0, .01f}, true, Wall(100));
    Check(local.hit && !local.entered.Any() && std::abs(local.offset.z - .03f) < .0001f, "resting near the surface needs no path or cue");
    Check(!overlap.Follow(110, 1, Vec3{1, 0, -.01f}, true, Wall(110)).hit, "a teleport cannot sweep the old hand");
}

void BeyondReach() {
    PalmContact palm;
    palm.Follow(100, 1, Vec3{0, 0, .08f}, true, Wall(100));
    palm.Follow(110, 1, Vec3{0, 0, -.04f}, true, Wall(110));
    float last = PalmContact::kLimit;
    for (unsigned now = 120; now <= 200; now += 10) {
        const auto free = palm.Follow(now, 1, Vec3{0, 0, -.18f}, true, Wall(now));
        const float gap = Length(free.offset);
        Check(!free.hit && !free.entered.Any() && gap <= last && gap <= PalmContact::kLimit, "yield instead of pinning the glove");
        if (now == 160) Check(gap > .03f && gap < .05f, "a gradual release");
        last = gap;
    }
    Check(last < .0001f, "the glove returns to tracking");
}
}  // namespace

int main() {
    PassThrough();
    Approaches();
    Interruptions();
    BeyondReach();
    std::puts("palm contact: 20 fixed face approaches, 20 empty paths, thin crossing, 1 m slide, release and 10 interruptions passed");
}
