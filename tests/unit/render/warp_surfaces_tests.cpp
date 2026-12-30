// When an 8x8 group finds more surfaces than it can search, the same ones must win every time.
#include "region_bench.h"
#include "render/frame_warp.h"

#include <DirectXPackedVector.h>

#include <array>
#include <bit>
#include <string_view>
#include <utility>

namespace {

using bench::Must;
using bench::Pixel;
constexpr UINT kWidth = 719, kHeight = 411;

unsigned Noise(unsigned x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    return x ^ (x >> 16);
}

// Depth steps within each tile, with unrelated motion on either side of the same edge.
void Repeat(bench::Gpu& gpu) {
    using DirectX::PackedVector::XMConvertFloatToHalf;
    std::vector<Pixel> a(2 * kWidth * kHeight), b(a.size()), depth(a.size()), motion(a.size());
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < 2 * kWidth; ++x) {
            const UINT eye = x / kWidth, i = y * 2 * kWidth + x;
            const auto tile = Noise(x % kWidth / 19 + y / 23 * 4096 + eye * 801208) % 17;
            const auto q = Noise(i + 1533 + eye);
            const float z = 4.f + tile + (q % 127) * .023f;
            depth[i] = tile ? std::bit_cast<Pixel>(.1f / z) : 0;
            const float dx = float(int(q >> 26) - 32), dy = float(int((q >> 18) & 63) - 32);
            motion[i] = XMConvertFloatToHalf(dx / (kWidth * (eye ? -1.f : -.5f))) | (UINT{XMConvertFloatToHalf(dy / (kHeight * .5f))} << 16);
            const auto at = x + (2 * kWidth + 3) * y;
            a[i] = Noise(at) | 0xff000000u;
            b[i] = Noise(at + (tile % 3 ? 11 : 0)) | 0xff000000u;
        }
    }
    constexpr auto dest = D3D12_RESOURCE_STATE_COPY_DEST, common = D3D12_RESOURCE_STATE_COMMON;
    const auto before = gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, 2 * kWidth, a, dest);
    const auto newest = gpu.Picture(DXGI_FORMAT_R8G8B8A8_TYPELESS, 2 * kWidth, b, dest);
    const render::PairMotion pair{gpu.Picture(DXGI_FORMAT_R32_FLOAT, 2 * kWidth, depth, common),
                                  gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, 2 * kWidth, motion, common), kWidth, kHeight};
    const std::array<float, 4> span{-1, 1, -1, 1};
    render::WarpEye eye{span, span, .1f, span, span, {1, 0, 0, .02f, 0, 1, 0, 0, 0, 0, 1, 0}};
    eye.camera = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    std::string error;
    const auto warp = render::FrameWarp::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS,
                                                2 * kWidth, kHeight, error, 1. / 3);
    Must(bool(warp), "create the reduced field");
    std::array<std::vector<Pixel>, 3> first;
    for (int run = 0; run < 4; ++run) {
        auto* list = gpu.list.Get();
        Must(warp->RecordMotion(list, pair, {eye, eye}, nullptr, nullptr, error), "motion for the first pair");
        Must(warp->RecordMotion(list, pair, {eye, eye}, before.Get(), newest.Get(), error), "motion for the next pair");
        Must(warp->RecordPicture(list, before.Get(), newest.Get(), .5f, error), "make the picture halfway between them");
        gpu.Finish();
        std::array<std::vector<Pixel>, 3> now;
        warp->Own([&](std::string_view tag, UINT side, ID3D12Resource* texture, D3D12_RESOURCE_STATES state) {
            if (tag == "moved") now[side] = gpu.Raw(texture, state);
        });
        now[2] = gpu.Raw(warp->picture(), dest);
        Must(!now[0].empty() && now[0].size() == now[1].size() && now[0] != now[1] && now[2].size() == a.size(), "read both fields and the result");
        if (!run) first = std::move(now);
        else {
            Must(first[0] == now[0] && first[1] == now[1], "the same surfaces keep their motion in both views");
            Must(first[2] == now[2], "the same input makes the same intermediate picture");
        }
    }
}

}  // namespace

int main() {
    bench::Gpu gpu;
    Repeat(gpu);
    return 0;
}
