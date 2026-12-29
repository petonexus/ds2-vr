// Proof of the judgement of a frame drawn with no distance between the eyes: where it differs, and what is only noise.
#include "test_support.h"

namespace judge::test {
namespace {

using synthetic::Scene;

// One camera for both eyes: the pictures differ by their noise alone.
Scene OneCamera(std::uint32_t noise_seed = 0) {
    Scene scene;
    scene.far_px = 0, scene.near_px = 0;
    scene.noise_seed = noise_seed;
    return scene;
}

void Matching() {
    const Eyes control = synthetic::MakeEyes(OneCamera(5));
    const Eyes now = synthetic::MakeEyes(OneCamera());
    const Verdict verdict = Same(now, &control);
    Expect(Outcome::Passed, verdict, "both eyes the same but for noise, with a control", "match");
    Check(Metric(verdict, "tiles_over") == 0 && Metric(verdict, "limit") < 4, "no tile is over a limit of a few levels");

    Expect(Outcome::Passed, Same(now), "the same without a control: they match tightly enough to say so");
}

void WhereTheyDiffer() {
    const Eyes control = synthetic::MakeEyes(OneCamera(5));
    Eyes now = synthetic::MakeEyes(OneCamera());
    Brighten(now.left, {800, 100, 960, 240}, 25);
    const Verdict top_right = Same(now, &control);
    Expect(Outcome::Failed, top_right, "a region of the left eye 25 levels brighter, in the top right", "top right");
    const double x = Metric(top_right, "x"), y = Metric(top_right, "y");
    Check(x >= 768 && x < 960 && y >= 64 && y < 256, "and the worst tile is on it, at " + std::to_string(static_cast<int>(x)) + ", " + std::to_string(static_cast<int>(y)));
    Check(Metric(top_right, "left_minus_right") > 15, "left minus right says that the left eye is the brighter");

    now = synthetic::MakeEyes(OneCamera());
    Brighten(now.right, {100, 850, 300, 1000}, 25);
    const Verdict bottom_left = Same(now, &control);
    Expect(Outcome::Failed, bottom_left, "a region of the right eye brighter, in the bottom left", "bottom left");
    Check(Metric(bottom_left, "left_minus_right") < -15, "left minus right says that the right eye is the brighter");

    now = synthetic::MakeEyes(OneCamera());
    Scene shifted = OneCamera();
    shifted.far_px = 3, shifted.near_px = 3;
    Expect(Outcome::Failed, Same(synthetic::MakeEyes(shifted), &control), "the right eye 3 px to the side", "the eyes differ");
}

void NoisyControl() {
    Scene loud = OneCamera(5);
    loud.noise = 40;
    const Eyes control = synthetic::MakeEyes(loud);
    const Eyes now = synthetic::MakeEyes(OneCamera());
    Expect(Outcome::Unknown, Same(now, &control), "a control whose eyes differ by their noise alone, hard", "too noisy");

    Eyes lit = synthetic::MakeEyes(OneCamera());
    Brighten(lit.left, {600, 600, 1000, 1000}, 90);
    Expect(Outcome::Failed, Same(lit, &control), "a large light in one eye only, far above even that noise", "bottom right");

    // A third of the control's tiles are wild: it says nothing about this scene.
    Eyes unstable = synthetic::MakeEyes(OneCamera(5));
    Brighten(unstable.left, {0, 0, 1032, 380}, 50);
    Expect(Outcome::Unknown, Same(now, &unstable), "a control that differs in a third of the picture by itself", "too unstable");
}

// The middle and the median deviation of the control are what count: a few wild tiles in it, which flicker in the pair
// as well, move neither, and are not judged. A mean and three sigmas would be so wide that the real defect hides.
void FlickeringRegion() {
    const std::vector<Rect> flicker{{100, 100, 420, 420}};
    Eyes control = synthetic::MakeEyes(OneCamera(5));
    Brighten(control.left, flicker[0], 60);
    Eyes now = synthetic::MakeEyes(OneCamera());
    Brighten(now.left, flicker[0], 58);
    Expect(Outcome::Passed, Same(now, &control), "a region that differs in the control and in the pair alike is not judged");
    Brighten(now.left, {700, 880, 860, 1040}, 25);
    const Verdict verdict = Same(now, &control);
    Expect(Outcome::Failed, verdict, "and a real defect elsewhere is still found", "bottom right");
    Check(Metric(verdict, "tiles_ignored") > 10 && Metric(verdict, "limit") < 5, "with the flicker ignored and a small limit");
}

void WithoutControl() {
    Eyes now = synthetic::MakeEyes(OneCamera());
    Brighten(now.left, {800, 100, 960, 240}, 8);
    Expect(Outcome::Unknown, Same(now), "a difference of 8 levels with no control to say whether it is noise", "no control");
    Brighten(now.left, {800, 100, 960, 240}, 40);
    Expect(Outcome::Failed, Same(now), "a difference of 48 levels is no noise of any scene", "top right");
}

void NothingToCompare() {
    Scene flat = OneCamera();
    flat.detail = 0.02;
    Expect(Outcome::Unknown, Same(synthetic::MakeEyes(flat)), "two flat pictures match, which proves nothing", "too little detail");

    const Eyes good = synthetic::MakeEyes(OneCamera());
    const Picture black = synthetic::Solid(good.left.width, good.left.height, 0);
    Expect(Outcome::Failed, Same({black, good.right}), "left eye black", "left eye is black");
    Expect(Outcome::Unknown, Same({black, black}), "both eyes black match, which proves nothing", "both eyes are dark");

    Scene other = OneCamera();
    other.width = 516, other.height = 552;
    const Eyes small = synthetic::MakeEyes(other);
    Expect(Outcome::Unknown, Same(good, &small), "a control of another size", "not the size");
}

}  // namespace

void SameTests() {
    Matching();
    WhereTheyDiffer();
    NoisyControl();
    FlickeringRegion();
    WithoutControl();
    NothingToCompare();
}

}  // namespace judge::test
