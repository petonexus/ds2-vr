#include "decima/render_settings.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace decima;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "eye scale: %s\n", why);
    std::exit(1);
}

struct Case {
    float wanted;
    std::int32_t width, height, drawn_width, drawn_height;
};

// What the game draws, by its own rule (DrawnLength), when a picture of the size is asked for the part `wanted` of it.
void Sizes() {
    constexpr Case cases[]{
        // 3440 x 1440. Half is 1720, and DLSS takes nothing under it, so the next multiple of 16 is 1728.
        {0.5f, 3440, 1440, 1728, 728},   {0.6f, 3440, 1440, 2064, 864},   {0.77f, 3440, 1440, 2640, 1112},
        {0.8f, 3440, 1440, 2752, 1152},  {1.0f, 3440, 1440, 3440, 1440},
        {0.5f, 2560, 1440, 1280, 720},   {0.6f, 2560, 1440, 1536, 864},   {0.77f, 2560, 1440, 1968, 1112},
        {0.8f, 2560, 1440, 2048, 1152},  {1.0f, 2560, 1440, 2560, 1440},
        // A float such as 0.65f is a hair under 65%.
        {0.65f, 2560, 1440, 1664, 936},
    };
    for (const auto& c : cases) {
        const float scale = SnapEyeScale(c.wanted, c.width, c.height);
        Check(DrawnLength(c.width, scale) == c.drawn_width, "the width is the multiple of 16 that was asked for");
        Check(DrawnLength(c.height, scale) == c.drawn_height, "and the height has no block more than that asks");
        Check(scale >= 0.5f && scale <= 1.0f, "never outside what DLSS and the renderer take");
    }
    Check(SnapEyeScale(1.0f, 3440, 1440) == 1.0f && SnapEyeScale(1.0f, 2560, 1440) == 1.0f, "full size is exactly one");
    Check(SnapEyeScale(0.5f, 2560, 1440) == 0.5f, "and half of a picture that has a half of 16 is exactly that");
    Check(SnapEyeScale(0.6f, 3440, 1440) < 0.6f, "a pair is not drawn from 0.6f, which gives 872 lines out of 1440");
    Check(DrawnLength(1440, 0.6f) == 872, "(the reason)");
}

void PlayerSizes() {
    for (const auto width : {1280, 1536, 1792, 2048}) {
        const auto height = width * 9 / 8;
        for (int percent = 50; percent <= 100; percent += 5) {
            const auto scale = SnapEyeScale(static_cast<float>(percent) / 100, width * 2, height);
            const int x = width * percent / 800 * 8;
            const int y = (height * x + width * 8 - 1) / (width * 8) * 8;
            Check(DrawnLength(width * 2, scale) == x * 2 && DrawnLength(height, scale) == y,
                  "each output limit in the launchers estimates the actual block size of a stereo pair");
        }
    }
}

void Outside() {
    for (const float wanted : {0.0f, 0.3f, -1.0f, -std::numeric_limits<float>::infinity()}) {
        Check(SnapEyeScale(wanted, 3440, 1440) == SnapEyeScale(0.5f, 3440, 1440), "less than half is half");
    }
    for (const float wanted : {1.01f, 7.0f, std::numeric_limits<float>::infinity()}) {
        Check(SnapEyeScale(wanted, 3440, 1440) == 1.0f, "more than the whole is the whole");
    }
    Check(SnapEyeScale(0.6f, 15, 1440) == 1.0f && SnapEyeScale(0.6f, 3440, 0) == 1.0f, "a picture with no room is left alone");
}

// Every width and part, for the rules that the cases above show only a few times.
void Everywhere() {
    for (std::int32_t width = 16; width <= 8192; width += width < 4000 ? 7 : 61) {
        const std::int32_t height = width * 9 / 16 + width % 5;
        float last = 0;
        for (int percent = 50; percent <= 100; ++percent) {
            const float wanted = static_cast<float>(percent) / 100;
            const float scale = SnapEyeScale(wanted, width, height);
            const std::int32_t drawn = DrawnLength(width, scale), tall = DrawnLength(height, scale);
            const double asked = static_cast<double>(wanted) * width;
            Check(drawn % 16 == 0 && drawn <= width / 16 * 16, "whole blocks for both eyes, and no more than the picture");
            Check(2 * drawn >= width && 2 * tall >= height, "DLSS gets at least half on each side");
            Check(drawn <= asked + 1e-3 || 2 * (drawn - 16) < width, "never more than asked, unless DLSS would refuse less");
            Check(drawn + 16 > asked - 1e-3, "and the most that fits");
            const std::int32_t lines = static_cast<std::int32_t>((static_cast<std::int64_t>(height) * drawn + width - 1) / width);
            Check(tall <= (lines + 7) / 8 * 8, "the height has no block more than the width asks");
            Check(scale >= last && scale >= 0.5f && scale <= 1.0f, "a larger part never gives a smaller picture");
            // Not known whether the game multiplies in float or in double: the scale must not care.
            const auto in_double = [scale](std::int32_t length) {
                const auto up = static_cast<std::int64_t>(std::ceil(static_cast<double>(length) * static_cast<double>(scale)));
                return static_cast<std::int32_t>((up + 7) / 8 * 8);
            };
            Check(in_double(width) == drawn && in_double(height) == tall, "the same size whether the game multiplies in float or in double");
            last = scale;
        }
    }
}

void Settings() {
    constexpr RenderSettings dlss_game{8, false, 0.5f, {0, 3}}, plain_game{1, false, 1.0f, {0, 3}};
    const auto scale = SnapEyeScale(0.8f, 3440, 1440);
    for (const auto& baseline : {dlss_game, plain_game, kNativePico}) {
        Check(StereoRenderSettings(baseline, true, scale) == RenderSettings{8, false, scale, {0, 1}}, "the pair has the size the mod chose");
        Check(StereoRenderSettings(baseline, true, 1.0f) == RenderSettings{8, false, 1.0f, {0, 1}}, "up to the whole picture");
        Check(StereoRenderSettings(baseline, true, 0.5f) == RenderSettings{8, false, 0.5f, {0, 1}}, "and down to half of it");
        for (const float refused : {0.49f, 1.01f, 0.0f, std::numeric_limits<float>::quiet_NaN()}) {
            Check(!StereoRenderSettings(baseline, true, refused), "DLSS takes nothing else");
        }
    }
    Check(StereoRenderSettings(plain_game) == RenderSettings{1, false, 1.0f, {0, 1}} &&
          StereoRenderSettings(dlss_game, false, 0.2f) == RenderSettings{0, false, 1.0f, {0, 1}},
          "without DLSS the pair is whole, and the size is of no use");
    Check(!StereoRenderSettings(RenderSettings{8, false, 0.7f, {0, 3}}, true, scale), "a game in a profile we do not know is left alone");
}
}  // namespace

int main() {
    Sizes();
    PlayerSizes();
    Outside();
    Everywhere();
    Settings();
}
