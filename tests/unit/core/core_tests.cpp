#include <cmath>
#include <cstdio>

#include "core/eyes.h"

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }
bool Near(core::Vec3 a, core::Vec3 b) { return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.z, b.z); }

// A head at `position` with eyes 64 mm apart along its own right axis.
core::EyePair Eyes(core::Quat facing, core::Vec3 position) {
    const core::Vec3 half = core::Rotate(facing, {0.032f, 0, 0});
    return {{facing, position - half}, {facing, position + half}};
}

constexpr float kHalfSqrt2 = 0.70710678f;
constexpr core::Quat kTurnedLeft90{0, kHalfSqrt2, 0, kHalfSqrt2};
constexpr core::Quat kLookingUp90{kHalfSqrt2, 0, 0, kHalfSqrt2};

void RotationFollowsOpenXrAxes() {
    const core::Vec3 forward{0, 0, -1};
    Check(Near(core::Rotate({}, forward), forward), "identity keeps forward");
    Check(Near(core::Rotate(kTurnedLeft90, forward), {-1, 0, 0}), "a left turn points forward at -X");
    Check(Near(core::Rotate(kLookingUp90, forward), {0, 1, 0}), "looking up points forward at +Y");
}

void AxesMakeARotation() {
    const core::Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
    const core::Quat turns[]{{}, kTurnedLeft90, kLookingUp90, {1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0},
                             {0.5f, -0.5f, 0.5f, 0.5f}, {0.1f, 0.7f, -0.7f, 0.1f}};
    for (const auto q : turns) {
        const auto made = core::FromAxes(core::Rotate(q, x), core::Rotate(q, y), core::Rotate(q, z));
        Check(Near(core::Rotate(made, x), core::Rotate(q, x)) && Near(core::Rotate(made, y), core::Rotate(q, y)) &&
              Near(core::Rotate(made, z), core::Rotate(q, z)), "the axes of a rotation give it back, half turns included");
    }
}

void HeadSitsBetweenTheEyes() {
    const core::Vec3 position{1, 1.7f, -2};
    const core::EyePair eyes = Eyes(kTurnedLeft90, position);
    Check(Near(core::EyeSeparation(eyes), 0.064f), "eyes are 64 mm apart");
    Check(Near(core::HeadFromEyes(eyes).position, position), "head is halfway");
    Check(Near(eyes.right.position, {1, 1.7f, -2.032f}), "after a left turn the right eye is further along -Z");
}

void ScalingKeepsTheHeadInPlace() {
    const core::EyePair eyes = Eyes(kTurnedLeft90, {1, 1.7f, -2});
    const core::EyePair twice = core::ScaleEyeSeparation(eyes, 2);
    Check(Near(core::EyeSeparation(twice), 0.128f), "scale 2 doubles the separation");
    Check(Near(core::HeadFromEyes(twice).position, core::HeadFromEyes(eyes).position), "scaling does not move the head");
    Check(Near(twice.right.position, {1, 1.7f, -2.064f}), "scaling does not swap the eyes");
    Check(Near(core::EyeSeparation(core::ScaleEyeSeparation(eyes, 0)), 0), "scale 0 is a flat image");
}

}  // namespace

int main() {
    RotationFollowsOpenXrAxes();
    AxesMakeARotation();
    HeadSitsBetweenTheEyes();
    ScalingKeepsTheHeadInPlace();
    if (failures == 0) std::printf("core: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
