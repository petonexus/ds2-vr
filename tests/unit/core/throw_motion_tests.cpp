#include "core/throw_motion.h"
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_throws.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <random>
#include <string>
#include <vector>

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_boxes.h"
#include "recorded_grenades.h"
#endif

namespace {
using namespace core;
void Check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "throw: %s\n", what);
        std::exit(1);
    }
}

ThrowMotion MakeSwing(Vec3 speed, unsigned ms) {
    ThrowMotion motion;
    for (unsigned i = 0; i <= 120; i += ms) {
        motion.Sample(1000 + i, Pose{{}, speed * (i * 0.001f)}, i < 120);
        if (i < 120) Check(!motion.Release(1000 + i), "no release while closed");
    }
    return motion;
}

// A hand's way over time, in seconds and metres, with the grip that opens `late` seconds after the fastest point.
struct Shape {
    const char* name;
    std::function<Vec3(double)> at;
    double peak_at, peak;  // when the hand is fastest, or has come to its stop, and how fast it was
    bool thrown = true;
};

// The usual course of a human reach: smooth from rest to rest, fastest halfway at 1.875 times the mean speed.
double Reach(double t, double lasts) {
    const double s = std::min(1., std::max(0., t / lasts));
    return s * s * s * (10 - 15 * s + 6 * s * s);
}
Vec3 Along(Vec3 way, double metres) { return way * static_cast<float>(metres); }
double PeakOf(double metres, double lasts) { return 1.875 * metres / lasts; }

struct Outcome {
    int thrown = 0, runs = 0;
    float slowest = 99, fastest = 0, worst_turn = 1;  // against the peak, and the cosine to the way at the fastest point
};

// The poses come at `hz` from any phase, are dated in whole milliseconds and carry up to `noise` metres on each axis.
Outcome Play(const Shape& shape, double late, double hz, float noise) {
    Outcome outcome;
    std::mt19937 random(7);
    std::uniform_real_distribution<float> any(-1, 1);
    for (int run = 0; run < 40; ++run, ++outcome.runs) {
        ThrowMotion motion;
        const double opens = shape.peak_at + late;
        std::optional<Vec3> release;
        for (double t = -.2 + (run + .5) / 40 / hz; t < opens + 3 / hz; t += 1 / hz) {
            const auto shake = Vec3{any(random), any(random), any(random)} * noise;
            const auto ms = static_cast<std::uint64_t>((t + 10) * 1000);
            motion.Sample(ms, Pose{{}, shape.at(t) + shake}, t < opens, ms, Vec3{0, 1.6f, 0}, ThrowMotion::Velocity::AtOpening);
            if (!release && t >= opens) release = motion.Release(ms);
        }
        if (!release) continue;
        ++outcome.thrown;
        const auto way = shape.at(shape.peak_at + .012) - shape.at(shape.peak_at - .012);
        const float ratio = Length(*release) / static_cast<float>(shape.peak);
        outcome.slowest = std::min(outcome.slowest, ratio);
        outcome.fastest = std::max(outcome.fastest, ratio);
        outcome.worst_turn = std::min(outcome.worst_turn, Dot(*release, way) / (Length(*release) * Length(way)));
    }
    return outcome;
}

