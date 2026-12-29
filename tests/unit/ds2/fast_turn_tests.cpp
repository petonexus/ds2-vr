// The sides that a fast turn of the head opens, and what the calm picture pays for them.
#include "ds2/fast_turn.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "fast turn: %s\n", why);
    std::exit(1);
}

constexpr float kRad = .01745329252f;
constexpr std::int64_t kPair = 33'333'333;

core::Quat Look(float yaw, float pitch = 0) {
    const auto about = [](core::Vec3 axis, float degrees) {
        const float s = std::sin(degrees * kRad / 2);
        return core::Quat{axis.x * s, axis.y * s, axis.z * s, std::cos(degrees * kRad / 2)};
    };
    return core::Multiply(about({0, 1, 0}, yaw), about({1, 0, 0}, pitch));
}

const ds2::EyeLens kBase{{core::FrustumFromAngles(-54 * kRad, 40 * kRad, -55 * kRad, 44 * kRad),
                          core::FrustumFromAngles(-40 * kRad, 54 * kRad, -55 * kRad, 44 * kRad)}, .0588f};

// Degrees past the outer edge of the headset's own field.
float More(const ds2::EyeLens& lens) { return std::atan(-lens.fields[0].left) / kRad - 54; }

struct Run {
    ds2::FastTurn turn;
    std::int64_t time = 1'000'000'000;
    ds2::EyeLens lens = kBase;
    float widest_step = 0;  // the largest change of the scale between two pairs, past the 15% that TurnLens has open by then
    float Next(core::Quat look, bool on = true) {
        const auto scale = [&] { return std::max(1.15f, lens.fields[0].left / kBase.fields[0].left); };
        const float before = scale();
        lens = turn.Open(kBase, kBase, look, time += kPair, on);
        widest_step = std::max(widest_step, std::abs(scale() / before - 1));
        return More(lens);
    }
};

void ACalmHeadPaysNothing() {
    for (const float pitch : {-40.f, 0.f, 30.f}) {
        Run run;
        for (int i = 0; i < 90; ++i) Check(run.Next(Look(40 * std::sin(i * kPair * 1e-9f), pitch)) == 0, "up to 40 degrees/s the field stays");
    }
    Run nod;
    for (int i = 0; i < 20; ++i) Check(nod.Next(Look(0, -30 + 4.f * i)) == 0, "a nod opens no side");
}

void AFastTurnOpensBothSides() {
    for (const float speed : {70.f, 100.f, -100.f, 200.f}) for (const float pitch : {-30.f, 0.f}) {
        Run run;
        const auto at = [&](int i) { return Look(speed * i * kPair * 1e-9f, pitch); };
        for (int i = 0; i < 8; ++i) run.Next(at(i));
        // What a head that stops dead leaves: its speed times the lead, less for a tilted head, up to ten degrees.
        const float left = std::min(10.f, std::abs(speed) * std::cos(pitch * kRad) * .078f);
        Check(More(run.lens) > left - .1f && More(run.lens) < left + .6f, "a sudden stop stays inside the picture");
        const auto& [l, r] = run.lens.fields;
        Check(std::abs(l.left / l.right - kBase.fields[0].left / kBase.fields[0].right) < 1e-4f && std::abs(l.left + r.right) < 1e-4f,
              "both eyes and both sides grow by one factor");
        Check(l.up == kBase.fields[0].up && l.down == kBase.fields[0].down, "the height stays");
        Check(run.widest_step < .13f, "no two pairs differ much in scale");
        const float open = More(run.lens);
        run.Next(at(8));
        run.widest_step = 0;
        for (int i = 0; i < 4; ++i) run.Next(at(8));
        Check(More(run.lens) > open / 2, "it closes gently");
        for (int i = 0; i < 14; ++i) run.Next(at(8));
        Check(More(run.lens) == 0 && run.widest_step < .04f, "and is gone half a second later");
    }
}

void WhatEndsIt() {
    const auto open = [] { Run run; for (int i = 0; i < 8; ++i) run.Next(Look(4.f * i)); return run; };
    auto run = open();
    Check(More(run.lens) > 5 && run.Next(Look(32), false) == 0, "without tracking or a generator there is none");
    Check(run.Next(Look(60)) == 0 && run.Next(Look(60)) == 0, "and the first look after it measures nothing");
    run = Run{};
    run.Next(Look(0));
    Check(run.Next(Look(90)) == 0, "a jump of the tracking is no turn");
    // The ordinary margin may already be wider.
    auto wide = kBase;
    for (auto& f : wide.fields) f.left *= 1.6f, f.right *= 1.6f;
    ds2::FastTurn turn;
    ds2::EyeLens lens{};
    for (int i = 1; i < 8; ++i) lens = turn.Open(kBase, wide, Look(4.f * i), i * kPair, true);
    Check(lens.fields[0].left == wide.fields[0].left, "never narrower than what TurnLens asked for");
}

}  // namespace

int main() {
    ACalmHeadPaysNothing();
    AFastTurnOpensBothSides();
    WhatEndsIt();
}
