// Both eyes share a motion texture. A vote at its middle must not use a texel from the other view.
#include "frame_warp_bench.h"

#include <bit>
#include <cstdio>

namespace {

// For the wall, a one-pixel stripe has two neighbours moving with it. Three more across the
// boundary would bring it to five. For the sky, three non-sky depths there would lose a vote.
std::vector<Pixel> Border(bench::Gpu& gpu, ID3D12CommandQueue* compute, UINT eye, bool sky, bool change_other, bool wide) {
    std::vector<Pixel> depth(2 * kEye * kHeight), motion(depth.size());
    constexpr Pixel wall = std::bit_cast<Pixel>(kNear / kWall);
    const Pixel moving = DirectX::PackedVector::XMConvertFloatToHalf(.125f);
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < 2 * kEye; ++x) {
            const auto i = y * 2 * kEye + x;
            if (x / kEye != eye) {
                if (change_other) depth[i] = wall, motion[i] = moving;
                continue;
            }
            if (!sky) depth[i] = wall;
            const auto inset = eye ? x - kEye : kEye - 1 - x;
            if (inset == 0 || (wide && inset == 1)) motion[i] = moving;
        }
    }
    constexpr auto common = D3D12_RESOURCE_STATE_COMMON;
    const render::PairMotion pair{gpu.Picture(DXGI_FORMAT_R32_FLOAT, 2 * kEye, depth, common),
                                  gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, 2 * kEye, motion, common), kEye, kHeight};
    auto views = Eyes(0, 0);
    for (auto& view : views) view.camera = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    std::string error;
    const auto warp = render::FrameWarp::Create(gpu.device.Get(), compute ? compute : gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_TYPELESS,
                                                2 * kEye, kHeight, error, 1.);
    const auto record = [&](ID3D12GraphicsCommandList* list) {
        Must(warp && warp->RecordMotion(list, pair, views, nullptr, nullptr, error), "record motion without a previous picture");
    };
    if (compute) {
        const auto work = render::GpuWork::Create(gpu.device.Get(), compute, error);
        Must(work && work->Run(record, error), "run the field on the compute queue");
        work->Wait();
        Must(work->retired(), "the field is ready to read");
    } else {
        record(gpu.list.Get());
        gpu.Finish();
    }
    std::vector<Pixel> result;
    warp->Own([&](std::string_view what, UINT side, ID3D12Resource* texture, D3D12_RESOURCE_STATES state) {
        if (what == "field-newest" && eye == side) result = gpu.Raw(texture, state);
    });
    Must(!result.empty(), "read back one eye's motion field");
    return result;
}

bool Independent(bench::Gpu& gpu, ID3D12CommandQueue* compute) {
    bool independent = true;
    for (const UINT eye : {0u, 1u}) {
        for (const bool sky : {false, true}) {
            const auto plain = Border(gpu, compute, eye, sky, false, false);
            const auto changed = Border(gpu, compute, eye, sky, true, false);
            Check(plain.size() == changed.size(), "the same number of words in the field");
            std::size_t differences = 0;
            for (std::size_t i = 0; i < plain.size(); ++i) differences += plain[i] != changed[i];
            std::printf("%s, eye %u, %s: %zu field words changed by the other eye\n",
                        compute ? "compute" : "graphics", eye, sky ? "sky" : "wall", differences);
            independent &= differences == 0;
            if (!sky) Check(plain != Border(gpu, compute, eye, sky, false, true), "a stripe in this eye still affects its field");
        }
    }
    return independent;
}

}  // namespace

int main() {
    bench::Gpu gpu;
    const D3D12_COMMAND_QUEUE_DESC desc{D3D12_COMMAND_LIST_TYPE_COMPUTE};
    bench::ComPtr<ID3D12CommandQueue> queue;
    Must(SUCCEEDED(gpu.device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue))), "a compute queue");
    const bool graphics = Independent(gpu, nullptr);
    const bool compute = Independent(gpu, queue.Get());
    Check(graphics && compute, "the motion and depth of the other eye never vote on this border");
    return 0;
}
