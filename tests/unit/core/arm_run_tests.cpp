// Which movements of both arms are a run: his own recorded ones, at the rates of several headsets, for either hand.
#include "core/arm_run.h"
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_swings.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "arm run: %s\n", why.c_str());
    std::exit(1);
}

#ifdef DS2VR_WITH_REPLAYS
using recorded::Moment;

struct Sample {
    core::Pose head;
    std::array<std::optional<core::Vec3>, 2> hands;
};

// The recording at any moment. The mirror makes the left hand of the right one.
Sample At(std::span<const Moment> moments, float ms, bool mirror) {
    std::size_t i = 1;
    while (i + 1 < moments.size() && static_cast<float>(moments[i].at) < ms) ++i;
    const auto &a = moments[i - 1], &b = moments[i];
    const float u = std::clamp((ms - static_cast<float>(a.at)) / static_cast<float>(b.at - a.at), 0.f, 1.f), flip = mirror ? -1.f : 1.f;
    const auto mix = [&](int from, int to) { return (static_cast<float>(from) + static_cast<float>(to - from) * u) / 1000; };
    const auto at = [&](const int (&from)[3], const int (&to)[3]) {
        return core::Vec3{flip * mix(from[0], to[0]), 1.7f + mix(from[1], to[1]), mix(from[2], to[2])};
    };
    core::Quat q{mix(a.qx, b.qx), flip * mix(a.qy, b.qy), flip * mix(a.qz, b.qz), mix(a.qw, b.qw)};
    const float size = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    q = {q.x / size, q.y / size, q.z / size, q.w / size};
    const auto left = at(a.left, b.left), right = at(a.right, b.right);
    return {{q, at(a.head, b.head)}, {mirror ? right : left, mirror ? left : right}};
}

struct Result {
    std::optional<unsigned> began;  // milliseconds from the first row
    unsigned drops = 0;
    bool running = false;
};

Result Play(std::span<const Moment> moments, unsigned step, bool mirror, bool laden = false) {
    core::ArmRun run;
    Result result;
    for (unsigned t = 0; t <= static_cast<unsigned>(moments.back().at); t += step) {
        const auto [head, hands] = At(moments, static_cast<float>(t), mirror);
        const bool runs = run.Follow(5000 + t, head, hands, laden);
        if (runs && !result.began) result.began = t;
        result.drops += result.running && !runs;
        result.running = runs;
    }
    return result;
}

void Recorded() {
    for (const unsigned step : {8u, 11u, 14u, 25u, 33u}) {
        for (const bool mirror : {false, true}) {
            const auto at = " / " + std::to_string(step) + " ms" + (mirror ? ", mirrored" : "");
            const auto hard = Play(recorded::kHardSwing, step, mirror), light = Play(recorded::kLightSwing, step, mirror);
            // The hands leave the hip in the first tenths of each recording, and a whole swing of his is 0.7 s.
            Check(hard.began && *hard.began < 1300 && hard.running && !hard.drops, "his whole arms run" + at);
            Check(light.began && *light.began < 1000 && light.running && !light.drops, "and his forearms alone" + at);
            Check(!Play(recorded::kThrow, step, mirror, true).began, "his throw of a case is no run" + at);
            Check(!Play(recorded::kPunches, step, mirror).began, "nor are four punches in turn" + at);
        }
    }
}
#endif

// Swings of any size about the hips, with a head that goes up and down with the steps.
struct Swing {
    float period = 700, high = -.40f, low = -.66f, out = .12f, in = -.05f;
    core::Vec3 Hand(std::size_t side, float ms) const {
        const float s = std::sin(6.2831853f * ms / period) * (side ? 1.f : -1.f), up = .5f + .5f * s;
        return {side ? .16f : -.16f, low + (high - low) * up, -(in + (out - in) * up)};
    }
};

