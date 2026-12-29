// Turning with OFXR: about 30 submitted pairs/s, each drawn with the head of one cycle ago or of two.
#include "ds2/smooth_projection.h"
#include "ds2/turn_image.h"
#include "ds2/turn_lens.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <vector>

namespace {

constexpr float kRad = .01745329252f;
constexpr std::int64_t kCycle = 33'333'333;
const ds2::EyeLens kBase{{core::FrustumFromAngles(-54 * kRad, 44 * kRad, -55 * kRad, 55 * kRad),
                          core::FrustumFromAngles(-44 * kRad, 54 * kRad, -55 * kRad, 55 * kRad)}, .063f};

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "generated turn: %s\n", why);
    std::exit(1);
}

std::array<XrFovf, 2> Angles(const ds2::EyeLens& lens) {
    std::array<XrFovf, 2> out{};
    for (int eye = 0; eye < 2; ++eye) {
        const auto& f = lens.fields[eye];
        out[eye] = {std::atan(f.left), std::atan(f.right), std::atan(f.up), std::atan(f.down)};
    }
    return out;
}

// A head turn of 35 degrees/s moves 3.5 degrees until the generated frames of a late pair have been shown.
void HeadTurnKeepsItsSides() {
    for (const float sign : {-1.f, 1.f}) {
        ds2::TurnLens turning;
        auto lens = kBase;
        for (int i = 0; i <= 6; ++i)
            lens = turning.FromHead(kBase, ds2::TurnYaw(sign * i * 35.f / 30), (i + 1) * kCycle, true, (1 + i % 2) * kCycle, true);
        for (int eye = 0; eye < 2; ++eye) {
            const auto &a = kBase.fields[eye], &f = lens.fields[eye];
            Check(f.right - f.left <= 1.15f * (a.right - a.left) && f.up - f.down <= 1.15f * (a.up - a.down),
                  "the margin stays within 15% of each axis");
            for (const float x : {a.left, a.right}) {
                const auto ray = core::Rotate(ds2::TurnYaw(sign * 3.4f), {x, 0, -1});
                Check(ray.x >= -ray.z * f.left && ray.x <= -ray.z * f.right, "both sides cover the head's turn since the late pair");
            }
        }
    }
    ds2::TurnLens still;
    for (int i = 0; i < 10; ++i) {
        const auto lens = still.FromHead(kBase, ds2::TurnYaw(i % 2 * .1f), (i + 1) * kCycle, true, kCycle, true);
        Check(lens.fields[0].left == kBase.fields[0].left && lens.fields[1].right == kBase.fields[1].right,
              "a head that only sways keeps the full resolution");
    }
}

// The stick at 60 degrees/s, the head still. The world must advance by the same angle in every submitted pair.
void StickTurnsEvenly() {
    const XrPosef pose{{0, 0, 0, 1}, {0, 0, 0}};
    const std::array<XrPosef, 2> poses{pose, pose};
    const auto asked = Angles(kBase);
    const std::array<XrView, 2> views{{{XR_TYPE_VIEW, nullptr, pose, asked[0]}, {XR_TYPE_VIEW, nullptr, pose, asked[1]}}};
    for (const float sign : {-1.f, 1.f}) {
        ds2::TurnLens turning;
        ds2::TurnImage counted;
        std::vector<float> heading;
        std::vector<std::array<XrFovf, 2>> drawn;
        float last = 0;
        for (int i = 0; i < 30; ++i) {
            heading.push_back(sign * i * 2.f);
            drawn.push_back(Angles(turning.FromHead(kBase, ds2::TurnYaw(-heading.back()), (i + 1) * kCycle, true, kCycle, true)));
            if (i < 6) continue;
            const int age = 1 + (i * 7 / 4) % 2;  // one cycle or two, in the uneven order of a 41 Hz game
            const auto from = heading[i - age];
            const auto turned = counted.Turn(poses, drawn[i - age], views, from, ds2::TurnTargetFor(true, heading[i - 1], heading[i]),
                                             age * kCycle);
            const float shown = from + (turned ? 2 * std::asin((*turned)[0].y) / kRad : 0);
            if (i > 6) Check(std::abs(shown - last - sign * 2) < .02f, "a steady stick turn moves by one equal step in each pair");
            last = shown;
        }
        Check(counted.Text().find("\"turn_shifts\": 0") == std::string::npos, "the status counts the corrected pairs");
    }
}

