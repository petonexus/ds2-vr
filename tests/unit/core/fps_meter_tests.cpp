// The in-headset counter measures accepted game pairs and fresh Native Framegen images independently.
#include "core/fps_meter.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "FPS meter: %s\n", why);
    std::exit(1);
}

void Count() {
    using enum core::FpsFrame;
    core::FpsMeter meter;
    Check(!meter.reading().ready, "no numbers on the first frame");
    meter.Observe(0, 701, Submitted, false);
    for (unsigned i = 1; i <= 90; ++i) {
        // Each pair can supply several transformed views. A held or failed image is not a fresh generated frame.
        meter.Observe(i * 1000 / 90, 701 + i / 3, i % 5 ? Generated : i == 5 ? Missed : Submitted, false);
        if (i < 90) Check(!meter.reading().ready, "a full interval before the first number");
    }
    Check(meter.reading() == core::FpsReading{30, 72, 89, true, false}, "a missed submission never counts, a repeated one only counts towards OpenXR");
    for (unsigned i = 1; i < 100; ++i) {
        meter.Observe(1000 + i * 10, 731 + i / 2, Submitted, false);
        Check(meter.reading() == core::FpsReading{30, 72, 89, true, false}, "one steady value until the next interval");
    }
    meter.Observe(2100, 786, Submitted, false);
    Check(meter.reading() == core::FpsReading{50, 0, 91, true, false}, "divide by the actual interval after a late update");
    meter.Observe(2150, 787, Submitted, true);
    Check(!meter.reading().ready && meter.reading().external, "forget the old generator and show OFXR as unknown immediately");
    meter.Observe(3150, 827, Generated, true);
    Check(meter.reading() == core::FpsReading{40, 0, 1, true, true}, "an external layer has no measurable generated count");
    meter.Observe(12200, 1400, Submitted, false);
    Check(!meter.reading().ready, "a long interruption starts a new interval");
    meter.Observe(13200, 1400, Submitted, false);
    Check(meter.reading() == core::FpsReading{0, 0, 1, true, false}, "a true zero when the game has stopped");
    meter.Observe(13210, 0, Submitted, false);
    Check(!meter.reading().ready, "a restarted counter cannot underflow");
    meter.Observe(14210, 45, Generated, false);
    Check(meter.reading().ready, "the new session has its own reading");
    meter.Observe(42, 45, Generated, false);
    Check(!meter.reading().ready, "clock discontinuities do not mix sessions");
}

void UpperRight() {
    const core::Quat look = core::Multiply({0, .70710678f, 0, .70710678f}, {.25881905f, 0, 0, .96592583f});
    const core::Vec3 at{1, 1.6f, -2}, delta = core::Rotate(look, {.034f, 0, 0});
    const core::EyePair eyes{{core::Multiply(look, {0, .035f, 0, .9993873f}), at - delta},
                             {core::Multiply(look, {0, -.035f, 0, .9993873f}), at + delta}};
    for (const auto f : {core::Frustum{}, core::Frustum{-.95f, .55f, -.78f, .4f}}) {
        const std::array<core::Frustum, 2> fields{{f, {-f.right, -f.left, f.down, f.up}}};
        const auto panel = core::FpsCorner(eyes, fields, 2.4f);
        Check(panel.width > .3f && std::abs(panel.width / panel.height - 2.4f) < 1e-5f, "text keeps its aspect and useful size");
        for (unsigned i = 0; i < 2; ++i) {
            const auto& eye = i ? eyes.right : eyes.left;
            for (float x : {-.5f, .5f}) for (float y : {-.5f, .5f}) {
                const auto p = panel.pose.position + core::Rotate(panel.pose.orientation, {panel.width * x, panel.height * y, 0});
                const auto q = core::Rotate(core::Conjugate(eye.orientation), p - eye.position);
                Check(q.z < 0 && q.x / -q.z > .06f && q.x / -q.z < fields[i].right && q.y / -q.z > .06f && q.y / -q.z < fields[i].up,
                      "the entire counter stays in the upper right of both eyes after a turn");
            }
        }
    }
}

}  // namespace

int main() {
    Count();
    UpperRight();
}