void Rhythm() {
    for (const float step : {8.33f, 11.1f, 33.3f}) {
        for (const float period : {500.f, 700.f, 1000.f, 1300.f}) {
            core::ArmRun run;
            const Swing swing{.period = period};
            std::optional<float> began;
            for (float t = 0; t < 10000; t += step) {
                const core::Vec3 head{0, 1.7f + .02f * std::sin(t * .018f), 0};
                const bool runs = run.Follow(static_cast<std::uint64_t>(5000 + t), core::Pose{{}, head},
                                             {head + swing.Hand(0, t), head + swing.Hand(1, t)});
                if (runs && !began) began = t;
                Check(!began || runs, "it holds from one stroke to the next at every pace");
            }
            Check(began && *began < period * 1.2f, "one stride begins it");
            float stopped = 0;
            for (float t = 10000; t < 12000 && !stopped; t += step) {
                const core::Vec3 head{0, 1.7f, 0};
                if (!run.Follow(static_cast<std::uint64_t>(5000 + t), core::Pose{{}, head}, {head + swing.Hand(0, 10000), head + swing.Hand(1, 10000)}))
                    stopped = t - 10000;
            }
            Check(stopped > 0 && stopped < 430, "hands at rest end it within four tenths of a second");
        }
    }
}

void Losses() {
    const Swing swing;
    const auto play = [&](unsigned gone, std::uint64_t jump) {
        core::ArmRun run;
        std::uint64_t now = 5000;
        const core::Vec3 head{0, 1.7f, 0};
        const auto step = [&](bool seen) {
            now += 11;
            const float t = static_cast<float>(now - 5000);
            return run.Follow(now, core::Pose{{}, head}, {head + swing.Hand(0, t), seen ? std::optional(head + swing.Hand(1, t)) : std::nullopt});
        };
        for (int i = 0; i < 150; ++i) step(true);
        Check(run.running(), "a run");
        for (unsigned t = 0; t < gone; t += 11) step(false);
        now += jump;
        return step(true);
    };
    Check(play(120, 0), "a hand out of sight for a tenth of a second ends nothing");
    Check(!play(1200, 0), "one that stays away does");
    Check(!play(0, 2000), "and so does a pause of the headset");
    core::ArmRun run;
    const float bad = std::nanf("");
    for (int i = 0; i < 300; ++i) run.Follow(5000 + i * 11, core::Pose{{}, {0, 1.7f, 0}}, {core::Vec3{bad, 0, 0}, core::Vec3{0, bad, 0}});
    Check(!run.running(), "nothing comes of poses that are no numbers");
    for (int i = 0; i < 300; ++i) {
        const auto t = static_cast<float>(i * 11);
        run.Follow(9000 + i * 11, core::Pose{{}, {0, 1.7f, 0}}, {core::Vec3{0, 1.7f, 0} + swing.Hand(0, t), core::Vec3{0, 1.7f, 0} + swing.Hand(1, t)});
    }
    Check(run.running(), "and good ones after them run");
}