// Fingers open 30 to 80 ms after the hand's fastest point. The piece still takes the speed of the movement.
void LateOpenings() {
    const Vec3 out{0, .1961f, -.9806f};
    std::vector<Shape> shapes{
        {"smooth throw", [=](double t) { return Along(out, .6 * Reach(t, .32)); }, .16, PeakOf(.6, .32)},
        {"gentle throw", [=](double t) { return Along(out, .5 * Reach(t, .42)); }, .21, PeakOf(.5, .42)},
        {"chest push", [=](double t) { return Along({0, 0, -1}, .45 * Reach(t, .28)); }, .14, PeakOf(.45, .28)},
        // The forearm swings up in front of the elbow: a third of a circle and more, 45 cm around it.
        {"underarm lob", [](double t) {
             const auto turn = static_cast<float>(-.9 + 1.9 * Reach(t, .36));
             return Vec3{0, -.45f * std::cos(turn), -.45f * std::sin(turn)};
         }, .18, .45 * PeakOf(1.9, .36)},
        {"wrist flick", [=](double t) { return Along(out, .16 * Reach(t, .15)); }, .075, PeakOf(.16, .15)},
        // Out fast, a stop, and the case goes gently down onto something.
        {"stop and set down", [=](double t) { return Along(out, .5 * Reach(t, .3)) + Along({0, -1, -.3f}, .3 * std::max(0., t - .28)); }, .3, PeakOf(.5, .3), false},
        {"stop", [=](double t) { return Along(out, .5 * Reach(t, .3)); }, .3, PeakOf(.5, .3), false},
        {"reversal", [=](double t) { return Along(out, .4 * Reach(t, .24) - .1 * Reach(t - .2, .3)); }, .23, PeakOf(.4, .24), false},
        {"lowered case", [](double t) { return Along({0, -.8944f, -.4472f}, .5 * Reach(t, .4)); }, .2, PeakOf(.5, .4), false},
        {"slow reach", [=](double t) { return Along(out, .35 * Reach(t, .6)); }, .3, PeakOf(.35, .6), false},
        {"still hand", [](double) { return Vec3{0, 1, -.3f}; }, .3, 1, false},
    };
    for (const auto& shape : shapes) for (const double hz : {72., 90., 120.}) for (const double late : {0., .03, .05, .08}) {
        // A flick is over in 150 ms: its fingers cannot open 80 ms after the fastest point and still be going out.
        if (shape.peak_at < .1 && late > .04) continue;
        for (const float noise : {0.f, .001f, .002f, .003f}) {
            const auto seen = Play(shape, late, hz, noise);
            const auto text = std::string(shape.name) + " at " + std::to_string(int(hz)) + " Hz, opened " + std::to_string(int(late * 1000 + .5)) +
                              " ms late, noise " + std::to_string(int(noise * 1000 + .5)) + " mm: ";
            const auto numbers = std::to_string(seen.thrown) + " of " + std::to_string(seen.runs) + " thrown, " + std::to_string(seen.slowest) +
                                 " to " + std::to_string(seen.fastest) + " of the peak, turn " + std::to_string(seen.worst_turn);
            if (!shape.thrown) Check(!seen.thrown, (text + "it must be put down, " + numbers).c_str());
            else {
                Check(seen.thrown == seen.runs, (text + "every one is a throw, " + numbers).c_str());
                Check(seen.slowest > .8f && seen.fastest < 1.2f, (text + "with the speed of the movement, " + numbers).c_str());
                Check(seen.worst_turn > .94f, (text + "along the hand's way at its fastest, " + numbers).c_str());
            }
        }
    }
}

#ifdef DS2VR_WITH_REPLAYS
// The boxes that he threw at somebody, at the pace of the headset, at half of it and at a third, from each phase.
// The tracking gives 90 samples a second whatever the game draws, and here also half of them. With a third, the first box is lost
// where the last sample before the opening falls 23 ms early.
void HisBoxes() {
    const auto metres = [](const std::array<short, 3>& at) { return Vec3{at[0] * .001f, at[1] * .001f, at[2] * .001f}; };
    for (std::size_t n = 0; n < kRecordedBoxes.size(); ++n) for (std::size_t each : {1u, 2u}) for (std::size_t phase = 0; phase < each; ++phase) {
        ThrowMotion motion;
        const auto& box = kRecordedBoxes[n];
        std::optional<Vec3> release;
        for (std::size_t i = phase; i < box.size() && !release; i += each) {
            const auto ms = static_cast<std::uint64_t>(5000 + box[i].ms);
            motion.Sample(ms, Pose{{}, metres(box[i].hand)}, i < kBoxOpening, ms, metres(box[i].eyes), ThrowMotion::Velocity::AtOpening);
            release = motion.Release(ms);
        }
        const auto text = [&](const std::string& why) { return "box " + std::to_string(n + 1) + ", every " + std::to_string(each) + ". sample from " + std::to_string(phase) + ": " + why; };
        Check(release.has_value(), text("it is a throw").c_str());
        Check(Length(*release) > 3.5f && Length(*release) < 7 && -release->z > .7f * Length(*release),
              text("ahead, with the speed of his arm, " + std::to_string(release->x) + " " + std::to_string(release->y) + " " + std::to_string(release->z)).c_str());
    }
}