float Width(const ds2::EyeLens& lens, int eye) {
    const auto &f = lens.fields[eye], &a = kBase.fields[eye];
    return (f.right - f.left) / (a.right - a.left);
}

// The cycles of the evening session of 21 December: three pulses, now and then two or four.
constexpr std::array<int, 7> kPulses{3, 3, 4, 3, 2, 3, 3};
constexpr std::int64_t kPulse = 11'111'111;

// How much the scale of the picture changes in a second, for a head that turns like this (degrees at a time in seconds).
float Zoom(const std::function<float(float)>& yaw) {
    ds2::TurnLens turning;
    std::int64_t now = kPulse;
    float total = 0, last = 0;
    constexpr int kFrames = 300, kSettled = 15;
    for (int i = 0; i < kFrames; ++i) {
        const auto lens = turning.FromHead(kBase, ds2::TurnYaw(yaw(now * 1e-9f)), now, true, (1 + i % 2) * kCycle, true);
        const float width = Width(lens, 0);
        Check(std::abs(width - Width(lens, 1)) < .00001f, "both eyes get the same margin");
        if (i > kSettled) total += std::abs(width - last);
        last = width;
        now += kPulses[i % kPulses.size()] * kPulse;
    }
    return total / ((kFrames - kSettled) / 30.f);
}

// About 7 degrees/s is where the margin starts: a slow look around, or the sway of a walk, passes there again and again.
void SlowTurnKeepsItsScale() {
    std::mt19937 numbers(1);
    const auto tremor = [&] { return .05f * (static_cast<float>(numbers()) / 4294967296.f * 2 - 1); };
    Check(Zoom([&](float) { return tremor(); }) == 0, "a still head changes nothing, whatever its tremor");
    for (const float speed : {6.f, 7.f, 8.f, 10.f, 15.f, 30.f}) {
        const float zoom = Zoom([&](float t) { return speed * t + tremor(); });
        std::printf("%.0f degrees/s: the scale changes by %.1f%% in a second\n", speed, zoom * 100);
        Check(zoom < .08f, "a slow turn does not pump the scale of the picture");
    }
    const float walk = Zoom([](float t) { return 1.5f * std::sin(t * 12.566f); });
    std::printf("walking: %.1f%%\n", walk * 100);
    Check(walk < .1f, "neither does the sway of a walk");
}

// After the head stops the field only shrinks, and it is the lens again within a second.
void StopGivesTheResolutionBack() {
    for (const float speed : {10.f, 60.f, 200.f}) {
        ds2::TurnLens turning;
        float last = 9;
        for (int i = 0; i < 60; ++i) {
            const auto lens = turning.FromHead(kBase, ds2::TurnYaw(std::min(i, 30) * speed / 30), (i + 1) * kCycle, true, kCycle, true);
            const float width = Width(lens, 0);
            Check(i <= 31 || width < last + .00001f, "the field never grows while the head is still");
            last = width;
        }
        Check(last < 1.00001f, "a second after the turn the picture has its whole resolution");
        const auto lost = turning.FromHead(kBase, {}, 61 * kCycle, false, kCycle, true);
        Check(Width(lost, 0) == 1, "without tracking there is no margin");
    }
}