// What tells a swing from its neighbours, one thing at a time.
void Limits() {
    const auto runs = [](auto hand, auto head) {
        core::ArmRun run;
        bool any = false;
        for (float t = 0; t < 6000; t += 11) {
            const core::Pose eyes = head(t);
            any |= run.Follow(static_cast<std::uint64_t>(5000 + t), eyes, {hand(0, t), hand(1, t)});
        }
        return any;
    };
    const Swing swing;
    const core::Vec3 eyes{0, 1.7f, 0};
    const auto still = [&](float) { return core::Pose{{}, eyes}; };
    const auto swung = [&](std::size_t side, float t) { return eyes + swing.Hand(side, t); };
    Check(runs(swung, still), "the swing itself");
    Check(!runs([&](std::size_t side, float t) { return eyes + Swing{.high = -.53f, .low = -.57f, .out = .03f, .in = 0}.Hand(side, t); }, still),
          "hands that only shake");
    Check(!runs([&](std::size_t side, float t) { return eyes + Swing{.period = 2600}.Hand(side, t); }, still), "hands that drift past each other");
    Check(!runs([&](std::size_t side, float t) { return eyes + Swing{.high = -.05f, .low = -.35f}.Hand(side, t); }, still), "hands before the face");
    Check(!runs([&](std::size_t side, float t) { return eyes + Swing{.out = .60f, .in = .05f}.Hand(side, t); }, still), "arms that reach out");
    Check(!runs([&](std::size_t side, float t) { return eyes + swing.Hand(side, side ? t : t + 350); }, still), "hands that go together");
    Check(!runs([&](std::size_t side, float t) { return eyes + (side ? Swing{.high = -.20f, .low = -.70f, .out = .2f}.Hand(side, t) : core::Vec3{-.2f, -.60f, -.05f}); }, still),
          "one arm that swings beside one at rest");
    Check(!runs([&](std::size_t side, float t) { auto at = swing.Hand(side, t); at.x *= .3f; return eyes + at; }, still), "hands that hold one thing");
    Check(!runs([&](std::size_t side, float t) { return eyes + core::Vec3{0, 0, -.8f * t / 1000} + swing.Hand(side, t); },
                [&](float t) { return core::Pose{{}, eyes + core::Vec3{0, 0, -.8f * t / 1000}}; }), "a player who walks around the room");
    const auto turn = [](float t) {
        const float half = .5f * std::sin(6.2831853f * t / 900);
        return core::Quat{0, std::sin(half), 0, std::cos(half)};
    };
    Check(!runs([&](std::size_t side, float t) { return eyes + core::Rotate(turn(t), {side ? .2f : -.2f, -.55f, -.15f}); },
                [&](float t) { return core::Pose{turn(t), eyes}; }), "a body that turns from side to side");
    Check(runs(swung, [&](float t) { return core::Pose{turn(t), eyes}; }), "but the eyes may look around");
}

// Arms that hang and swing from the shoulder, as everybody's do in a walk. A runner's elbows are bent.
void Hanging() {
    constexpr float kDegree = 3.14159265f / 180;
    for (const float step : {11.1f, 33.3f}) {
        for (const float period : {900.f, 1100.f, 1300.f}) {
            for (const float elbow : {10.f, 25.f}) {
                for (const float wide : {8.f, 15.f, 22.f}) {
                    core::ArmRun run;
                    const core::Vec3 head{0, 1.7f, 0};
                    for (float t = 0; t < 10000; t += step) {
                        const auto hand = [&](std::size_t side) {
                            const float upper = wide * kDegree * std::sin(6.2831853f * t / period) * (side ? 1.f : -1.f);
                            const float lower = upper + elbow * kDegree;
                            return head + core::Vec3{side ? .24f : -.24f, -.22f - .30f * std::cos(upper) - .33f * std::cos(lower),
                                                     .06f - .30f * std::sin(upper) - .33f * std::sin(lower)};
                        };
                        Check(!run.Follow(static_cast<std::uint64_t>(5000 + t), core::Pose{{}, head}, {hand(0), hand(1)}),
                              "arms that hang in a walk are no run, " + std::to_string(static_cast<int>(wide)) + " degrees");
                    }
                }
            }
        }
    }
}

#ifdef DS2VR_WITH_REPLAYS
// After the first stroke the swing says that it is one, so that no fist strikes with it. A punch is never told so.
void Against() {
    const auto share = [](std::span<const Moment> moments) {
        core::ArmRun run;
        int told = 0, frames = 0;
        for (unsigned t = 0; t <= static_cast<unsigned>(moments.back().at); t += 11, ++frames) {
            const auto [head, hands] = At(moments, static_cast<float>(t), false);
            run.Follow(5000 + t, head, hands);
            told += run.against();
        }
        return static_cast<float>(told) / static_cast<float>(frames);
    };
    Check(share(recorded::kHardSwing) > .3f && share(recorded::kLightSwing) > .3f, "a swing is told from a punch");
    Check(share(recorded::kPunches) == 0, "and a punch stays one");
}
#endif

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
    Recorded();
#endif
    Rhythm();
    Losses();
    Limits();
    Hanging();
#ifdef DS2VR_WITH_REPLAYS
    Against();
#endif
}
