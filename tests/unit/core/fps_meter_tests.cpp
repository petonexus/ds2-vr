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

void Overlap() {
    using enum core::FpsFrame;
    core::FpsMeter meter;
    meter.Observe(0, 100, Submitted, false);
    for (unsigned i = 1; i <= 180; ++i) {
        const bool fresh = i <= 90 ? i % 9 != 0 : i % 3 != 0;
        meter.Observe(i * 1000 / 90, 100 + i / 3, fresh ? Generated : Submitted, false);
        if (i >= 90 && i < 180)
            Check(meter.reading() == core::FpsReading{30, 80, 90, true}, "80 generated out of 90 sent, not 110");
    }
    Check(meter.reading() == core::FpsReading{30, 60, 90, true}, "same input and output rates with fewer generated frames");
    meter.Observe(2500, 175, Generated, false);
    meter.Observe(2600, 162, Submitted, false);
    Check(!meter.reading().ready, "a rollback above the baseline still invalidates the whole sample");
    meter.Observe(3600, 192, Submitted, false);
    Check(meter.reading() == core::FpsReading{30, 0, 1, true}, "input and output both restart at the rollback");
}

void UpperRight(float aspect) {
    const core::Quat look = core::Multiply({0, .70710678f, 0, .70710678f}, {.25881905f, 0, 0, .96592583f});
    const core::Vec3 at{1, 1.6f, -2}, delta = core::Rotate(look, {.034f, 0, 0});
    const core::EyePair eyes{{core::Multiply(look, {0, .035f, 0, .9993873f}), at - delta},
                             {core::Multiply(look, {0, -.035f, 0, .9993873f}), at + delta}};
    for (const auto f : {core::Frustum{}, core::Frustum{-.95f, .55f, -.78f, .4f}}) {
        const std::array<core::Frustum, 2> fields{{f, {-f.right, -f.left, f.down, f.up}}};
        const auto panel = core::FpsCorner(eyes, fields, aspect);
        Check(panel.width > .3f && std::abs(panel.width / panel.height - aspect) < 1e-5f, "text keeps its aspect and useful size");
        Check(panel.width < .46f, "the counter stays compact at its 1.7 m viewing distance");
        for (unsigned i = 0; i < 2; ++i) {
            const auto& eye = i ? eyes.right : eyes.left;
            for (float x : {-.5f, .5f}) for (float y : {-.5f, .5f}) {
                const auto p = panel.pose.position + core::Rotate(panel.pose.orientation, {panel.width * x, panel.height * y, 0});
                const auto q = core::Rotate(core::Conjugate(eye.orientation), p - eye.position);
                Check(q.z < 0 && q.x / -q.z > .06f && q.y / -q.z > .06f, "the counter clears the aim in both eyes after a turn");
                Check(q.x / -q.z < .55f && q.y / -q.z < .30f, "even a wide view keeps the far corner close to straight ahead");
                Check(q.x / -q.z < .86f * fields[i].right && q.y / -q.z < .86f * fields[i].up,
                      "leave room at both lens edges even on a narrow, canted display");
            }
        }
    }
}

}  // namespace

int main() {
    Count();
    Overlap();
    UpperRight(504.f / 162.f);
    UpperRight(2.4f);
}
