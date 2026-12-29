// The rim of an arm in the eye that the game did not draw, on software D3D12, as finely as the headset is shown it. The two eyes see another ground beside
// it, and the drawn one's stood around the arm as a row of dots (SEEN in the simulator, 26 December, S099, trial 004).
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
constexpr double kArm = .5, kSky = 900, kStep = 1. / 30;  // metres, seconds
constexpr std::array<float, 4> kSpans{-kSpan, kSpan, -kUp, kUp};

enum class Ground { BrightForTheDrawn, DarkForTheDrawn, OneForBoth, ShadeBelow };  // the last: under an arm that lies flat, sun and shade side by side
Ground g_ground = Ground::OneForBoth;
double g_reach = 0, g_slope = 0;  // how far the arm goes in a frame, in metres; how much its edge leans

double EyeAt(int side) { return side ? .0315 : -.0315; }
double Along(double at, UINT size, double span) { return span * (-1 + 2 * (at + .5) / size); }
double Edge(int frame, int side, double v) { return (g_reach * (frame - 6) - EyeAt(side)) / kArm + g_slope * v; }  // tangents
bool Arm(int frame, int side, double u, double v) { return u < Edge(frame, side, v) && u > Edge(frame, side, v) - .3; }
// What stands far behind changes between the places where the two eyes see it beside the arm.
double Light(int frame, int side, double u, double v) {
    if (Arm(frame, side, u, v)) return 40;
    if (g_ground == Ground::OneForBoth) return 215;
    if (g_ground == Ground::ShadeBelow) return u < -.42 ? 215 : 90;
    return (u < 0) == (g_ground == Ground::BrightForTheDrawn) ? 215 : 110;
}
// A pixel shows the light of all of itself and a little of its neighbours, as what DLSS gives out does.
Pixel Shown(int frame, int side, UINT x, UINT y) {
    double sum = 0;
    for (int b = 0; b < 4; ++b)
        for (int a = 0; a < 4; ++a) sum += Light(frame, side, Along(x + (a - 1.5) * .4, kWide, kSpan), Along(y + (b - 1.5) * .4, kHigh, kUp));
    const auto light = static_cast<unsigned>(sum / 16);
    return bench::Bytes(light, light, light, 255);
}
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
        for (UINT y = 0; y < kHigh; ++y)
            for (UINT x = 0; x < kWide; ++x) picture[(y * 2 + tile) * kWide + x] = Shown(frame, side, x, y);
        for (UINT y = 0; y < kDrawnHigh; ++y)
            for (UINT x = 0; x < kDrawnWide; ++x) {
                const bool arm = Arm(frame, side, Along(x, kDrawnWide, kSpan), Along(y, kDrawnHigh, kUp));
                const auto over = static_cast<float>(kNear / (arm ? kArm : kSky));
                const double way = arm ? -g_reach * back / kArm / (2 * kSpan) : 0;
                std::memcpy(&depth[(y * 2 + tile) * kDrawnWide + x], &over, 4);
                motion[(y * 2 + tile) * kDrawnWide + x] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(way) / (tile ? -1.f : -.5f));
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
    std::array<unsigned, 2> worst{}, shade{};
    for (const bool mended : {false, true})
      for (const auto ground : {Ground::BrightForTheDrawn, Ground::DarkForTheDrawn, Ground::OneForBoth, Ground::ShadeBelow})
        for (const double slope : {0., -1.5, -4.})
            for (const double reach : {0., .001, -.001}) {
                g_ground = ground, g_slope = ground == Ground::ShadeBelow ? slope * 4 - 2 : slope, g_reach = reach;
                build->Restart();
                build->KeepEdges(mended);
                const auto record = [&](const Drawn& drawn) {
                    const bool done = build->Record(gpu.list.Get(), drawn.picture.Get(), drawn.motion, drawn.frame, pair.Get(), made, error);
                    gpu.Finish();
                    return done;
                };
                Must(record(Draw(gpu, 1, true, true, 0)), "a frame with both eyes");
                for (int frame = 2; frame < 7; ++frame) Must(record(Draw(gpu, frame, frame % 2 != 0, frame % 2 == 0, frame == 2 ? 1 : 2)), "a frame with one eye");
                const auto picture = gpu.Read(pair.Get(), D3D12_RESOURCE_STATE_COPY_DEST);  // the left eye is made
                unsigned dots = 0, rows = 0;
                const bool below = ground == Ground::ShadeBelow;  // there all of the ground beside the arm's other edge, which only the made eye sees
                for (UINT y = 24; y < kHigh - 24; ++y, ++rows) {
                    const auto edge = static_cast<int>(((Edge(6, 0, Along(y, kHigh, kUp)) - (below ? .3 : 0)) / kSpan + 1) / 2 * kWide);
                    for (int x = edge - (below ? 160 : 6); x < edge + (below ? 0 : 8); ++x) {  // brighter or darker than all that the made eye may show there
                        if (x < 8 || x > static_cast<int>(kWide) - 8) continue;
                        const int is = static_cast<int>(bench::Channel(picture[y * 2 * kWide + x], 0));
                        int low = 255, high = 0;
                        for (int b = -1; b < 2; ++b)
                            for (int a = -2; a < 3; ++a) {
                                const int one = static_cast<int>(bench::Channel(Shown(6, 0, x + a, y + b), 0));
                                low = std::min(low, one), high = std::max(high, one);
                            }
                        dots += is > high + 12 || is < low - 12;
                        if (count > 1 && y < 32 && !below) std::printf("%4d", is);
                        if (count > 1 && y % 4 == 0 && below) std::printf("%c", is > high + 12 ? '+' : is < low - 12 ? '-' : is > 150 ? '.' : ':');
                    }
                    if (count > 1 && (below ? y % 4 == 0 : y < 32)) std::printf("\n");
                }
                std::printf("%s, ground %d, edge leans %.1f, %.0f mm a frame: %u dots beside %u rows of the arm\n", mended ? "mended" : "as it was", static_cast<int>(ground), g_slope, reach * 1000, dots, rows);
                auto& most = below ? shade : worst;
                most[mended] = std::max(most[mended], dots);
            }
    Check(worst[0] > 8, "the drawn eye's ground stands beside an arm in the other one");
    Check(worst[1] <= 4, "and does not once its share of the rim is taken out");
    Check(shade[0] > 300, "under an arm that lies flat the ground was painted from far off in the row");
    Check(shade[1] <= 80, "and is painted from right below it, wrong only where the shadow itself ends");
    return 0;
}
