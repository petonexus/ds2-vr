// Proof of the sharpness numbers: a blurred picture scores lower, only the middle counts, and the eyes are told apart.
#include "sharp.h"

#include "test_support.h"

namespace judge::test {
namespace {

// Every pixel becomes the mean of the 3 x 3 around it, `times` times over: the same picture, less sharp.
Picture Blurred(const Picture& picture, int times = 1) {
    Picture now = picture;
    for (int step = 0; step < times; ++step) {
        Picture next = now;
        for (int y = 0; y < now.height; ++y) {
            for (int x = 0; x < now.width; ++x) {
                for (int c = 0; c < 3; ++c) {
                    int total = 0;
                    for (int dy = -1; dy <= 1; ++dy) {
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int u = std::clamp(x + dx, 0, now.width - 1), v = std::clamp(y + dy, 0, now.height - 1);
                            total += now.rgb[(static_cast<std::size_t>(v) * now.width + u) * 3 + c];
                        }
                    }
                    next.rgb[(static_cast<std::size_t>(y) * now.width + x) * 3 + c] = static_cast<std::uint8_t>((total + 4) / 9);
                }
            }
        }
        now = std::move(next);
    }
    return now;
}

const Eyes& Good() {
    static const Eyes eyes = synthetic::MakeEyes({});
    return eyes;
}

Sharpness Whole(const Picture& picture) { return MeasureSharpness(picture, 0, 1); }

Verdict Said(const Sharpness& left, const Sharpness& right) {
    Verdict verdict{Outcome::Passed, "", {}};
    ReportSharpness(verdict.metrics, left, right);
    return verdict;
}

void Blur() {
    const Sharpness sharp = Whole(Good().left), soft = Whole(Blurred(Good().left)), softer = Whole(Blurred(Good().left, 3));
    std::printf("     sharp %.2f (%.3f normalised), blurred once %.2f (%.3f), three times %.2f (%.3f)\n", sharp.laplacian, sharp.normalised,
                soft.laplacian, soft.normalised, softer.laplacian, softer.normalised);
    Check(sharp.laplacian > 1, "a detailed picture has edges to measure");
    Check(sharp.laplacian > 1.5 * soft.laplacian, "the same picture box-blurred scores clearly lower");
    Check(soft.laplacian > softer.laplacian, "and blurred more it scores lower still");
    Check(sharp.normalised > 1.5 * soft.normalised && soft.normalised > softer.normalised,
          "also once divided by its contrast, the figure that exposure does not move");

    // Brighter or darker by a plain step in levels, with no clipping: edges do not change, so neither does the first figure.
    Picture lit = Good().left;
    for (std::uint8_t& value : lit.rgb) value = static_cast<std::uint8_t>(value / 2 + 60);
    const Sharpness half = Whole(lit);
    Check(Near(half.normalised / sharp.normalised, 1.0, 0.1) && half.laplacian < 0.6 * sharp.laplacian,
          "at half the contrast the plain figure halves and the normalised one stays where it was");
}

void OnlyTheMiddle() {
    const Picture& picture = Good().left;
    const int w = picture.width, h = picture.height;
    const Sharpness all = Whole(picture);
    Picture middle = picture, margins = picture;
    FlattenOutside(middle, {{w * 15 / 100, h * 15 / 100, w * 85 / 100, h * 85 / 100}});
    FlattenOutside(margins, {{0, 0, w, h * 15 / 100}, {0, h * 85 / 100, w, h}, {0, 0, w * 15 / 100, h}, {w * 85 / 100, 0, w, h}});
    Check(Near(Whole(middle).laplacian, all.laplacian, 1e-9), "a picture that keeps only its middle scores what the whole one does");
    Check(Whole(margins).laplacian < 0.05 * all.laplacian, "detail only in the margins and the border of the picture counts for nothing");
}

// The lens: the left eye of this one sees twice as much on its outer side, so only the columns from a third of it onwards are
// also in the right eye's view, and the middle of those is what is measured.
void SharedColumns() {
    const Lens wide{2.0, 1.0, 1.0, 2.0};
    Eyes eyes = Good();
    FlattenOutside(eyes.left, {{eyes.left.width * 20 / 100, 0, eyes.left.width * 45 / 100, eyes.left.height}});  // detail left of the shared middle
    const Verdict plain = Pair(eyes), lensed = Pair(eyes, wide);
    Check(Metric(plain, "sharp_left") > 1, "with no lens that detail is in the middle of the left eye, " + std::to_string(Metric(plain, "sharp_left")));
    Check(Metric(lensed, "sharp_left") < 0.1, "with the lens it lies outside what both eyes see, " + std::to_string(Metric(lensed, "sharp_left")));

    Eyes right = Good();
    FlattenOutside(right.right, {{right.right.width * 60 / 100, 0, right.right.width * 80 / 100, right.right.height}});  // detail right of the shared middle
    const Verdict plain_right = Pair(right), lensed_right = Pair(right, wide);
    Check(Metric(plain_right, "sharp_right") > 1, "with no lens that detail is in the middle of the right eye, " + std::to_string(Metric(plain_right, "sharp_right")));
    Check(Metric(lensed_right, "sharp_right") < 0.1, "with the lens it lies outside what both eyes see, " + std::to_string(Metric(lensed_right, "sharp_right")));
}

void BothEyes() {
    const Verdict equal = Said(Whole(Good().left), Whole(Good().left));
    Check(Metric(equal, "sharp_ratio") == 1, "eyes as sharp as each other have a ratio of 1");
    Check(Metric(equal, "sharp_left") == Metric(equal, "sharp_right"), "and the same sharpness");

    const Verdict real = Pair(Good());
    Expect(Outcome::Passed, real, "a good pair");
    Check(Metric(real, "sharp_left") > 1 && Metric(real, "sharp_right") > 1, "its verdict carries both sharpness numbers");
    Check(Near(Metric(real, "sharp_ratio"), 1, 0.1), "and the eyes, which show the same textures, are as sharp as each other, " + std::to_string(Metric(real, "sharp_ratio")));

    Eyes soft_left = Good(), soft_right = Good();
    soft_left.left = Blurred(soft_left.left), soft_right.right = Blurred(soft_right.right);
    const Verdict left = Pair(soft_left), right = Pair(soft_right);
    Check(Metric(left, "sharp_ratio") < 0.7 && Metric(left, "sharp_left") < Metric(left, "sharp_right"), "a blurred left eye gives a ratio under 1: " + std::to_string(Metric(left, "sharp_ratio")));
    Check(Metric(right, "sharp_ratio") > 1.4 && Metric(right, "sharp_left") > Metric(right, "sharp_right"), "a blurred right eye gives a ratio over 1: " + std::to_string(Metric(right, "sharp_ratio")));

    // Nothing to measure is null, not a made-up number.
    const Picture flat = synthetic::Solid(1032, 1104, 128);
    const Sharpness none = Whole(flat);
    Check(none.laplacian == 0 && std::isnan(none.normalised), "a flat picture has no edges and nothing to normalise by");
    Check(Said(none, none).metrics.str().find("\"sharp_ratio\": null") != std::string::npos, "so a ratio of two of them is null");
}

}  // namespace

void SharpTests() {
    Blur();
    OnlyTheMiddle();
    SharedColumns();
    BothEyes();
}

}  // namespace judge::test
