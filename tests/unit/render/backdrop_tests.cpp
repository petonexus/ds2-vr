// The soft picture behind the eyes' own, on software D3D12: which part of the source each direction past an edge shows.
#include "render/backdrop.h"

#include <algorithm>
#include <cmath>

#include "region_bench.h"

using namespace bench;

namespace {

constexpr UINT kEye = 240, kTall = 260;
constexpr float kDegree = .01745329252f;
constexpr auto kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;
// His headset's fields, as the tests of the turn use them.
const std::array<XrFovf, 2> kFields{{{-54 * kDegree, 44 * kDegree, 55 * kDegree, -55 * kDegree},
                                     {-44 * kDegree, 54 * kDegree, 55 * kDegree, -55 * kDegree}}};

float Encode(float c) { return c <= .0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - .055f; }

// Red says how far to the side a direction is, green how high, blue which eye drew it. All linear in the angle.
std::vector<Pixel> Eyes() {
    std::vector<Pixel> pixels(2 * kEye * kTall);
    for (UINT eye = 0; eye < 2; ++eye) {
        const auto& f = kFields[eye];
        const float l = std::tan(f.angleLeft), r = std::tan(f.angleRight), t = std::tan(f.angleUp), b = std::tan(f.angleDown);
        for (UINT y = 0; y < kTall; ++y) for (UINT x = 0; x < kEye; ++x) {
            const float side = std::atan(l + (r - l) * (static_cast<float>(x) + .5f) / kEye) / kDegree;
            const float high = std::atan(t + (b - t) * (static_cast<float>(y) + .5f) / kTall) / kDegree;
            const auto code = [](float v) { return static_cast<unsigned>(std::lround(255 * Encode(std::clamp(v, 0.f, 1.f)))); };
            pixels[y * 2 * kEye + eye * kEye + x] = Bytes(code(.5f + side / 160), code(.5f + high / 160), eye ? 230 : 40, 255);
        }
    }
    return pixels;
}

struct Seen { float side, high; bool right; Pixel raw; };

Seen At(const std::vector<Pixel>& image, float side, float high) {
    using render::Backdrop;
    const float x = (std::tan(side * kDegree) / Backdrop::kReachX + 1) / 2 * Backdrop::kSize;
    const float y = (1 - std::tan(high * kDegree) / Backdrop::kReachY) / 2 * Backdrop::kSize;
    const auto pixel = image[static_cast<std::size_t>(y) * Backdrop::kSize + static_cast<std::size_t>(x)];
    const auto linear = [&](unsigned channel) {
        const float c = static_cast<float>(Channel(pixel, channel)) / 255;
        return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
    };
    return {(linear(0) - .5f) * 160, (linear(1) - .5f) * 160, Channel(pixel, 2) > 128, pixel};
}

bool Near(float a, float b, float most) { return std::abs(a - b) < most; }

}  // namespace

