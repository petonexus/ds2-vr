// A reach belongs to a player, not to a room, frame cadence or particular controllers.
#include "core/fit.h"
#include "core/measure_arms.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

namespace {

using namespace core;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "arm reach: %s\n", why);
    std::exit(1);
}

constexpr EyePair kEyes{{{}, {-.03f, 0, 0}}, {{}, {.03f, 0, 0}}};
constexpr Grips kHands{Pose{{}, {-.6f, -.2f, .02f}}, Pose{{}, {.8f, -.22f, .04f}}};

void SamePlayer() {
    for (const unsigned dt : {8u, 11u, 14u, 33u, 100u}) {
        MeasureArms measurement;
        Check(!measurement.Follow(90, kEyes, kHands, true) && !measurement.active(), "no automatic learning");
        measurement.Start(100);
        // Facing right in a different room, with a little jitter.
        const Quat facing{0, -.70710678f, 0, .70710678f};
        const auto world = [&](Vec3 v) { return Pose{facing, Rotate(facing, v) + Vec3{3, 1.3f, 2}}; };
        const EyePair eyes{world(kEyes.left.position), world(kEyes.right.position)};
        std::optional<ArmReach> result;
        for (unsigned t = 100; t < 1600; t += dt) {
            auto hands = kHands;
            for (auto& hand : hands) {
                hand->position.x += (t / dt) % 2 ? .009f : -.009f;
                hand = world(hand->position);
            }
            if (auto sample = measurement.Follow(t, eyes, hands, true)) {
                Check(!result && t >= 1100 && t < 1100 + dt, "exactly one result after a second");
                result = sample;
            }
        }
        Check(result == ArmReach{{60, 80}} && !measurement.active(), "both spans relative to the head");
        Check(result->OutCm(0) == 36 && result->OutCm(1) == 48 && result->OutCm(0, true) == 31 &&
              result->OutCm(1, true) == 40, "different sides can relax independently");
    }
}

void FreshWindow() {
    using Step = MeasureArms::Step;
    const auto restart = [](auto interrupt) {
        MeasureArms measurement;
        measurement.Start(0);
        for (unsigned t = 0; t <= 900; t += 50) Check(!measurement.Follow(t, kEyes, kHands, true), "not yet steady");
        interrupt(measurement);
        for (unsigned t = 1050; t < 2050; t += 50) Check(!measurement.Follow(t, kEyes, kHands, true), "no stale samples");
        Check(measurement.Follow(2050, kEyes, kHands, true) == ArmReach{{60, 80}}, "the fresh pose wins");
    };
    restart([](MeasureArms&) {});  // frame gap
    for (const auto side : {0u, 1u}) {
        for (const Vec3 invalid : {Vec3{0, 0, 0}, {1.3f, -.2f, 0}, {.75f, -.6f, 0}, {.75f, .25f, 0}, {.75f, -.2f, .45f},
                                   {.75f, -.2f, -.45f}, {std::numeric_limits<float>::quiet_NaN(), 0, 0}}) {
            restart([&](MeasureArms& m) {
                auto hands = kHands;
                hands[side]->position = invalid;
                if (side == 0) hands[side]->position.x *= -1;
                Check(!m.Follow(1000, kEyes, hands, true) && m.step() == Step::Spread, "implausible pose ignored");
            });
        }
        restart([&](MeasureArms& m) {
            auto hands = kHands;
            hands[side].reset();
            Check(!m.Follow(1000, kEyes, hands, true) && m.step() == Step::Tracking, "missing grip");
        });
    }
    restart([](MeasureArms& m) { Check(!m.Follow(1000, {}, kHands, true), "missing headset"); });
    restart([](MeasureArms& m) { Check(!m.Follow(1000, kEyes, kHands, false), "finger still on the button"); });
    restart([](MeasureArms& m) {
        auto hands = kHands;
        hands[1]->position.y += .08f;
        Check(!m.Follow(1000, kEyes, hands, true), "still raising an arm");
    });
    MeasureArms m;
    m.Start(0);
    for (unsigned t = 0; t <= 15'000; t += 100) Check(!m.Follow(t, kEyes, {}, true), "missing hands never saved");
    Check(!m.active() && m.step() == Step::Expired, "a fresh click is required after timeout");
    m.Start(200);
    Check(!m.Follow(199, kEyes, kHands, true) && !m.active(), "clock reversal cancels");
}

void ClearOfCargo() {
    MeasureArms m;
    m.Start(0);
    Grips hands{Pose{{}, {-.48f, -.38f, .18f}}, Pose{{}, {.40f, -.38f, .18f}}};
    for (unsigned t = 0; t <= 1200; t += 20) {
        Check(!m.Follow(t, kEyes, hands, true), "no calibration in the cargo list zone");
        Check(m.step() == MeasureArms::Step::Tracking, "ask to bring both hands forward");
    }
    for (auto& hand : hands) hand->position.z = .05f;
    for (unsigned t = 1220; t < 2220; t += 20) Check(!m.Follow(t, kEyes, hands, true), "fresh sample after leaving the list zone");
    Check(m.Follow(2220, kEyes, hands, true) == ArmReach{{48, 40}}, "the smallest reach still works in front of the hip");
}

void Profiles() {
    for (int left = 40; left <= 105; ++left) {
        const ArmReach reach{{left, 145 - left}};
        for (const auto side : {0u, 1u}) {
            const int enter = reach.OutCm(side), stay = reach.OutCm(side, true);
            Check(enter > 35 && enter < reach.cm[side] && stay <= enter - 5, "bent elbows and a margin to relax");
        }
        Fit f;
        f.SetArmReach(reach);
        f.Player().guided = true;
        f.SetLanguage(UiLanguage::Portuguese);
        Check(Fit::FromJson(f.Json()) == f, "profile round trip");
        f.SetArmReach({});
        Check(f.Json().find("arm_reach_cm") == std::string::npos, "default removes measurement");
    }
    for (auto invalid : {"null", "false", "55", "[]", "[60]", "[45,60,80]", "[70,39]", "[60.5,82]", "[99,106]",
                         "[1e10,60]", R"([80,"52"])", "[null,80]", "[40,true]"}) {
        auto fit = Fit::FromJson(std::string(R"({"version":4,"camera_height_cm":4,"arm_reach_cm":)") + invalid + "}");
        Check(fit && !fit->arm_reach().measured() && fit->Get(FitKey::CameraHeight) == 4, "a bad pair damages neither side nor the fit");
        Check(fit->arm_reach().OutCm(0) == 45 && fit->arm_reach().OutCm(1, true) == 38, "legacy activation and release");
    }
}

}  // namespace

int main() {
    SamePlayer();
    FreshWindow();
    ClearOfCargo();
    Profiles();
    std::puts("measure arms: ok");
}
