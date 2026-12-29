// Lifetime of the game's stereo and flat views on a busy headset queue. Software D3D12.
#include "render/frame_views.h"

#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "region_bench.h"

int main() {
    using bench::Check;
    using bench::Must;
    bench::Gpu gpu;
    std::string error;
    auto blit = render::SbsBlit::Create(gpu.device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 32, 32, error);
    auto queue = render::GpuWork::Create(gpu.device.Get(), gpu.queue.Get(), error);
    Must(blit && queue, "a queue and a stereo shader");
    constexpr auto sdr = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    const auto picture = [&](UINT width) {
        auto item = std::make_shared<render::RingPicture>();
        item->texture = gpu.Texture(DXGI_FORMAT_R10G10B10A2_UNORM, width, 32, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
        item->halves = true;
        item->color = sdr;
        return item;
    };
    render::FrameViews views;
    const auto select = [&](const std::shared_ptr<const render::RingPicture>& next) {
        return views.Of(next, *blit, *queue, error);
    };
    auto first = picture(64);
    const auto* stereo = select(first);
    Check(stereo && select(first) == stereo && views.size() == 1, "two frames read through the same view");
    first->halves = false;
    const auto* plane = select(first);
    first->halves = true;
    first->color = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    const auto* hdr = select(first);
    first->color = sdr;
    Check(plane && hdr && plane != stereo && hdr != stereo && select(first) == stereo && views.size() == 3,
          "mono, stereo and HDR are distinct bindings of the same resource");
    const auto bad = picture(64);
    bad->color = DXGI_COLOR_SPACE_CUSTOM;
    Check(!select(bad) && !error.empty() && select(first) == stereo, "a refused replacement leaves the current picture available");

    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 32, 32, 2, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS,
                                  {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    auto target = gpu.Make(desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    Microsoft::WRL::ComPtr<ID3D12Fence> gate;
    Must(SUCCEEDED(gpu.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))) &&
             SUCCEEDED(gpu.queue->Wait(gate.Get(), 1)), "hold the headset back");
    std::promise<void> release;
    std::thread unblock([&] {
        release.get_future().wait_for(std::chrono::seconds(10));  // even a regression that waits must be able to finish
        Must(SUCCEEDED(gate->Signal(1)), "the queue can go on");
    });
    bool read = false;
    Must(queue->Run([&](auto* list) { read = blit->Record(list, *stereo, target.Get(), error); }, error) && read, "one pending stereo read");
    const std::weak_ptr<const render::RingPicture> former = first;
    first.reset();
    Check(former.expired(), "a cached view never keeps a slot busy");
    const auto next = picture(128);
    for (int i = 0; i < 4; ++i) Must(select(next) != nullptr, "a new source with a different size");
    Check(!queue->retired() && views.size() == 2, "the two unused views are gone but the in-flight stereo view stays");

    std::vector<std::shared_ptr<render::RingPicture>> kept;
    for (int i = 0; i < 32; ++i) {
        kept.push_back(picture(64));
        Must(select(kept.back()) && views.size() <= render::FrameViews::kMost, "one idle binding gives way when the cache fills");
    }
    Check(!queue->retired() && !queue->waits(), "a full cache does not drain the headset queue");
    release.set_value();
    unblock.join();
    gpu.Wait();
    kept.clear();
    for (std::size_t i = 0; i <= render::FrameViews::kMost; ++i) Must(select(next) != nullptr, "the surviving picture is readable");
    Check(views.size() == 1 && !queue->waits(), "old textures go as the last readers finish");
}