// The stick with a moving head, over the border of 180 degrees, in uneven cycles, until it is let go.
void StickKeepsItsSpeed() {
    for (const float speed : {30.f, -60.f, 90.f, -90.f}) for (const float head : {0.f, 20.f}) {
        ds2::TurnLens turning;
        ds2::SteadyHeading steady;
        std::vector<float> heading, yaw;
        std::vector<std::int64_t> when;
        std::vector<std::array<XrFovf, 2>> drawn;
        const auto wrap = [](float degrees) { return std::remainder(degrees, 360.f); };
        const auto pose = [](float degrees) {
            const auto q = ds2::TurnYaw(degrees);
            return XrPosef{{q.x, q.y, q.z, q.w}, {0, 0, 0}};
        };
        const auto asked = Angles(kBase);
        float now = wrap(speed > 0 ? 170.f : -170.f), last = 0, first = 0, begun = 0, travelled = 0;
        std::int64_t time = kPulse;
        for (int i = 0; i < 60; ++i) {
            const float before = now, look = std::copysign(head, -speed) * (time * 1e-9f);
            const auto cycle = kPulses[i % kPulses.size()] * kPulse;
            const auto lens = turning.FromHead(kBase, ds2::TurnYaw(look - before), time, true, 3 * kPulse, true);
            if (i < 40) now = wrap(now + speed * (cycle * 1e-9f));
            heading.push_back(now), yaw.push_back(look), when.push_back(time), drawn.push_back(Angles(lens));
            const float even = steady.Of(time + cycle, now);  // the stick has turned until there
            if (i > 8) {
                const int source = i - 1 - (i * 7 / 4) % 2;
                const std::array<XrPosef, 2> poses{pose(yaw[source]), pose(yaw[source])};
                const std::array<XrView, 2> views{{{XR_TYPE_VIEW, nullptr, pose(look), asked[0]}, {XR_TYPE_VIEW, nullptr, pose(look), asked[1]}}};
                const auto to = ds2::TurnTargetFor(true, even, now);
                const auto turned = ds2::SmoothProjection(poses, drawn[source], views, heading[source], to.heading, time - when[source], to.oldest, to.partly);
                const float shown = heading[source] + (turned ? wrap(2 * std::atan2((*turned)[0].y, (*turned)[0].w) / kRad - yaw[source]) : 0);
                if (i == 9) first = shown, begun = before;
                else {
                    const float step = wrap(shown - last);
                    Check(step * speed > -.01f, "the world never jumps back during a stick turn");
                    travelled += step;
                }
                last = shown;
            }
            time += cycle;
        }
        Check(std::abs(wrap(last - now)) < .01f, "it ends exactly at the heading the stick asked for");
        Check(std::abs(wrap(travelled - (now - first))) < .05f && std::abs(wrap(first - begun)) < std::abs(speed) / 20,
              "and turns by the same angle as the stick, one cycle later");
    }
}

// What is left at the sides. The late pair is up to three cycles behind when its last generated frame is shown.
void VeryFastTurnShowsAThinStrip() {
    const auto strip = [](float speed, int cycles) {
        ds2::TurnLens turning;
        auto lens = kBase;
        for (int i = 0; i < 30; ++i) lens = turning.FromHead(kBase, ds2::TurnYaw(i * speed / 30), (i + 1) * kCycle, true, kCycle, true);
        float widest = 0;
        for (int eye = 0; eye < 2; ++eye) for (const float edge : {kBase.fields[eye].left, kBase.fields[eye].right}) {
            const auto ray = core::Rotate(ds2::TurnYaw(speed * cycles / 30), {edge, 0, -1});
            const float at = std::atan(ray.x / -ray.z), left = std::atan(lens.fields[eye].left), right = std::atan(lens.fields[eye].right);
            widest = std::max({widest, (left - at) / kRad, (at - right) / kRad});
        }
        return widest;
    };
    for (const float speed : {35.f, 45.f, 60.f, 90.f, 120.f})
        std::printf("%.0f degrees/s: a strip of %.1f degrees with a pair on time, %.1f with a late one\n", speed, strip(speed, 2), strip(speed, 3));
    Check(strip(35, 3) == 0 && strip(50, 2) == 0 && strip(100, 1) == 0, "no strip up to 35 degrees/s, or 50 with a pair on time");
    Check(strip(60, 3) < 2.5f && strip(90, 3) < 5.5f, "beyond that it is what exceeds 3.5 degrees");
}

