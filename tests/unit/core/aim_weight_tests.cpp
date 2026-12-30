// A small shake can decay, but a deliberate turn or a new source must arrive on the same sample.
#include "core/aim_weight.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "aim weight: %s\n", why);
    std::exit(1);
}

constexpr float half_degree = std::numbers::pi_v<float> / 360.f;

core::Quat Turn(float degrees) {
    const auto a = degrees * half_degree;
    return {0, 0, std::sin(a), std::cos(a)};
}

float Apart(core::Quat a, core::Quat b = {}) {
    const auto d = core::Multiply(core::Conjugate(a), b);
    return std::atan2(core::Length({d.x, d.y, d.z}), std::abs(d.w)) / half_degree;
}

void Shake(unsigned ms) {
    core::AimWeight aim;
    double raw = 0, seen = 0;
    for (unsigned t = 0; t <= 2000; t += ms) {
        const auto degrees = .12f * std::sin(2 * std::numbers::pi_v<float> * 9 * static_cast<float>(t) / 1000);
        const auto q = aim.Follow(Turn(degrees), t, false);
        if (t < 200) continue;
        raw += degrees * degrees;
        seen += Apart(q) * Apart(q);
    }
    const auto ratio = std::sqrt(seen / raw);
    Check(ratio > .3 && ratio < .7, "attenuate fine motion while preserving input");
    const auto target = Turn(40);
    Check(Apart(aim.Follow(target, 2000 + ms, false), target) < .0001f, "a deliberate change reaches its new angle immediately");
    float prior = 1;
    for (unsigned t = 2; t * ms <= 400; ++t) {
        const auto gap = Apart(aim.Follow(Turn(40.1f), 2000 + t * ms, false), Turn(40.1f));
        Check(gap <= prior + .00001f, "a fine adjustment converges without overshoot");
        prior = gap;
    }
    Check(prior < .0001f, "no permanent angular offset or dead zone");
}

// A constant turn near the cutoff used to alternate between a damped step and a direct one.
void Tracking() {
    for (const bool supported : {false, true}) for (const unsigned ms : {7u, 8u, 10u, 11u, 14u, 22u, 33u}) {
        for (const float rate : {35.f, 40.f, 45.f, 50.f}) {
            const float step = rate * static_cast<float>(ms) / 1000;
            core::AimWeight aim;
            auto previous = aim.Follow({}, 0, supported);
            for (unsigned i = 1; i <= 60; ++i) {
                const auto target = Turn(step * static_cast<float>(i));
                const auto next = aim.Follow(target, i * ms, supported);
                if (i * ms >= 150)
                    Check(std::abs(Apart(next, previous) - step) < .001f, "tracking a steady turn must not add a tremor");
                previous = next;
            }
        }
    }
}

void Transitions() {
    core::AimWeight aim;
    const auto q = Turn(.15f);
    const auto direct = [&](float degrees, unsigned now, bool supported) {
        const auto target = Turn(degrees);
        Check(Apart(aim.Follow(target, now, supported), target) < .00001f, "fresh reference never mixes with prior input");
    };
    direct(0, 0, false);
    const auto small = aim.Follow(q, 10, false);
    Check(Apart(small, q) > .05f && Apart(small) > .01f, "small steps have no initial delay");
    Check(Apart(aim.Follow(q, 10, false), small) < .00001f, "one sample cannot advance twice");
    direct(.2f, 20, true);
    direct(.3f, 30, false);
    direct(.4f, 110, false);
    direct(.5f, 80, false);
    aim.Reset();
    direct(.6f, 90, false);
    const auto flipped = Turn(360.7f);
    const auto fine = aim.Follow(flipped, 100, false);
    Check(Apart(fine, flipped) > .01f && Apart(fine, flipped) < .1f, "a quaternion sign change is a short turn");
    aim.Follow({0, 0, 0, 0}, 110, false);
    direct(.8f, 120, false);
    aim.Follow({0, 0, std::numeric_limits<float>::quiet_NaN(), 1}, 130, false);
    direct(.9f, 140, false);
    direct(1.4f, 147, false);
    direct(179.8f, 157, false);
    const auto wrap = aim.Follow(Turn(-179.99f), 167, false);
    Check(Apart(wrap, Turn(180)) < .2f, "cross the angle wrap by the short side");
}

}  // namespace

int main() {
    for (const auto ms : {7u, 8u, 11u, 14u, 17u, 22u, 28u, 33u}) Shake(ms);
    Tracking();
    Transitions();
}