int main() {
    Gpu gpu;
    std::string error;
    constexpr auto format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    const auto blit = render::SbsBlit::Create(gpu.device.Get(), format, kEye, kTall, error);
    const auto backdrop = render::Backdrop::Create(gpu.device.Get(), format, error);
    Must(blit && backdrop, error.c_str());
    const auto source = gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, 2 * kEye, Eyes(), D3D12_RESOURCE_STATE_COPY_DEST);
    const auto bound = blit->Bind(source.Get(), render::SbsTransfer::Srgb, error);
    Must(!!bound, error.c_str());
    const auto image = gpu.Texture(format, render::Backdrop::kSize, render::Backdrop::kSize, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
    const auto draw = [&](float light, bool flat = false) {
        Must(backdrop->Record(gpu.list.Get(), *bound, image.Get(), kFields, light, error, flat), error.c_str());
        gpu.Finish();
        return gpu.Read(image.Get(), kTarget);
    };
    const auto lit = draw(1);

    for (const float past : {2.f, 6.f, 12.f, 20.f}) {
        const auto left = At(lit, -54 - past, 0), right = At(lit, 54 + past, 0);
        std::printf("%2.0f degrees past the outer edge: left shows %.1f, right shows %.1f\n", past, left.side, right.side);
        Check(!left.right && Near(left.side, -54 + past, 2.5f) && Near(left.high, 0, 2), "past the left edge, the left eye folds back");
        Check(right.right && Near(right.side, 54 - past, 2.5f) && Near(right.high, 0, 2), "past the right edge, the right eye does");
    }
    for (const float side : {46.f, 50.f, 53.f}) {
        const auto a = At(lit, -side, 10), b = At(lit, side, -10);
        Check(!a.right && Near(a.side, -side, 1.5f) && Near(a.high, 10, 1.5f) && b.right && Near(b.side, side, 1.5f) && Near(b.high, -10, 1.5f),
              "past the nose's edge of one eye stands what the other eye really saw there");
    }
    for (const float side : {-30.f, 20.f}) {
        const auto up = At(lit, side, 63), down = At(lit, side, -63);
        Check(Near(up.high, 47, 2.5f) && Near(down.high, -47, 2.5f) && Near(up.side, side, 2.5f), "above and below fold back too");
    }
    int black = 0, wrong = 0;
    for (float side = -76; side <= 76; side += 1) for (float high = -73; high <= 73; high += 1) {
        const auto seen = At(lit, side, high);
        black += !(seen.raw & 0xffffff) || Channel(seen.raw, 3) != 255;
        if (std::abs(side) < 43 && std::abs(high) < 54) wrong += !Near(seen.side, side, 1.5f) || !Near(seen.high, high, 1.5f);
    }
    Check(black == 0, "nothing is black or see-through, however far out");
    Check(wrong == 0, "the middle is the picture itself");

    const auto fading = draw(.25f);
    const auto full = At(lit, 60, 0).raw, dim = At(fading, 60, 0).raw;
    Check(Channel(dim, 0) < Channel(full, 0) * .62f && Channel(dim, 0) > Channel(full, 0) * .45f, "it fades with the picture in front");
    const auto loud = draw(1, true);
    Check(std::ranges::all_of(loud, [](Pixel pixel) { return pixel == Bytes(255, 0, 255, 255); }), "the test paints all of it magenta");
    Check(At(draw(1), 60, 0).raw == full, "the picture is as it was for the next reader");

    // At the edge both must have one colour, whether the game draws in SDR or in HDR, or the seam would show.
    D3D12_RESOURCE_DESC eyes{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, kEye, kTall, 2, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, {1, 0},
                             D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    const auto front = gpu.Make(eyes, D3D12_HEAP_TYPE_DEFAULT, kTarget);
    for (const bool hdr : {false, true}) {
        const std::vector<Pixel> plain(2 * kEye * kTall, hdr ? 3u << 30 | 300u << 20 | 420u << 10 | 520u : Bytes(180, 120, 60, 255));
        const auto one = gpu.Picture(hdr ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_TYPELESS, 2 * kEye, plain, D3D12_RESOURCE_STATE_COPY_DEST);
        const auto view = blit->Bind(one.Get(), hdr ? render::SbsTransfer::Pq2020 : render::SbsTransfer::Srgb, error);
        Must(view && blit->Record(gpu.list.Get(), *view, front.Get(), error, .8f) &&
                 backdrop->Record(gpu.list.Get(), *view, image.Get(), kFields, .8f, error), error.c_str());
        gpu.Finish();
        const auto inside = gpu.Read(front.Get(), kTarget)[kTall / 2 * kEye + kEye / 2];
        const auto beyond = At(gpu.Read(image.Get(), kTarget), 60, 0).raw;
        int apart = 0;
        for (unsigned i = 0; i < 3; ++i) apart = std::max(apart, std::abs(static_cast<int>(Channel(inside, i)) - static_cast<int>(Channel(beyond, i))));
        Check(Channel(inside, 0) > 20 && apart <= 2, hdr ? "an HDR picture goes on in its own colour" : "an SDR picture goes on in its own colour");
    }

    auto broken = kFields;
    broken[1].angleRight = std::nanf("");
    Check(!backdrop->Record(gpu.list.Get(), *bound, image.Get(), broken, 1, error), "a field that is not a number draws nothing");
    const auto narrow = gpu.Texture(format, 256, 512, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
    Check(!backdrop->Record(gpu.list.Get(), *bound, narrow.Get(), kFields, 1, error) &&
              !backdrop->Record(gpu.list.Get(), *bound, nullptr, kFields, 1, error), "nor does an image of another size, or none");
    return 0;
}
