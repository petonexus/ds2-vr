// Proof of the judge on pairs drawn in memory with a known disparity. Each defect is made on purpose and must be named.
#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <chrono>

#include "blocks.h"
#include "test_support.h"

namespace judge::test {
namespace {

using synthetic::Scene;

Eyes Make(const Scene& scene) { return synthetic::MakeEyes(scene); }

// The pair most tests start from, drawn once: a wall 6 px away in disparity and a box 36 px.
const Eyes& Good() {
    static const Eyes eyes = Make({});
    return eyes;
}

// Flattens everything but the rectangles in both eyes. The right eye keeps them 6 px to the left: where the wall is.
void KeepOnly(Eyes& eyes, std::vector<Rect> keep) {
    FlattenOutside(eyes.left, keep);
    for (Rect& rect : keep) rect.x0 = std::max(0, rect.x0 - 6), rect.x1 -= 6;
    FlattenOutside(eyes.right, keep);
}

void GoodPair() {
    const Eyes& eyes = Good();
    const auto start = std::chrono::steady_clock::now();
    const Verdict verdict = Pair(eyes);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("     %.0f ms for the judgement of a 1032 x 1104 pair\n", seconds * 1000);
    Expect(Outcome::Passed, verdict, "a good pair, wall at 6 px and a box at 36 px");
    Check(Near(Metric(verdict, "disparity_px_p10"), 6, 0.5), "the far disparity is read to half a pixel");
    Check(Near(Metric(verdict, "disparity_px_p90"), 36, 0.5), "the near disparity is read to half a pixel");
    Check(Metric(verdict, "cells_covered") == 24 && Metric(verdict, "good_blocks") > 500, "the good blocks cover the whole picture");
    Check(Near(Metric(verdict, "vertical_px_size"), 0, 0.2), "no vertical offset is read where there is none");

    // Every block that is kept was kept for the right disparity: a wall or a box, nothing else.
    const Matches found = MatchBlocks(ToGray(eyes.left), ToGray(eyes.right));
    double lowest = 1e9, highest = -1e9;
    for (const Match& match : found.good) lowest = std::min(lowest, match.dx), highest = std::max(highest, match.dx);
    Check(lowest > 4.5 && highest < 37.5, "no kept block lies outside the two depths");
}

void TenTextures() {
    int passed = 0;
    for (std::uint32_t seed = 1; seed <= 10; ++seed) {
        Scene scene;
        scene.seed = seed * 7919;
        scene.noise_seed = seed;
        scene.far_px = 3.0 + seed % 5;
        scene.near_px = 20.0 + 4 * seed;
        scene.noise = 1.0 + 0.5 * (seed % 4);
        const Verdict verdict = Pair(Make(scene));
        const bool exact = Near(Metric(verdict, "disparity_px_p10"), scene.far_px, 1) && Near(Metric(verdict, "disparity_px_p90"), scene.near_px, 1);
        passed += verdict.outcome == Outcome::Passed && exact;
        if (verdict.outcome != Outcome::Passed || !exact) std::printf("     seed %u: %s\n", seed, verdict.Line().c_str());
    }
    Check(passed == 10, "ten different textures, noises and depths: ten of ten pass and read their depths");
}

void EyesThatAreWrong() {
    const Eyes& good = Good();
    Eyes swapped{good.right, good.left};
    Expect(Outcome::Failed, Pair(swapped), "swapped eyes", "swapped or the depth is inverted");

    Scene inverted;
    inverted.far_px = -6, inverted.near_px = -36;
    Expect(Outcome::Failed, Pair(Make(inverted)), "inverted depth", "swapped or the depth is inverted");

    Expect(Outcome::Failed, Pair({good.left, good.left}), "the same picture in both eyes", "the same picture in both eyes");
    Scene flat;
    flat.far_px = 0, flat.near_px = 0;
    Expect(Outcome::Failed, Pair(Make(flat)), "nearly the same picture, only the noise differs", "the same picture in both eyes");

    const Picture black = synthetic::Solid(good.left.width, good.left.height, 0);
    Expect(Outcome::Failed, Pair({black, good.right}), "left eye black", "left eye is black");
    Expect(Outcome::Failed, Pair({good.left, black}), "right eye black", "right eye is black");
    Expect(Outcome::Unknown, Pair({black, black}), "both eyes black", "both eyes are dark");
    const Picture dim = synthetic::Solid(good.left.width, good.left.height, 2);
    Expect(Outcome::Unknown, Pair({dim, dim}), "both eyes nearly black", "both eyes are dark");

    // Equal pictures are the same picture even when there is nothing in them to measure.
    const Picture grey = synthetic::Solid(good.left.width, good.left.height, 128);
    Expect(Outcome::Failed, Pair({grey, grey}), "two flat grey pictures, the same", "the same picture in both eyes");

    Scene tiny;
    tiny.width = 100, tiny.height = 100;
    Expect(Outcome::Unknown, Pair(Make(tiny)), "pictures of 100 x 100", "too small");
    Expect(Outcome::Unknown, Pair({good.left, synthetic::Solid(500, 500, 100)}), "eyes of two sizes", "not the same size");
    Expect(Outcome::Unknown, Pair({good.left, Picture{}}), "a missing picture", "empty or unreadable");
}

void FrozenPicture() {
    const Eyes& now = Good();
    Scene before;
    before.seed = 99;
    const Eyes moved = Make(before);
    Expect(Outcome::Failed, Pair(now, std::nullopt, &now), "both eyes the same as before", "picture is frozen");
    Expect(Outcome::Failed, Pair(now, std::nullopt, &(const Eyes&)Eyes{now.left, moved.right}), "only the left eye the same as before", "left eye is frozen");
    Expect(Outcome::Failed, Pair(now, std::nullopt, &(const Eyes&)Eyes{moved.left, now.right}), "only the right eye the same as before", "right eye is frozen");
    Expect(Outcome::Passed, Pair(now, std::nullopt, &moved), "a view that moved since the one before");
}

// The left picture of another scene, flat but for three patches.
Picture other_left() {
    Scene other;
    other.seed = 4242;
    Eyes eyes = Make(other);
    FlattenOutside(eyes.left, {{100, 100, 260, 290}, {600, 200, 760, 390}, {200, 700, 360, 890}});
    return eyes.left;
}

// A real defect: bright blobs cover one eye. Either the eye is much brighter, or the two show different things.
void BlobsInOneEye() {
    Eyes covered = Good();
    BrightenBlobs(covered.right, 160);
    const Verdict bright = Pair(covered);
    Expect(Outcome::Failed, bright, "bright blobs over the right eye", "one eye is much brighter: the right");
    Check(Metric(bright, "brightness_ratio") > 1.4, "and the ratio of the two eyes says so, " + std::to_string(Metric(bright, "brightness_ratio")));
    covered = Good();
    BrightenBlobs(covered.left, 160);
    Expect(Outcome::Failed, Pair(covered), "bright blobs over the left eye", "one eye is much brighter: the left");
    covered = Good();
    BrightenBlobs(covered.right, 40);
    const Verdict faint = Pair(covered);
    Expect(Outcome::Passed, faint, "faint blobs over the right eye, 1.2 times as bright or less");
    Check(Metric(faint, "brightness_ratio") > 1.1 && Metric(faint, "brightness_ratio") < 1.25, "the ratio is not far under the limit, " + std::to_string(Metric(faint, "brightness_ratio")));

    // The same brightness, but another wall and another box: detail in both eyes and nothing of one in the other.
    Scene other;
    other.seed = 4242;
    const Verdict different = Pair({Good().left, Make(other).right});
    Expect(Outcome::Failed, different, "a different picture in each eye, as bright as the other", "do not show the same thing");
    Check(Metric(different, "beyond_blocks") < 5, "and nothing of it is found nearer than the search reaches either");

    // A wall up close fills the view: both eyes show it, further apart than the search reaches. That is no defect of the
    // eyes, and nothing can be measured in it.
    Scene wall;
    wall.far_px = 280, wall.near_px = 300;  // the search reaches 22% of the width either way: 227 px of 1032
    const Verdict blocked = Pair(Make(wall));
    Expect(Outcome::Unknown, blocked, "a wall nearer than the search reaches", "nearer than the judge measures");
    Check(Metric(blocked, "beyond_blocks") > 10 * Metric(blocked, "good_blocks"), "its patches are found again, beyond the reach");

    // Detail in one eye alone says nothing of the other: it is not enough to call them different.
    const Picture flat = synthetic::Solid(1032, 1104, 128);
    Expect(Outcome::Unknown, Pair({Good().left, flat}), "detail in the left eye and none in the right", "too little to measure");
    Expect(Outcome::Unknown, Pair({flat, Good().right}), "detail in the right eye and none in the left", "too little to measure");

    // Little detail in one eye, and unlike the other eye's: too little to say that the eyes differ.
    Eyes sparse{other_left(), Good().right};
    Expect(Outcome::Unknown, Pair(sparse), "a few patches of detail in the left eye, none of them in the right", "too little to measure");

    // A menu in the dark has no detail to find, and is not judged by its brightness.
    const Picture dark = synthetic::Solid(1032, 1104, 9), less_dark = synthetic::Solid(1032, 1104, 13);
    Expect(Outcome::Unknown, Pair({dark, less_dark}), "two flat dark pictures, one 1.4 times the other", "too little to measure");
}

// Brightness is compared where the two lenses see the same part of the world, not over the whole picture.
void SharedView() {
    const Lens wide{2.0, 0.5, 0.5, 2.0};  // each eye sees 4 times as much on its outer side: 40% of each picture is shared
    Eyes eyes = Good();
    for (int y = 0; y < eyes.left.height; ++y) std::fill_n(eyes.left.rgb.begin() + static_cast<std::ptrdiff_t>(y) * eyes.left.width * 3, 618 * 3, std::uint8_t{255});
    const Verdict whole = Pair(eyes);
    Expect(Outcome::Failed, whole, "a left eye white where the right cannot see, taken whole", "one eye is much brighter");
    const Verdict shared = Pair(eyes, wide);
    Check(!Says(shared, "much brighter"), "the same pair with the lenses given is not called much brighter");
    Check(Near(Metric(shared, "brightness_ratio"), 1.0, 0.1), "because the shared view is as bright in both, " + std::to_string(Metric(shared, "brightness_ratio")));
}

// A third of the picture in front of the screen, a third on it and a third behind: no order of depth to speak of.
void MixedDepth() {
    const Eyes& in_front = Good();
    Scene screen;
    screen.far_px = 0, screen.near_px = 0;
    const Eyes on_the_screen = Make(screen);
    Scene behind;
    behind.far_px = -6, behind.near_px = -36;
    const Eyes behind_it = Make(behind);
    const auto mix = [&](const Eyes& right_third) {
        Eyes mixed = in_front;
        for (int eye = 0; eye < 2; ++eye) {
            Picture& out = eye ? mixed.right : mixed.left;
            const Picture& middle = eye ? on_the_screen.right : on_the_screen.left;
            const Picture& last = eye ? right_third.right : right_third.left;
            for (int y = 0; y < out.height; ++y) {
                for (int x = out.width / 3; x < out.width; ++x) {
                    const Picture& from = x < 2 * out.width / 3 ? middle : last;
                    for (int c = 0; c < 3; ++c) out.rgb[(static_cast<std::size_t>(y) * out.width + x) * 3 + c] = from.rgb[(static_cast<std::size_t>(y) * out.width + x) * 3 + c];
                }
            }
        }
        return mixed;
    };
    Expect(Outcome::Unknown, Pair(mix(behind_it)), "a third in front, a third on the screen, a third behind", "order of depth is not clear");
    // Open ground: a third near, and the rest so far away that both eyes see it at the same place.
    const Verdict open = Pair(mix(on_the_screen));
    Expect(Outcome::Passed, open, "a third in front and the rest far away", "good blocks");
    Check(Metric(open, "depth_in_front") < 0.5, "with less than half of it in front");
}

void VerticalOffset() {
    Scene scene;
    scene.vertical_px = 5;
    Expect(Outcome::Failed, Pair(Make(scene)), "right eye 5 px lower at 1032 wide", "do not line up vertically");
    scene.vertical_px = -5;
    Expect(Outcome::Failed, Pair(Make(scene)), "right eye 5 px higher", "do not line up vertically");
    scene.vertical_px = 1.2;
    const Verdict slight = Pair(Make(scene));
    Expect(Outcome::Passed, slight, "right eye 1.2 px lower: under the 2 px allowed");
    Check(Near(Metric(slight, "vertical_px_size"), 1.2, 0.3), "and read as about 1.2 px");
    scene.width = 516, scene.height = 552, scene.far_px = 3, scene.near_px = 18;
    scene.vertical_px = 1.6;
    Expect(Outcome::Failed, Pair(Make(scene)), "at half the width 1.6 px is more than the 1 px allowed", "do not line up vertically");
    scene.vertical_px = 0.5;
    Expect(Outcome::Passed, Pair(Make(scene)), "at half the width 0.5 px is under it");
}

void NothingToMeasure() {
    Scene flat;
    flat.detail = 0.05;
    Expect(Outcome::Unknown, Pair(Make(flat)), "a nearly flat wall", "too little to measure");

    // Vertical stripes look the same at every period: where a patch is cannot be said.
    Eyes stripes{synthetic::Solid(1032, 1104, 0), synthetic::Solid(1032, 1104, 0)};
    for (int eye = 0; eye < 2; ++eye) {
        Picture& picture = eye ? stripes.right : stripes.left;
        for (int y = 0; y < picture.height; ++y) {
            for (int x = 0; x < picture.width; ++x) {
                const int level = synthetic::Level(128 + 70 * std::sin(2 * 3.14159265 * (x + (eye ? 6 : 0)) / 24) + (x * 7 + y * 13) % 5);
                for (int c = 0; c < 3; ++c) picture.rgb[(static_cast<std::size_t>(y) * picture.width + x) * 3 + c] = static_cast<std::uint8_t>(level);
            }
        }
    }
    Expect(Outcome::Unknown, Pair(stripes), "stripes that repeat every 24 px", "too little to measure");

    // Detail in two cells only, though a great deal of it.
    Eyes corner = Good();
    KeepOnly(corner, {{0, 0, 250, 360}});
    const Verdict few_cells = Pair(corner);
    Expect(Outcome::Unknown, few_cells, "detail in two cells only", "too little to measure");
    Check(Metric(few_cells, "good_blocks") >= 40 && Metric(few_cells, "cells_covered") < 5, "it has the blocks, not the cells");

    // Detail in eight cells, but only two blocks in each. Blocks are 32 px wide and tall, on a grid that starts at 4, 8.
    Eyes patches = Good();
    std::vector<Rect> keep;
    for (int cell = 0; cell < 8; ++cell) keep.push_back({4 + 129 * cell / 32 * 32, 8 + 368 * (cell % 3) / 32 * 32, 68 + 129 * cell / 32 * 32, 40 + 368 * (cell % 3) / 32 * 32});
    KeepOnly(patches, keep);
    const Verdict few_blocks = Pair(patches);
    Expect(Outcome::Unknown, few_blocks, "detail in eight small patches", "too little to measure");
    Check(Metric(few_blocks, "good_blocks") < 40 && Metric(few_blocks, "cells_covered") >= 5, "it has the cells, not the blocks");
}

// The lenses sit off-centre: left eye seeing 1.1 to its left and 0.9 to its right, the right eye the other way round.
// Everything the left eye sees is then 0.1 of the width further right than in the right eye.
void Lenses() {
    const Lens outward{1.1, 0.9, 0.9, 1.1}, inward{0.9, 1.1, 1.1, 0.9};
    Scene scene;
    scene.lens_px = 0.1 * scene.width;
    Expect(Outcome::Passed, Pair(Make(scene), outward), "a good pair through lenses that add 0.1 of the width", "good blocks");

    Scene inverted = scene;
    inverted.far_px = -6, inverted.near_px = -36;
    Expect(Outcome::Passed, Pair(Make(inverted)), "the lens offset hides inverted depth when the lens is not given");
    Expect(Outcome::Failed, Pair(Make(inverted), outward), "but not when it is", "swapped or the depth is inverted");

    Scene crossed;
    crossed.lens_px = -0.1 * crossed.width;
    Expect(Outcome::Failed, Pair(Make(crossed)), "lenses that subtract 0.1 look inverted when the lens is not given", "swapped");
    Expect(Outcome::Passed, Pair(Make(crossed), inward), "and are good when it is");

    Scene one_camera = scene;
    one_camera.far_px = 0, one_camera.near_px = 0;
    Expect(Outcome::Failed, Pair(Make(one_camera), outward), "one camera drawn through both lenses: no depth between the eyes", "the same picture");
    one_camera.lens_px = 0;
    Expect(Outcome::Failed, Pair(Make(one_camera), outward), "one picture in both eyes, whatever the lenses are said to be", "the same picture");
}

// Good blocks whose disparity is neither the wall's nor the box's.
int Wrong(const Eyes& eyes) {
    const Matches found = MatchBlocks(ToGray(eyes.left), ToGray(eyes.right));
    return static_cast<int>(std::count_if(found.good.begin(), found.good.end(), [](const Match& m) { return m.dx < 4.5 || m.dx > 37.5; }));
}

// Pastes a copy of a square of the picture somewhere else, with its levels squeezed into 128 +- `range`: the smaller
// the range, the worse the copy matches its twin.
void PasteCopy(Picture& picture, int from_x, int from_y, int to_x, int to_y, int range, int tall = 160) {
    for (int y = 0; y < tall; ++y) {
        for (int x = 0; x < 160; ++x) {
            for (int c = 0; c < 3; ++c) {
                const int from = picture.rgb[(static_cast<std::size_t>(from_y + y) * picture.width + from_x + x) * 3 + c];
                picture.rgb[(static_cast<std::size_t>(to_y + y) * picture.width + to_x + x) * 3 + c] =
                    static_cast<std::uint8_t>(128 + std::clamp(from - 128, -range, range));
            }
        }
    }
}

// A patch pasted in a second place has two twins in the other picture, and the copy's one is at the wrong disparity.
// None of them may be believed: the patch itself can be found in more than one place, or the way back leads elsewhere.
void Decoys() {
    Check(Wrong(Good()) == 0, "in a clean pair every good block has the disparity of the wall or of the box");
    Eyes copy_in_left = Good();
    PasteCopy(copy_in_left.left, 700, 850, 520, 850, 255);
    Check(Wrong(copy_in_left) == 0, "an exact copy in the left picture is not believed at the wrong disparity");
    // A copy that matches its twin well, but clearly worse than the patch it was copied from: the way back from the
    // twin leads to the original, and not to the copy.
    int wrong = 0;
    for (const int range : {8, 12, 14, 16, 18, 20, 22, 25}) {
        Eyes worse_copy = Good();
        PasteCopy(worse_copy.left, 700, 380, 520, 380, range, 640);
        wrong += Wrong(worse_copy);
    }
    Check(wrong == 0, "a copy that matches worse than the original, at eight degrees, is not believed at the wrong disparity");
    Eyes copy_in_right = Good();
    PasteCopy(copy_in_right.right, 700, 850, 860, 850, 255);
    Check(Wrong(copy_in_right) == 0, "an exact copy in the right picture is not believed at the wrong disparity");

    // The box 2 px beyond the farthest the judge looks: what is there must not be taken for the nearest it can see.
    Scene beyond;
    beyond.near_px = 234;
    Check(Wrong(Make(beyond)) == 0, "a box nearer than the judge looks leaves no block at the edge of its reach");
}

}  // namespace

void PairTests() {
    GoodPair();
    TenTextures();
    EyesThatAreWrong();
    FrozenPicture();
    BlobsInOneEye();
    SharedView();
    MixedDepth();
    VerticalOffset();
    NothingToMeasure();
    Lenses();
    Decoys();
}

}  // namespace judge::test

int main(int argc, char** argv) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto start = std::chrono::steady_clock::now();
    const auto lap = [&](const char* group) {
        std::printf("     %s: %.1f s so far\n", group, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    };
    judge::test::PairTests();
    lap("pairs");
    judge::test::SameTests();
    lap("same");
    judge::test::SharpTests();
    lap("sharpness");
    judge::test::TurnTests();
    lap("turns");
    judge::test::CommandTests(argc > 1 ? argv[1] : "judge.exe");
    lap("command line");
    const int failures = judge::test::Failures();
    std::printf(failures ? "judge: %d checks failed\n" : "judge: all passed\n", failures);
    return failures ? 1 : 0;
}