// Between the samples of a recorded throw, on a smooth curve through them.
struct Moment { Vec3 hand, head; };
Moment At(const recorded::Throw& thrown, double ms) {
    std::size_t i = 1;
    while (i + 3 < thrown.size() && thrown[i + 1].ms <= ms) ++i;
    const auto t = static_cast<float>((ms - thrown[i].ms) / (thrown[i + 1].ms - thrown[i].ms));
    const auto curve = [&](auto part) {
        const Vec3 a = part(thrown[i - 1]), b = part(thrown[i]), c = part(thrown[i + 1]), d = part(thrown[i + 2]);
        return b + ((c - a) + ((a * 2 - b * 5 + c * 4 - d) + (b * 3 - a - c * 3 + d) * t) * t) * (t * .5f);
    };
    return {curve([](const auto& s) { return s.hand; }), curve([](const auto& s) { return s.head; })};
}

// His own arm: fastest 0 to 67 ms before the sample with the open grip, then braked and pulled round to his left.
void HisThrows() {
    constexpr float kDegrees = 57.29578f;
    for (std::size_t n = 0; n < recorded::kThrows.size(); ++n) {
        const auto& thrown = recorded::kThrows[n];
        const auto text = [&](const std::string& what, const std::string& why) { return "throw " + std::to_string(n + 1) + " of his session, " + what + ": " + why; };
        // As the headset gave it, 30 samples a second.
        {
            ThrowMotion motion;
            Vec3 fastest{};
            for (std::size_t i = 0; i <= recorded::kOpening; ++i) {
                const auto ms = static_cast<std::uint64_t>(5000 + thrown[i].ms);
                if (i && thrown[i].ms >= -100) {
                    const auto step = (thrown[i].hand - thrown[i - 1].hand) * (1000.f / static_cast<float>(thrown[i].ms - thrown[i - 1].ms));
                    if (Length(step) > Length(fastest)) fastest = step;
                }
                motion.Sample(ms, Pose{{}, thrown[i].hand}, i < recorded::kOpening, ms, thrown[i].head, ThrowMotion::Velocity::AtOpening);
            }
            const auto release = motion.Release(5000);
            Check(release.has_value(), text("as recorded", "it is a throw").c_str());
            Check(std::abs(Length(*release) / Length(fastest) - 1) < .02f, text("as recorded", "it leaves with the speed of his arm, " +
                  std::to_string(Length(*release)) + " of " + std::to_string(Length(fastest)) + " m/s").c_str());
            const float left = std::atan2(-release->x, -release->z) * kDegrees;
            Check(left > 10 && left < 45, text("as recorded", "it goes where he looked and threw, not round to his left, " + std::to_string(left) + " degrees").c_str());
        }
        // The same arm at every pose rate and phase, with fingers that open up to 33 ms sooner or 42 later.
        for (const double hz : {30., 36., 45., 72., 90., 120.}) for (const double opens : {-33., -17., 0., 17., 42.}) for (int phase = 0; phase < 8; ++phase) {
            ThrowMotion motion;
            std::optional<Vec3> release;
            Vec3 fastest{};
            for (double t = -260 + phase * 125 / hz; t < opens + 1000 / hz; t += 1000 / hz) {
                const auto now = At(thrown, t);
                const auto ms = static_cast<std::uint64_t>(5000 + t);
                if (t >= opens - 100 && t < opens) {
                    const auto v = (At(thrown, t + 10).hand - At(thrown, t - 10).hand) * 50.f;
                    if (Length(v) > Length(fastest)) fastest = v;
                }
                motion.Sample(ms, Pose{{}, now.hand}, t < opens, ms, now.head, ThrowMotion::Velocity::AtOpening);
                if (t >= opens) release = motion.Release(ms);
            }
            const auto what = std::to_string(static_cast<int>(hz)) + " Hz, opened at " + std::to_string(static_cast<int>(opens)) + " ms, phase " + std::to_string(phase);
            Check(release.has_value(), text(what, "every one is a throw").c_str());
            const float ratio = Length(*release) / Length(fastest), turn = Dot(*release, fastest) / (Length(*release) * Length(fastest));
            Check(ratio > .75f && ratio < 1.15f, text(what, "the arm's speed, " + std::to_string(ratio)).c_str());
            Check(turn > .85f, text(what, "and its way, " + std::to_string(std::acos(turn) * kDegrees) + " degrees off").c_str());
        }
    }
}
#endif

