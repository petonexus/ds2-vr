// The room for turns is there in a turn and gone while the head is calm.
#include "ds2/calm_margin.h"
#include "ds2/smooth_projection.h"
#include "ds2/turn_image.h"
#include "ds2/turn_lens.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

constexpr float kRad = .01745329252f;
constexpr std::int64_t kCycle = 33'333'333;
// A field of view reported by Virtual Desktop.
const ds2::EyeLens kWhole{{core::FrustumFromAngles(-54 * kRad, 40 * kRad, -55 * kRad, 44 * kRad),
                           core::FrustumFromAngles(-40 * kRad, 54 * kRad, -55 * kRad, 44 * kRad)}, .063f};

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "calm margin: %s\n", why);
    std::exit(1);
}

struct Player {
    ds2::TurnLens turning;
    ds2::CalmMargin calm;
    ds2::EyeLens guard = kWhole, drawn = kWhole;
    int frame = 0;

    void Look(float yaw, float heading = 0) {
        const auto time = ++frame * kCycle;
        const auto head = ds2::TurnYaw(yaw);
        guard = turning.FromHead(kWhole, core::Multiply(ds2::TurnYaw(-heading), head), time, true, kCycle, true);
        drawn = calm.Of(kWhole, guard, head, heading, time);
        for (int eye = 0; eye < 2; ++eye) {
            const auto &w = kWhole.fields[eye], &d = drawn.fields[eye], &g = guard.fields[eye];
            Check(d.left <= w.left && d.right >= w.right && d.down <= w.down && d.up >= w.up, "the field never gets smaller than the headset's");
            Check(d.left >= g.left - 1e-6f && d.right <= g.right + 1e-6f && d.down >= g.down - 1e-6f && d.up <= g.up + 1e-6f,
                  "nor larger than TurnLens makes it");
        }
    }
};

float Across(const ds2::EyeLens& lens) { return (lens.fields[0].right - lens.fields[0].left) / (kWhole.fields[0].right - kWhole.fields[0].left); }

void SlowLooksKeepTheirPixels() {
    for (const float speed : {5.f, 15.f, 24.f}) {
        Player player;
        for (int i = 0; i < 150; ++i) player.Look(i * speed / 30);
        Check(speed < 10 || Across(player.guard) > 1.03f, "TurnLens alone widens the field here");
        Check(Across(player.drawn) < 1.0001f, "a slow look around costs no sharpness");
    }
}

void QuickTurnHasItsRoomAndGivesItBack() {
    Player player;
    for (int i = 0; i < 60; ++i) player.Look(0);
    float yaw = 0;
    for (int i = 0; i < 4; ++i) player.Look(yaw += 4);  // 120 degrees/s
    Check(Across(player.guard) > 1.05f && Across(player.drawn) == Across(player.guard), "a quick turn has the whole margin from its first frames");
    float last = Across(player.drawn);
    for (int i = 0; i < 10; ++i) player.Look(yaw);
    Check(Across(player.guard) > 1.05f && Across(player.drawn) == Across(player.guard), "it stays between two quick looks");
    for (int i = 0; i < 110; ++i) {
        const float before = Across(player.drawn);
        player.Look(yaw);
        last = Across(player.drawn);
        Check(last <= before + 1e-5f && before - last < .02f, "it goes no faster than TurnLens lets go");
    }
    Check(last < 1.0001f, "the calm head has all its pixels again");
}

// As in generated_turn_tests, with the field that is really drawn: 30 and 60 degrees/s of the stick, the head still.
void StickTurnsEvenly() {
    const XrPosef pose{{0, 0, 0, 1}, {0, 0, 0}};
    const auto angles = [](const ds2::EyeLens& lens) {
        std::array<XrFovf, 2> out{};
        for (int eye = 0; eye < 2; ++eye) {
            const auto& f = lens.fields[eye];
            out[eye] = {std::atan(f.left), std::atan(f.right), std::atan(f.up), std::atan(f.down)};
        }
        return out;
    };
    const auto asked = angles(kWhole);
    const std::array<XrView, 2> views{{{XR_TYPE_VIEW, nullptr, pose, asked[0]}, {XR_TYPE_VIEW, nullptr, pose, asked[1]}}};
    for (const float step : {1.f, 2.f}) {
        Player player;
        ds2::TurnImage counted;
        std::vector<std::array<XrFovf, 2>> drawn;
        float last = 0;
        for (int i = 0; i < 120; ++i) {
            player.Look(0, i * step);
            drawn.push_back(angles(player.drawn));
            if (i < 8) continue;
            const int age = 1 + (i * 7 / 4) % 2;
            const auto from = step * (i - age);
            const auto turned = counted.Turn({pose, pose}, drawn[i - age], views, from, ds2::TurnTargetFor(true, step * (i - 1), step * i), age * kCycle);
            const float shown = from + (turned ? 2 * std::asin((*turned)[0].y) / kRad : 0);
            if (i > 8) Check(std::abs(shown - last - step) < .02f, "a steady stick turn moves by one equal step in each pair");
            last = shown;
        }
    }
}

void AGapOpensIt() {
    Player player;
    for (int i = 0; i < 90; ++i) player.Look(i * .5f);
    Check(Across(player.guard) > 1.03f && Across(player.drawn) < 1.0001f, "calm before the gap");
    const auto guard = player.guard;
    const auto drawn = player.calm.Of(kWhole, guard, ds2::TurnYaw(60), 0, 1'000 * kCycle);
    Check(Across(drawn) == Across(guard), "after a gap nobody knows the speed, so the margin is whole");
}

}  // namespace

int main() {
    SlowLooksKeepTheirPixels();
    QuickTurnHasItsRoomAndGivesItBack();
    StickTurnsEvenly();
    AGapOpensIt();
}
