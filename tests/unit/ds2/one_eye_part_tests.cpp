// With one eye drawn in turn: which part of it a larger DLSS makes, and from which picture that goes on.
#include "ds2/one_eye_part.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

using decima::dlss::Size;
constexpr std::array<float, 4> kWhole{-1.38f, 1.38f, -1.43f, .97f}, kLeft{-1.38f, .97f, -1.43f, .97f}, kRight{-.97f, 1.38f, -1.43f, .97f};
constexpr decima::dlss::MiddleSize kLarger{5, {2688, 3024}};
int g_wrong = 0;
void Check(bool good, const char* what) {
    if (!good) ++g_wrong, std::fprintf(stderr, "FAIL %s\n", what);
}
bool Near(float a, float b) { return std::abs(a - b) < .006f; }

void ThePartIsTheEyesOwn() {
    for (const Size eye : {Size{1792, 2016}, Size{1608, 1808}}) {
        const auto left = ds2::OwnPart(eye, kWhole, kLeft, kLarger.made), right = ds2::OwnPart(eye, kWhole, kRight, kLarger.made);
        Check(left && right, "there is a part for each eye");
        if (!left || !right) return;
        const auto a = ds2::ShareOf(*left, eye), b = ds2::ShareOf(*right, eye);
        Check(left->drawn_left == 0 && Near(a[2], .8514f), "the left eye's begins at its left border and ends where its own field does");
        Check(right->drawn_left > 0 && right->drawn_left + right->drawn.width == eye.width && Near(b[0], .1486f), "and the right eye's lies at its right border");
        for (const auto& part : {*left, *right}) {
            Check(part.drawn_top == 0 && part.drawn.height == eye.height, "both are as high as the eye");
            Check(part.shown == kLarger.made, "and what is made of them is as large as asked");
            Check(part.drawn.width * 2 >= part.shown.width && part.drawn.height * 2 >= part.shown.height, "DLSS enlarges no more than twice");
        }
    }
    // The headset's image shows the own field: what is made lies on it pixel by pixel, less than one of them off at either end.
    for (int width = 1592; width <= 1792; width += 8) {
        const Size eye{width, 2016};
        for (const auto& own : {kLeft, kRight}) {
            const auto part = ds2::OwnPart(eye, kWhole, own, kLarger.made);
            if (!part) { Check(false, "from 89 percent on there is one"); continue; }
            const auto has = ds2::ShareOf(*part, eye);
            const float from = (own[0] - kWhole[0]) / 2.76f, wide = (own[1] - own[0]) / 2.76f, pixel = wide / 2688;
            Check(std::abs(has[0] - from) < pixel && std::abs(has[0] + has[2] - from - wide) < pixel, "the part ends within a pixel of the own field");
        }
    }
    // Drawn smaller, the eye's own part is less than half of what is made of it: more than that part goes in, and it holds the eye's own.
    const Size least{1432, 1608};
    const auto left = ds2::OwnPart(least, kWhole, kLeft, kLarger.made), right = ds2::OwnPart(least, kWhole, kRight, kLarger.made);
    Check(left && left->drawn_left == 0 && left->drawn.width == 1344, "at eighty percent the left eye's part goes on to the right");
    Check(right && right->drawn_left + right->drawn.width == least.width && right->drawn.width == 1344, "and the right eye's to the left");
    Check(!ds2::OwnPart({1200, 1608}, kWhole, kLeft, kLarger.made), "an eye that is smaller than that has none");
    Check(!ds2::OwnPart({1792, 1400}, kWhole, kLeft, kLarger.made), "nor one that is lower");
    // Its own field and nothing beside it.
    const auto all = ds2::OwnPart({1792, 2016}, kLeft, kLeft, kLarger.made);
    Check(all && all->drawn_left == 0 && all->drawn == Size{1792, 2016}, "an eye that sees no more than its own is all of it");
}

// A picture of these eyes, whose constants come and which DLSS then makes. Which of them went on: 'l', 'r', or a dash.
struct Pairs {
    ds2::TurnHistory history;
    std::string operator()(const char* eyes, const ds2::TurnHistory::Part& part, bool made = true) {
        std::string on;
        for (const char* at = eyes; *at; ++at) {
            const std::size_t side = *at == 'r';
            history.Next(side);
            on += history.Follows(side, part) ? *at : '-';
        }
        for (const char* at = eyes; *at; ++at) {
            const std::size_t side = *at == 'r';
            history.Miss(side);
            if (made) history.Made(side, part);
        }
        return on;
    }
};