// A whip of the arm: it still draws back as the throw begins, and faster than it goes out by the time the fingers open.
void WindUps() {
    for (const double hz : {30., 45., 72., 90., 120.}) for (const double back : {.3, .4, .5}) for (const double lasts : {.18, .22})
        for (const double opens : {-.02, 0., .02}) for (int phase = 0; phase < 8; ++phase) {
            const auto at = [&](double t) {
                return Along({0, .37f, -.93f}, .32 * Reach(t, .18)) + Along({0, 0, 1}, back * Reach(t + lasts - .09, lasts));
            };
            const double open = .09 + opens;
            ThrowMotion motion;
            std::optional<Vec3> release;
            Vec3 going{};
            for (double t = -.5 + phase * .125 / hz; !release && t < open + 1 / hz; t += 1 / hz) {
                const auto ms = static_cast<std::uint64_t>((t + 10) * 1000);
                motion.Sample(ms, Pose{{}, at(t)}, t < open, ms, Vec3{0, 1.6f, 0}, ThrowMotion::Velocity::AtOpening);
                if (t < open) continue;
                release = motion.Release(ms);
                going = (at(t) - at(t - .02)) * 50.f;
            }
            if (!release || Length(going) < 1.5f) continue;
            const auto text = std::to_string(static_cast<int>(hz)) + " Hz, " + std::to_string(back) + " m back in " + std::to_string(lasts) + " s, opened at " + std::to_string(open);
            Check(Dot(*release, going) > .7f * Length(*release) * Length(going), ("a piece goes with the hand that throws it, not with the wind-up: " + text).c_str());
        }
}

#ifdef DS2VR_WITH_REPLAYS
float Degrees(Vec3 a, Vec3 b) { return std::acos(std::clamp(Dot(a, b) / (Length(a) * Length(b)), -1.f, 1.f)) * 57.29578f; }

// Where a recorded hand was at any moment, on a smooth curve through its poses. In metres.
Vec3 At(const RecordedThrow& poses, double ms, std::array<short, 3> RecordedPose::* part) {
    std::size_t i = 1;
    while (i + 1 < poses.size() && poses[i].ms < ms) ++i;
    const auto value = [&](std::size_t n) {
        const auto& p = poses[std::min(n, poses.size() - 1)].*part;
        return Vec3{p[0] * .001f, p[1] * .001f, p[2] * .001f};
    };
    const auto when = [&](std::size_t n) { return static_cast<float>(poses[std::min(n, poses.size() - 1)].ms); };
    const auto slope = [&](std::size_t n) {
        const auto a = n ? n - 1 : n, b = std::min(n + 1, poses.size() - 1);
        return (value(b) - value(a)) * (1 / (when(b) - when(a)));
    };
    const float h = when(i) - when(i - 1), u = (static_cast<float>(ms) - when(i - 1)) / h;
    return value(i - 1) * ((1 + 2 * u) * (1 - u) * (1 - u)) + slope(i - 1) * (h * u * (1 - u) * (1 - u)) +
           value(i) * (u * u * (3 - 2 * u)) + slope(i) * (h * u * u * (u - 1));
}

// The velocity of the fastest 20 ms in the 150 ms before the opening, which is where a real grenade would have left.
Vec3 Fastest(const RecordedThrow& poses) {
    Vec3 fastest{};
    for (int ms = -150; ms <= 0; ++ms) {
        const auto speed = (At(poses, ms, &RecordedPose::hand) - At(poses, ms - 20, &RecordedPose::hand)) * 50;
        if (Length(speed) > Length(fastest)) fastest = speed;
    }
    return fastest;
}

