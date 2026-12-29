// The motion of a part of an eye that leads to another part, on software D3D12.
#include "render/part_motion.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <cmath>
#include <string>

#include "region_bench.h"
#include "render/eye_output.h"

using bench::Check;
using bench::Must;
using bench::Pixel;
using namespace DirectX::PackedVector;

int main() {
    constexpr UINT kWidth = 96, kHeight = 80;
    constexpr render::MiddlePlace kPlace{24, 8, 53, 61};
    bench::Gpu gpu;
    std::vector<Pixel> ways(kWidth * kHeight);
    const auto way = [](UINT x, UINT y) { return std::array{.001f * static_cast<float>(x), -.002f * static_cast<float>(y)}; };
    for (UINT i = 0; i < ways.size(); ++i) {
        const auto one = way(i % kWidth, i / kWidth);
        ways[i] = XMConvertFloatToHalf(one[0]) | static_cast<Pixel>(XMConvertFloatToHalf(one[1])) << 16;
    }
    const auto whole = gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, kWidth, ways, render::kEyeInputState);
    const auto picture = gpu.Texture(DXGI_FORMAT_R11G11B10_FLOAT, 8, 8, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    std::string why;
    const auto part = render::PartInput(picture.Get(), whole.Get(), nullptr, kWidth, kHeight, why);
    Must(part.has_value(), "room for the part");
    const render::PartMove move{{1.25f, .75f}, {.1f, -.05f}, {.002f, -.001f}};
    {
        bench::BarrierSpy spy(gpu);
        Must(render::TakeMoved(gpu.list.Get(), picture.Get(), whole.Get(), kPlace, move, part->motion, why), "the pass is recorded");
        D3D12_RESOURCE_STATES left{};
        Check(spy.Count(part->motion) == 2 && spy.Follows(part->motion, render::kEyeInputState, left) && left == render::kEyeInputState && !spy.Count(whole.Get()),
              "both rest as they came");
        gpu.Finish();
    }
    const auto made = gpu.Read(part->motion, render::kEyeInputState);
    float most = 0;
    bool beside = false;
    for (UINT y = 0; y < kHeight; ++y)
        for (UINT x = 0; x < kWidth; ++x) {
            const auto pixel = made[y * kWidth + x];
            if (x >= kPlace.width || y >= kPlace.height) { beside = beside || pixel; continue; }
            const auto given = way(x + kPlace.left, y + kPlace.top);
            const std::array wants{given[0] * 1.25f + .1f + .002f * (static_cast<float>(x) + .5f), given[1] * .75f - .05f - .001f * (static_cast<float>(y) + .5f)};
            most = std::max({most, std::abs(XMConvertHalfToFloat(static_cast<HALF>(pixel & 0xffff)) - wants[0]), std::abs(XMConvertHalfToFloat(static_cast<HALF>(pixel >> 16)) - wants[1])});
        }
    Check(most < .0004f, "each pixel of the part has its own way and that of the part");
    Check(!beside, "nothing is written beside it");
    Check(!render::TakeMoved(gpu.list.Get(), picture.Get(), whole.Get(), {60, 0, 53, 61}, move, part->motion, why) && !why.empty(), "a part that is not all there is refused");
}