// Each eye goes on from its own last picture, whether that was drawn alone or together with the other one.
void EachEyeGoesOnByItself() {
    Pairs pair;
    const ds2::TurnHistory::Part part{kLarger, {0, 0, .85f, 1}};
    Check(pair("l", part) == "-" && pair("r", part) == "-" && pair("l", part) == "l" && pair("r", part) == "r", "the other eye between two of its pictures is nothing to it");
    // An arm comes into view, and goes again: both, then in turn. That is half of the time.
    Check(pair("lr", part) == "lr" && pair("lr", part) == "lr" && pair("l", part) == "l" && pair("r", part) == "r" && pair("lr", part) == "lr", "both and one in turn go on from each other");
    Check(pair("l", part, false) == "l" && pair("r", part) == "r" && pair("l", part) == "-" && pair("l", part) == "l", "what was not made once begins anew, and only that eye");
    // Another part, or another size. Whole pixels may move a part by less than two of what is made.
    const ds2::TurnHistory::Part aside{kLarger, {.01f, 0, .85f, 1}}, almost{kLarger, {.0006f, 0, .8494f, 1}}, smaller{{4, {1472, 1360}}, {0, 0, .85f, 1}};
    Check(pair("l", aside) == "-" && pair("l", aside) == "l" && pair("l", part) == "-", "another part of the eye is another picture");
    Check(pair("l", almost) == "l" && pair("l", part) == "l", "less than two pixels is none");
    Check(pair("l", smaller) == "-" && pair("l", part) == "-", "nor does it go on from another size");
    // A pair without a larger one between two.
    pair.history.Next(0), pair.history.Miss(0);
    Check(pair("l", part) == "-", "nor over a pair that had none");
}

// One eye alone is drawn larger than two, and larger by a step while the card has room: each time another part of it goes in. DLSS goes on over that,
// and the motion says where each pixel was in the part before.
void AnotherPartIsFoundAgain() {
    constexpr std::array<float, 2> kUnit{.0007f, -.0006f};
    float most = 0;
    int others = 0;
    for (const auto& own : {kLeft, kRight}) {
        ds2::TurnHistory history;
        std::optional<ds2::TurnHistory::Part> had;
        for (const float scale : {.8f, .825f, .85f, .9f, .95f, 1.f, .8f, 1.f, 1.f}) {
            const auto drawn = [&](int whole) { return static_cast<int>(std::lround(static_cast<float>(whole) * scale)) / 8 * 8; };
            const Size eye{drawn(1792), drawn(2016)};
            const auto part = ds2::OwnPart(eye, kWhole, own, kLarger.made);
            if (!part) return Check(false, "there is a part at every size");
            const ds2::TurnHistory::Part now{kLarger, ds2::ShareOf(*part, eye)};
            history.Next(0);
            const bool same = history.Follows(0, now);
            const auto before = history.Before(0, now);
            Check(before.has_value() == had.has_value() && (!before || *before == had->second), "the part of the last picture is known");
            if (before && !same) {
                ++others;
                const auto move = ds2::MoveOf(now.second, *before, part->drawn, kUnit);
                const std::array size{static_cast<float>(part->drawn.width), static_cast<float>(part->drawn.height)};
                const std::array whole{static_cast<float>(eye.width), static_cast<float>(eye.height)};
                for (std::size_t i = 0; i < 2; ++i)
                    for (const float at : {.5f, 300.5f, size[i] - .5f})
                        for (const float way : {0.f, -7.25f, 40.f}) {  // in pixels of the eye
                            const float led = at + (way * kUnit[i] * move.times[i] + move.from[i] + move.across[i] * at) / kUnit[i];
                            const float place = now.second[i] + at / whole[i] + way / whole[i];  // in the eye, as a share
                            most = std::max(most, std::abs(led / size[i] - (place - (*before)[i]) / (*before)[i + 2]) * static_cast<float>(i ? 3024 : 2688));
                        }
            }
            history.Miss(0), history.Made(0, now);
            had = now;
        }
    }
    Check(others >= 8, "the part changes with the size");
    Check(most < .05f, "and each pixel is led to where it was in the other part");
    ds2::TurnHistory history;
    const ds2::TurnHistory::Part part{kLarger, {0, 0, .85f, 1}}, aside{kLarger, {.1f, 0, .85f, 1}}, smaller{{4, {1472, 1360}}, {0, 0, .85f, 1}};
    history.Next(0), history.Follows(0, part), history.Miss(0);
    history.Next(0), history.Follows(0, aside);
    Check(!history.Before(0, aside), "of a picture that was not made there is none");
    history.Miss(0), history.Made(0, aside), history.Next(0), history.Follows(0, smaller);
    Check(!history.Before(0, smaller) && !history.Before(1, aside), "nor of another size, or of the other eye");
}

}  // namespace

int main() {
    ThePartIsTheEyesOwn();
    EachEyeGoesOnByItself();
    AnotherPartIsFoundAgain();
    return g_wrong ? 1 : 0;
}