// Pairs a second as whole cycles of a 90 Hz headset, each picture one or two cycles old. Every step is held against what an even
// turn moves in the time since the pair before. `mixed`: his cycles of 21 December, now and then one or two pulses off.
struct Steps {
    float uneven = 0, worst = 0;  // steps a second that are off by more than .3 degrees, and the largest error
};
Steps StickSteps(const std::vector<int>& cycles, bool mixed, float speed) {
    std::mt19937 numbers(7);
    const auto chance = [&] { return static_cast<float>(numbers()) / 4294967296.f; };
    const auto wrap = [](float degrees) { return std::remainder(degrees, 360.f); };
    const XrPosef pose{{0, 0, 0, 1}, {0, 0, 0}};
    const std::array<XrPosef, 2> poses{pose, pose};
    const auto asked = Angles(kBase);
    const std::array<XrView, 2> views{{{XR_TYPE_VIEW, nullptr, pose, asked[0]}, {XR_TYPE_VIEW, nullptr, pose, asked[1]}}};
    ds2::TurnLens turning;
    ds2::TurnImage image;
    ds2::SteadyHeading steady;
    std::vector<float> heading;
    std::vector<std::int64_t> when;
    std::vector<std::array<XrFovf, 2>> drawn;
    std::int64_t time = kPulse;
    float now = 0, last = 0, seconds = 0;
    Steps out;
    for (int i = 0; i < 2000; ++i) {
        const float off = chance();
        const int pulses = std::max(1, cycles[i % cycles.size()] + (!mixed ? 0 : off < .0085f ? -2 : off < .0324f ? -1 : off > .9925f ? 1 : 0));
        const float passed = pulses * kPulse * 1e-9f, before = now;
        time += pulses * kPulse;
        drawn.push_back(Angles(turning.FromHead(kBase, ds2::TurnYaw(-before), time, true, 3 * kPulse, true)));
        now = wrap(now + speed * passed);
        heading.push_back(now), when.push_back(time);
        const float even = steady.Of(time, now);
        if (i < 20) continue;
        const int source = i - (mixed ? 1 + (chance() < .5f) : 1 + (i * 7 / 4) % 2);
        const auto turned = image.Turn(poses, drawn[source], views, heading[source], ds2::TurnTargetFor(true, even, now), time - when[source]);
        const float shown = wrap(heading[source] + (turned ? 2 * std::asin((*turned)[0].y) / kRad : 0));
        if (i > 20) {
            const float error = std::abs(wrap(shown - last - speed * passed));
            out.worst = std::max(out.worst, error);
            out.uneven += error > .3f;
            seconds += passed;
        }
        last = shown;
    }
    out.uneven /= seconds;
    return out;
}

struct Rate {
    int pairs;
    std::vector<int> cycles;
};
const std::array<Rate, 5> kRates{{{20, {4, 5}}, {25, {4, 3, 4, 3, 4}}, {30, {3}}, {41, {2, 2, 2, 2, 3}}, {45, {2}}}};

// A picture over the age limit gets the part of the correction that the limit allows. Refused, it jumps by its whole lag.
void SlowPairsAreCorrectedToo() {
    for (const auto& rate : kRates) for (const bool mixed : {false, true}) {
        const auto steps = StickSteps(rate.cycles, mixed, 60);
        std::printf("%d pairs/s%s: %.1f uneven steps a second, the worst off by %.2f degrees\n", rate.pairs, mixed ? ", his cycles" : "", steps.uneven, steps.worst);
        Check(steps.worst < (mixed ? 1.5f : .3f), "no pair of a steady stick turn jumps by its lag");
        Check(steps.uneven < 1, "and the steps are even, whatever the length of the cycles");
    }
}

