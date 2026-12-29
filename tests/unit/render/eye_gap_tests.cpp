// The ground between a thumb and a palm in the eye that the game did not draw, on software D3D12, as finely as the headset is shown it. The drawn eye sees
// next to nothing of that gap, so the hand's own dark colour was stretched over it (SEEN in the simulator, 26 December, S098, trial 004).
#include "render/eye_build.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "region_bench.h"

namespace {

using bench::Check;
using bench::Must;
using bench::Pixel;
constexpr UINT kWide = 2688, kHigh = 128, kDrawnWide = 1432, kDrawnHigh = 96;  // of an eye, as shown and as drawn
constexpr float kNear = .1f, kSpan = 1.1f, kUp = kSpan * kHigh / kWide;
constexpr double kThumb = .44, kPalm = .40, kGround = 1.2, kStep = 1. / 30;  // metres, seconds
constexpr std::array<float, 4> kSpans{-kSpan, kSpan, -kUp, kUp};
constexpr Pixel kSand = bench::Bytes(220, 190, 140, 255);

double g_gap = 0, g_reach = 0;  // how wide the gap is for the right eye, in pixels of the picture; how far the hand goes in a frame, in metres
double EyeAt(int side) { return side ? .0315 : -.0315; }
double Pixels(double tangents) { return tangents * kWide / (2 * kSpan); }

struct Point {
    bool hand;
    double away;
};
// The thumb ends at the place that the right eye sees straight ahead, and the palm begins a gap further on for it. The left eye sees more of that.
Point Seen(int frame, int side, double u) {
    const double moved = g_reach * frame, thumb = EyeAt(1) + moved, palm = EyeAt(1) + moved + g_gap / Pixels(1) * kPalm;
    const double at_thumb = EyeAt(side) + u * kThumb, at_palm = EyeAt(side) + u * kPalm;
    if (at_thumb < thumb && at_thumb > thumb - .03) return {true, kThumb};
    if (at_palm > palm && at_palm < palm + .09) return {true, kPalm};
    return {false, kGround};
}
double Across(double x, UINT width) { return kSpan * (-1 + 2 * (x + .5) / width); }
render::BuildEye Eye(int side) { return {kSpans, kSpans, {1, 0, 0}, {0, 1, 0}, {0, 0, -1}, {EyeAt(side), 0, 0}, kNear}; }

struct Drawn {
    bench::ComPtr<ID3D12Resource> picture;
    render::PairMotion motion;
    render::BuildFrame frame;
};
Drawn Draw(bench::Gpu& gpu, int frame, bool left, bool right, int back) {
    std::vector<Pixel> picture(kWide * 2 * kHigh), depth(kDrawnWide * 2 * kDrawnHigh), motion(depth.size());
    Drawn out;
    out.frame.eyes = {Eye(0), Eye(1)};
    out.frame.drawn = {left, right};
    out.frame.serial = static_cast<std::uint32_t>(10 + frame);
    out.frame.seconds = frame * kStep;
    for (int side = 0; side < 2; ++side) {
        if (!out.frame.drawn[side]) continue;
        const UINT tile = left && right ? static_cast<UINT>(side) : 0;
        if (back) out.frame.leads[side] = {Eye(side), back * kStep};
        for (UINT x = 0; x < kWide; ++x) {
            const auto color = Seen(frame, side, Across(x, kWide)).hand ? bench::Bytes(20, 22, 20, 255) : kSand;
            for (UINT y = 0; y < kHigh; ++y) picture[(y * 2 + tile) * kWide + x] = color;
        }
        for (UINT x = 0; x < kDrawnWide; ++x) {
            const auto at = Seen(frame, side, Across(x, kDrawnWide));
            const auto over = static_cast<float>(kNear / at.away);
            const double way = at.hand ? -g_reach * back / at.away / (2 * kSpan) : 0;
            const Pixel half = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(way) / (tile ? -1.f : -.5f));
            for (UINT y = 0; y < kDrawnHigh; ++y) std::memcpy(&depth[(y * 2 + tile) * kDrawnWide + x], &over, 4), motion[(y * 2 + tile) * kDrawnWide + x] = half;
        }
    }
    constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
    out.picture = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, picture, D3D12_RESOURCE_STATE_COPY_SOURCE);
    out.motion = {gpu.Picture(DXGI_FORMAT_R32_FLOAT, kDrawnWide * 2, depth, shared), gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, kDrawnWide * 2, motion, shared), kDrawnWide, kDrawnHigh};
    return out;
}

}  // namespace

int main(int count, char**) {
    bench::Gpu gpu;
    std::string error;
    const auto build = render::EyeBuild::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh, error);
    Must(build != nullptr, "the passes are made");
    const auto pair = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, kWide * 2, kHigh, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    render::EyeBuild::Made made;
    unsigned worst = 0;
    for (const double gap : {-6., 2., 7., 14.})
        for (const double reach : {0., .0005, -.0005}) {
            g_gap = gap, g_reach = reach;
            build->Restart();
            const auto record = [&](const Drawn& drawn) {
                const bool done = build->Record(gpu.list.Get(), drawn.picture.Get(), drawn.motion, drawn.frame, pair.Get(), made, error);
                gpu.Finish();
                return done;
            };
            Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
            for (int frame = 2; frame < 7; ++frame) Must(record(Draw(gpu, frame, frame % 2 != 0, frame % 2 == 0, frame == 2 ? 1 : 2)), "a frame with one eye");
            const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);  // the left eye is made
            unsigned dark = 0, all = 0, bare = 0;
            const UINT y = kHigh / 2;
            for (UINT x = 8; x < kWide - 8; ++x) {
                const auto at = [&](int d) { return Seen(6, 0, Across(x + d, kWide)).hand; };
                const unsigned red = bench::Channel(picture[y * 2 * kWide + x], 0);
                const bool inside = std::abs(Across(x, kWide) - (EyeAt(1) - EyeAt(0)) / kThumb) < .08;
                if (inside && !at(-2) && !at(0) && !at(2)) ++all, dark += red < 150;
                bare += at(-2) && at(0) && at(2) && red > 90;
            }
            std::printf("gap of %.0f pixels for the drawn eye, %.1f mm a frame: %u of %u of the ground dark, %u of the hand bare\n", gap, reach * 1000, dark, all, bare);
            if (count > 1) { for (UINT x = 1480; x < 1600; ++x) std::printf("%c", bench::Channel(picture[y * 2 * kWide + x], 0) > 150 ? '.' : '#'); std::printf("\n"); }
            worst = std::max({worst, dark, bare});
        }
    Check(worst <= 2, "between a thumb and a palm lies the ground");
    return 0;
}
