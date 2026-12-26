#include "core/hand_smoothing.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {

using core::HandSmoother;
using core::Pose;

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

Pose At(float x, core::Quat orientation = {}) { return {orientation, {x, 1.10f, -0.30f}}; }

constexpr double kFrame = 1.0 / 60.0;

void TestFirstSample() {
    HandSmoother smoother(core::kMediumSmoothing);
    Pose pose = At(0.20f, {0.0f, 0.0f, 0.0f, 2.0f});
    Require(smoother.Step(1.0, &pose), "a sample is taken");
    Require(pose.position.x == 0.20f && pose.position.y == 1.10f && pose.orientation.w == 1.0f,
            "the first sample passes unchanged, its rotation made a unit one");
}

void TestStillHandIsSteadied() {
    HandSmoother smoother(core::kMediumSmoothing);
    Pose first = At(0.20f);
    smoother.Step(1.0, &first);
    // A still hand with 2 mm of tracking noise: the output moves far less than the input.
    double in_path = 0.0, out_path = 0.0;
    float last_in = 0.20f, last_out = 0.20f;
    for (int i = 1; i <= 120; ++i) {
        const float noisy = 0.20f + (i % 2 == 0 ? 0.002f : -0.002f);
        Pose pose = At(noisy);
        smoother.Step(1.0 + i * kFrame, &pose);
        in_path += std::fabs(noisy - last_in);
        out_path += std::fabs(pose.position.x - last_out);
        last_in = noisy;
        last_out = pose.position.x;
    }
    Require(out_path < 0.25 * in_path, "the tremor of a still hand is damped to under a quarter");
}

void TestSwingIsFollowed() {
    HandSmoother smoother(core::kMediumSmoothing);
    Pose pose = At(0.20f);
    smoother.Step(1.0, &pose);
    float x = 0.20f, out = 0.0f;
    for (int i = 1; i <= 15; ++i) {  // 4 m/s for a quarter of a second
        x += 4.0f / 60.0f;
        pose = At(x);
        smoother.Step(1.0 + i * kFrame, &pose);
        out = pose.position.x;
    }
    Require(std::fabs(x - out) < 0.04f, "a swing at 4 m/s is followed, with a lag under 4 cm");
}

void TestRotationIsWeighed() {
    HandSmoother smoother(core::kMediumSmoothing);
    Pose pose = At(0.20f);
    smoother.Step(1.0, &pose);
    const core::Quat turned{0.0f, 0.2588190f, 0.0f, 0.9659258f};  // 30 degrees about the vertical, in one frame
    pose = At(0.20f, turned);
    smoother.Step(1.0 + kFrame, &pose);
    Require(pose.orientation.y > 0.0f && pose.orientation.y < turned.y,
        "a sudden turn is weighed: between the old and the new");
    const float length = std::sqrt(pose.orientation.x * pose.orientation.x + pose.orientation.y * pose.orientation.y +
                                   pose.orientation.z * pose.orientation.z + pose.orientation.w * pose.orientation.w);
    Require(std::fabs(length - 1.0f) < 1e-5f, "and stays a unit rotation");

    // The same turn with its signs flipped is the same rotation: the filter takes the short way, to the same result.
    const core::Quat weighed = pose.orientation;
    HandSmoother other(core::kMediumSmoothing);
    Pose start = At(0.20f);
    other.Step(1.0, &start);
    pose = At(0.20f, {0.0f, -turned.y, 0.0f, -turned.w});
    other.Step(1.0 + kFrame, &pose);
    Require(std::fabs(pose.orientation.y - weighed.y) < 1e-5f && std::fabs(pose.orientation.w - weighed.w) < 1e-5f,
            "a rotation given with its signs flipped is weighed the same, not turned the long way round");
}

void TestTimeRules() {
    HandSmoother smoother(core::kMediumSmoothing);
    Pose pose = At(0.20f);
    smoother.Step(1.0, &pose);
    pose = At(0.30f);
    smoother.Step(1.0 + kFrame, &pose);
    const Pose last = pose;

    pose = At(0.90f);
    Require(smoother.Step(1.0 + kFrame, &pose) && pose.position.x == last.position.x &&
        pose.orientation.w == last.orientation.w,
            "the same time again gives the same output");
    pose = At(0.90f);
    Require(smoother.Step(1.0 + kFrame - 0.05, &pose) && pose.position.x == last.position.x,
            "a short step back (50 ms) gives the last output, with no jump to the raw pose");

    pose = At(5.0f);
    smoother.Step(1.0 + kFrame + 0.25, &pose);
    Require(pose.position.x == 5.0f, "a gap over 200 ms starts the filter over");
    pose = At(7.0f);
    smoother.Step(0.5, &pose);
    Require(pose.position.x == 7.0f, "a long step back starts the filter over");

    pose = At(8.0f);
    smoother.Reset();
    smoother.Step(3.0, &pose);
    Require(pose.position.x == 8.0f, "after a reset the next sample passes unchanged");
    pose = At(9.0f);
    smoother.Step(3.0 + kFrame, &pose);
    Require(pose.position.x > 8.0f && pose.position.x < 9.0f, "and the filter works again from it");
}

void TestRefusals() {
    HandSmoother smoother(core::kMediumSmoothing);
    Pose pose = At(0.20f);
    smoother.Step(1.0, &pose);
    Pose nan = At(std::nanf(""));
    Require(!smoother.Step(1.0 + kFrame, &nan) && std::isnan(nan.position.x),
        "a position that is not a number is refused and left alone");
    Pose bad_turn = At(0.20f, {std::nanf(""), 0.0f, 0.0f, 1.0f});
    Require(!smoother.Step(1.0 + kFrame, &bad_turn), "so is a rotation that is not a number");
    Pose none = At(0.20f, {0.0f, 0.0f, 0.0f, 0.0f});
    Require(!smoother.Step(1.0 + kFrame, &none) && none.orientation.w == 0.0f, "and a rotation of nothing");
    Require(!smoother.Step(1.0, nullptr), "and no pose");
    pose = At(0.30f);
    Require(smoother.Step(1.0 + kFrame, &pose) && pose.position.x > 0.20f && pose.position.x < 0.30f,
            "a refusal does not disturb the filter");
}

void TestHeavierDampsMore() {
    HandSmoother light(core::kLightSmoothing), heavy(core::kHeavySmoothing);
    Pose a = At(0.0f), b = At(0.0f);
    light.Step(1.0, &a);
    heavy.Step(1.0, &b);
    a = At(0.01f);
    b = At(0.01f);
    light.Step(1.0 + kFrame, &a);
    heavy.Step(1.0 + kFrame, &b);
    Require(b.position.x < a.position.x && a.position.x < 0.01f,
        "the heavy preset weighs a small step more than the light one");
}

}  // namespace

int main() {
    TestFirstSample();
    TestStillHandIsSteadied();
    TestSwingIsFollowed();
    TestRotationIsWeighed();
    TestTimeRules();
    TestRefusals();
    TestHeavierDampsMore();
    std::cout << "[PASS] A still hand is steadied, a swing is followed, and gaps start the filter over.\n";
}