// The head turns 3 degrees while the picture is 100 ms or a second old. A snap, or the turn back to the centre, is 15 degrees or more.
void OnlyASmoothTurnIsCorrected() {
    const auto pose = [](float degrees) {
        const auto q = ds2::TurnYaw(degrees);
        return XrPosef{{q.x, q.y, q.z, q.w}, {0, 0, 0}};
    };
    ds2::TurnLens turning;
    auto lens = kBase;
    for (int i = 0; i < 10; ++i) lens = turning.FromHead(kBase, ds2::TurnYaw(i * 2.f), (i + 1) * kCycle, true, kCycle, true);
    const std::array<XrPosef, 2> poses{pose(0), pose(0)};
    const auto asked = Angles(kBase), drawn = Angles(lens);
    for (const float head : {0.f, 3.f, -3.f}) for (const std::int64_t age : {3 * kPulse, 9 * kPulse, 90 * kPulse}) {
        const std::array<XrView, 2> views{{{XR_TYPE_VIEW, nullptr, pose(head), asked[0]}, {XR_TYPE_VIEW, nullptr, pose(head), asked[1]}}};
        const auto turned = [&](float heading) {
            const auto to = ds2::TurnTargetFor(true, heading, heading);
            return ds2::SmoothProjection(poses, drawn, views, 0, to.heading, age, to.oldest, to.partly).has_value();
        };
        Check(!turned(0), "a turn of the head alone keeps the pose the picture was drawn with");
        for (const float jump : {15.f, -15.f, 45.f, 90.f, 180.f}) Check(!turned(jump), "a snap or a return to the centre is not smoothed");
        if (!head) Check(turned(2) && turned(-2), "the stick's own turn is");
    }
}

// The head turns as well and has used up the lens margin, in either direction. Held back at the edge of the picture, a late pair
// would show the whole world up to three degrees beside the pairs around it.
void ALatePairTurnsPastTheMargin() {
    const auto pose = [](float degrees) {
        const auto q = ds2::TurnYaw(degrees);
        return XrPosef{{q.x, q.y, q.z, q.w}, {0, 0, 0}};
    };
    const auto asked = Angles(kBase);  // drawn without any margin
    const std::array<XrPosef, 2> poses{pose(0), pose(0)};
    for (const float head : {-5.f, 0.f, 5.f}) for (const float stick : {-3.f, -.2f, .2f, 3.f}) {
        const std::array<XrView, 2> views{{{XR_TYPE_VIEW, nullptr, pose(head), asked[0]}, {XR_TYPE_VIEW, nullptr, pose(head), asked[1]}}};
        // Without a generator a picture is shown for as many refreshes as the next one takes: the fifth is 55.6 ms.
        for (const bool generated : {true, false}) for (const auto age : {3 * kPulse, 5 * kPulse, 8 * kPulse}) {
            const auto to = ds2::TurnTargetFor(generated, stick, stick);
            const auto turned = ds2::SmoothProjection(poses, asked, views, 0, to.heading, age, to.oldest, to.partly);
            Check(std::abs((turned ? 2 * std::asin((*turned)[0].y) / kRad : 0) - stick) < .01f, "a late picture takes the whole heading");
        }
    }
}

}  // namespace

int main() {
    HeadTurnKeepsItsSides();
    ALatePairTurnsPastTheMargin();
    StickTurnsEvenly();
    SlowTurnKeepsItsScale();
    StopGivesTheResolutionBack();
    StickKeepsItsSpeed();
    VeryFastTurnShowsAThinStrip();
    SlowPairsAreCorrectedToo();
    OnlyASmoothTurnIsCorrected();
    Check(ds2::TurnTargetFor(false, 1, 3).heading == 3 && ds2::TurnTargetFor(true, 1, 3).heading == 1, "each way has its own even heading");
}