// A recorded throw at another rate. The grip opened between two of the poses, so the frame that reads it open comes up to one
// frame later, by `phase`.
std::optional<Vec3> Replay(const RecordedThrow& poses, double hz, double phase, float noise, std::mt19937& random) {
    std::uniform_real_distribution<float> any(-1, 1);
    ThrowMotion motion;
    const double frame = 1000 / hz;
    const double opened = -16 + phase * frame;
    for (int left = static_cast<int>((opened + 320) / frame); left >= 0; --left) {
        const double ms = opened - left * frame;
        const auto hand = At(poses, ms, &RecordedPose::hand) + Vec3{any(random), any(random), any(random)} * noise;
        const auto tick = static_cast<std::uint64_t>(10'000.5 + ms);
        motion.Sample(tick, Pose{{}, hand}, left > 0, tick, At(poses, ms, &RecordedPose::eyes));
    }
    return motion.Release(static_cast<std::uint64_t>(10'000.5 + opened));
}

// Each of his ten throws leaves the hand, the way it went at its fastest and that fast.
void HisGrenades() {
    std::mt19937 random(11);
    float turned = 0, turned_again = 0;
    int runs = 0;
    for (std::size_t n = 0; n < kRecordedThrows.size(); ++n) {
        const auto name = "recorded throw " + std::to_string(n + 1);
        const auto fastest = Fastest(kRecordedThrows[n]);
        ThrowMotion motion;
        for (const auto& p : kRecordedThrows[n]) {
            if (p.ms > 0) break;
            const auto metres = [](const auto& v) { return Vec3{v[0] * .001f, v[1] * .001f, v[2] * .001f}; };
            motion.Sample(1000 + p.ms, Pose{{}, metres(p.hand)}, p.ms < 0, 1000 + p.ms, metres(p.eyes));
        }
        const auto thrown = motion.Release(1000);
        Check(thrown.has_value(), (name + " leaves the hand").c_str());
        const float off = Degrees(*thrown, fastest);
        turned += off / kRecordedThrows.size();
        const auto numbers = name + ": " + std::to_string(off) + " degrees off, " + std::to_string(Length(*thrown)) + " m/s";
        // Two of his poses are 33 ms apart, and the arm turns by up to 40 degrees from one stretch to the next. So the mean
        // of the two fastest can be half of that away from either: 19 degrees in the worst of the ten.
        Check(off < 25, (numbers + ", and must go the way of the fastest stretch").c_str());
        // The slowest of the ten reached 5.7 m/s. The game takes 6 at the most.
        Check(Length(*thrown) >= 5.2f && Length(*thrown) < 6.001f, (numbers + ", and was a firm throw").c_str());
        for (const double hz : {30., 45., 60., 72., 90., 120.}) for (int run = 0; run < 20; ++run, ++runs) {
            const auto again = Replay(kRecordedThrows[n], hz, (run + .5) / 20, .002f, random);
            const auto text = name + " at " + std::to_string(int(hz)) + " Hz, run " + std::to_string(run);
            Check(again.has_value(), (text + ": leaves the hand").c_str());
            const float now = Degrees(*again, fastest);
            turned_again += now;
            Check(now < 30 && Length(*again) >= 4.8f, (text + ": the same throw at every rate, " + std::to_string(now) + " degrees off, " + std::to_string(Length(*again)) + " m/s").c_str());
        }
    }
    // They are 7 degrees off in his poses and 5 at all rates. The mean way of the last 100 ms, which the mod took before,
    // was 14 off in his poses and refused the ninth throw, where the hand had almost stopped.
    Check(turned < 10 && turned_again / runs < 10, ("on average they go with the fastest stretch, " + std::to_string(turned) + " and " + std::to_string(turned_again / runs) + " degrees off").c_str());
}
#endif

// What the hand with a grenade does without throwing it, at 30 to 120 poses a second, for any moment of the opening.
void NoThrows() {
    struct Idle { const char* name; std::function<Vec3(double)> hand, eyes; };
    const auto still = [](double) { return Vec3{0, 1.6f, 0}; };
    const Idle idles[]{
        {"a hand at rest", [](double) { return Vec3{.2f, 1.2f, -.3f}; }, still},
        {"a hand lowered fast", [](double t) { return Vec3{.2f, static_cast<float>(1.5 - .8 * Reach(t, .3)), -.3f}; }, still},
        {"a hand put down in front", [](double t) { return Vec3{.2f, 1.2f, -.3f} + Along({0, -.8f, -.6f}, .5 * Reach(t, .4)); }, still},
        {"a slow reach", [](double t) { return Vec3{.2f, 1.2f, static_cast<float>(-.2 - .3 * Reach(t, .6))}; }, still},
        {"a run at 5 m/s", [](double t) { return Vec3{.2f, 1.2f, static_cast<float>(-.3 - 5 * t)}; },
         [](double t) { return Vec3{0, 1.6f, static_cast<float>(-5 * t)}; }},
        {"a hand on its hip while the body turns", [](double t) { return Vec3{static_cast<float>(.3 * std::cos(3 * t)), 1, static_cast<float>(-.3 * std::sin(3 * t))}; }, still},
    };
    for (const auto& idle : idles) for (const double hz : {30., 60., 72., 120.}) for (int opens = 2; opens < 40; ++opens) {
        ThrowMotion motion;
        for (int i = 0; i <= opens + 1; ++i) {
            const auto ms = static_cast<std::uint64_t>(1000.5 + i * 1000 / hz);
            motion.Sample(ms, Pose{{}, idle.hand(i / hz)}, i < opens, ms, idle.eyes(i / hz));
            Check(!motion.Release(ms), (std::string(idle.name) + " throws no grenade, at " + std::to_string(int(hz)) + " Hz").c_str());
        }
    }
    // The grenade put to the hip, over the shoulder or to the chest in a quarter of a second or more, and let go of there.
    for (const auto to : {Vec3{.2f, -.3f, .35f}, Vec3{0, .25f, .43f}, Vec3{-.45f, .1f, .2f}}) for (const double lasts : {.25, .3, .4, .6})
        for (const double hz : {30., 60., 72., 120.}) for (int later = 0; later <= 160; later += 5) {
            ThrowMotion motion;
            const int frames = static_cast<int>((lasts + .1) * hz);
            std::uint64_t ms = 0;
            for (int left = frames; left >= 0; --left) {
                const double t = lasts + later * .001 - left / hz;
                ms = static_cast<std::uint64_t>(5000.5 + t * 1000);
                motion.Sample(ms, Pose{{}, Along(to, Reach(std::max(0., t), lasts))}, left > 0, ms, Vec3{0, .4f, .3f});
            }
            Check(!motion.Release(ms), "a grenade put away is not thrown");
        }
    // One wrong pose, or a jump that stays, of any size and at any moment before the opening.
    for (const unsigned step : {8u, 14u, 33u}) for (const float size : {.05f, .1f, .2f, .4f, .8f}) for (const bool stays : {false, true})
        for (unsigned back = 0; back * step <= 200; ++back) {
            ThrowMotion motion;
            for (unsigned i = 0; i <= 30; ++i) {
                const bool wrong = stays ? i + back >= 30 : i + back == 30;
                motion.Sample(1000 + i * step, Pose{{}, {0, 0, -.0003f * i * step - (wrong ? size : 0)}}, i < 30);
            }
            Check(!motion.Release(1000 + 30 * step), "one jump of the tracking throws no grenade");
        }
}
}  // namespace

// His four throws of session S006, for which he asked for more strength, and a piece that he only lets go of.
void CargoPower() {
    using core::CargoFlight;
    Check(CargoFlight::Speed(.4f) == .4f && CargoFlight::Speed(2) == 2, "a gentle release keeps the hand's own speed");
    for (const float arm : {5.92f, 6.11f, 5.94f, 7.8f}) Check(std::abs(CargoFlight::Speed(arm) - 1.8f * arm) < .01f, "his throws go harder");
    Check(CargoFlight::Speed(8.8f) > 15.7f && CargoFlight::Speed(12) == CargoFlight::kMostSpeed, "up to about the game's own throw");
    for (float arm = 0; arm < 12; arm += .05f) {
        const float step = CargoFlight::Speed(arm + .05f) - CargoFlight::Speed(arm);
        Check(CargoFlight::Speed(arm) >= arm && step >= 0 && step < .16f, "never weaker than the arm, and with no jump in between");
    }
    const auto thrown = CargoFlight::Of({3, 0, -4});
    Check(std::abs(thrown.x - 5.4f) < .01f && thrown.y == 0 && std::abs(thrown.z + 7.2f) < .01f, "the way stays the arm's");
    Check(Length(CargoFlight::Of({})) == 0, "a still hand throws nothing");
}

int main() {
#ifdef DS2VR_WITH_REPLAYS
    HisThrows();
    HisBoxes();
#endif
    WindUps();
    LateOpenings();
#ifdef DS2VR_WITH_REPLAYS
    HisGrenades();
#endif
    NoThrows();
    constexpr Vec3 speed{1, 2, -3};
    for (const unsigned period : {10u, 20u, 30u, 40u}) {
        auto motion = MakeSwing(speed, period);
        motion.Sample(1140, Pose{}, false);
        const auto release = motion.Release(1160);
        Check(release && Length(*release - speed) < 0.001f, "the swing at opening survives finger smoothing");
        Check(!motion.Release(1119) && !motion.Release(1320), "a stale or future release is not a throw");
        motion.Sample(1160, Pose{}, true);
        Check(!motion.Release(1160), "closing again cancels a throw");
    }
    Check(!MakeSwing({0, 0, -0.8f}, 20).Release(1120), "a slow put-down stays a put-down");
    Check(!MakeSwing({0, -2, 0}, 20).Release(1120), "dropping the hand straight down is no throw");
    Check(!MakeSwing({0, 0, -30}, 20).Release(1120), "lost tracking or a snap cannot launch cargo");
    const auto fast = MakeSwing({0, 0, -9}, 20).Release(1120);
    Check(fast && std::abs(Length(*fast) - 6) < 0.001f, "speed is bounded");
    auto lost = MakeSwing(speed, 20);
    lost.Sample(1150, {}, false);
    Check(!lost.Release(1150), "losing tracking clears the release");
    for (const auto way : {Vec3{0, 0, -9}, Vec3{0, 2, -9}, Vec3{0, 0, -11.9f}, Vec3{0, 0, -12.5f}}) {
        ThrowMotion motion;
        for (unsigned i = 0; i <= 90; i += 10)
            motion.Sample(1000 + i, Pose{{}, way * (i * .001f)}, i < 90, {}, {}, ThrowMotion::Velocity::AtOpening);
        const auto release = motion.Release(1090);
        if (Length(way) > Swing::kMostSpeed) Check(!release, "faster than any arm is a jump of the tracking");
        else Check(release && Length(*release - way) < .01f, "a thrown piece leaves as fast as the hand was");
    }
    // A carried piece, one wrong pose anywhere in the last tenth of a second, and an opening.
    for (unsigned jump = 0; jump <= 100; jump += 10) {
        ThrowMotion motion;
        for (unsigned i = 0; i <= 100; i += 10)
            motion.Sample(1000 + i, Pose{{}, {0, 0, -.0003f * i - (i >= jump ? .08f : 0)}}, i < 100, {}, {}, ThrowMotion::Velocity::AtOpening);
        Check(!motion.Release(1100), "one jump of the tracking throws no cargo");
    }
    for (const auto last : {1100u, 1130u, 1350u}) {
        ThrowMotion jump;
        jump.Sample(1060, Pose{}, true);
        jump.Sample(1100, Pose{}, true);
        jump.Sample(last, Pose{{}, {0, 0, -0.22f}}, false);
        Check(!jump.Release(last), "one tracking jump, a repeated tick or a pause gives no velocity");
    }
    ThrowMotion flick;
    flick.Sample(100, Pose{}, true);
    flick.Sample(130, Pose{{}, {0, 0, -0.18f}}, true);
    flick.Sample(160, Pose{{}, {0, 0, -0.06f}}, false);
    Check(!flick.Release(160), "a reversal is not a swing");
    for (const float step : {0.0f, -0.01f}) {
        ThrowMotion reach;
        for (unsigned i = 0; i <= 10; ++i) {
            const float distance = i <= 7 ? 0.04f * i : 0.28f + step * (i - 7);
            reach.Sample(1000 + i * 10, Pose{{}, {0, 0, -distance}}, i < 10);
        }
        Check(!reach.Pending(1100), "a hand that stops or pulls back before opening does not throw");
    }
    auto invalid = MakeSwing(speed, 20);
    invalid.Sample(1140, Pose{{}, {std::numeric_limits<float>::quiet_NaN(), 0, 0}}, false);
    Check(!invalid.Release(1140), "a corrupt tracking sample is ignored");
    CargoPower();
}
