// The hand at the ear shows the game's whole interface, and the wrist a tile of it, in one overlay. Going from one to the
// other must not make the headset's thread build a swapchain or wait for the GPU, and old copies must not pile up.
// Software D3D12.
#include <algorithm>
#include <array>
#include <cinttypes>
#include <optional>

#include "../render/region_bench.h"
#include "core/wrist.h"
#include "ds2/part_overlay.h"
#include "render/region_views.h"

using namespace bench;

namespace {

constexpr UINT kWidth = 3072, kHeight = 1728;
constexpr auto kShaderRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr auto kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;

std::vector<Pixel> Interface() {
    std::vector<Pixel> pixels(std::size_t{kWidth} * kHeight);
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < kWidth; ++x) pixels[y * std::size_t{kWidth} + x] = Bytes(x & 255, y & 255, (x >> 8) * 16 + (y >> 8), 255);
    }
    return pixels;
}

struct Headset {  // what Session and DrawHud do with one overlay, without a runtime
    Gpu gpu;
    std::string error;
    std::unique_ptr<render::RegionRing> ring =
        render::RegionRing::Create(gpu.device.Get(), gpu.queue.Get(), error, render::RegionUse::Wrist);
    std::unique_ptr<render::RegionBlit> blit =
        render::RegionBlit::Create(gpu.device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, error);
    std::unique_ptr<render::GpuWork> work = render::GpuWork::Create(gpu.device.Get(), gpu.queue.Get(), error);
    render::RegionViews views;
    render::RegionNewest held;
    std::array<render::RegionNewest, 2> before;  // still read by lists that the GPU has not finished
    std::pair<std::uint32_t, std::uint32_t> made{};
    ComPtr<ID3D12Resource> image;
    unsigned swapchains = 0;
    std::uint64_t most = 0;

    xr::Overlay Frame(ID3D12Resource* source, unsigned tile, unsigned tag) {
        Must(ring->Push(source, kShaderRead, core::WristReader::Crop(kWidth, kHeight, tile), false, tag), "a copy of the interface");
        gpu.Wait();
        before = {held, before[0]};
        held = ring->Newest(held);
        xr::Overlay overlay{};
        Must(ds2::LayPart(overlay, held, 1, {}, 1, {}), "an overlay");
        if (overlay.Image() != made) {
            made = overlay.Image();
            ++swapchains;
            image = gpu.Texture(DXGI_FORMAT_R8G8B8A8_TYPELESS, made.first, made.second, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
        }
        const auto* view = views.Of(held.picture, *blit, *work, error);
        bool recorded = false;
        Must(view && work->TryOverlay([&](ID3D12GraphicsCommandList* list) {
            recorded = blit->Record(list, *view, image.Get(), 1, overlay.pixels.crop, error);
        }, error) && recorded, "the picture is drawn");
        views.Drawn(view, work->submitted());
        most = std::max(most, views.bytes());
        return overlay;
    }
};

}  // namespace

int main() {
    const auto pixels = Interface();
    Headset headset;
    Must(headset.ring && headset.blit && headset.work, headset.error.c_str());
    const auto source = headset.gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, pixels, kShaderRead);
    constexpr unsigned kWhole = core::WristReader::kWhole, kGoal = core::WristReader::kObjectives, kGeneration = 64;

    std::optional<xr::Overlay> last;
    for (int change = 0; change <= 10; ++change) {
        const unsigned tile = change % 2 ? kGoal : kWhole;
        for (int frame = 0; frame < 6; ++frame) last = headset.Frame(source.Get(), tile, tile == kWhole ? kWhole : kGeneration + tile);
        const auto box = core::WristReader::Crop(kWidth, kHeight, tile);
        Must(last->width == box.width && last->height == box.height, "only the part asked for is submitted");
        const auto drawn = headset.gpu.Read(headset.image.Get(), kTarget);
        bool same = true;
        for (UINT y = 0; y < box.height; ++y) {
            same = same && std::equal(&drawn[y * std::size_t{headset.made.first}], &drawn[y * std::size_t{headset.made.first}] + box.width,
                                      &pixels[(box.top + y) * std::size_t{kWidth} + box.left]);
        }
        Must(same, "every pixel of the part is the game's own");
    }
    std::printf("%u swapchains, %" PRIu64 " waits, %" PRIu64 " bytes of copies kept at most\n", headset.swapchains, headset.work->waits(),
                headset.most);
    std::fflush(stdout);
    const bool one = headset.swapchains <= 1, still = headset.work->waits() == 0;
    const bool bounded = headset.most <= std::uint64_t{4} * kWidth * kHeight * 4;
    std::printf("one swapchain: %d, no wait: %d, four copies: %d\n", one, still, bounded);
    Check(one, "ten changes between the ear and the wrist make one swapchain");
    Check(still, "and never wait for the GPU");
    Check(bounded, "and keep no more than the ring's four copies");

    // Another size of the interface, again and again: the old textures go, and the headset's thread still does not wait.
    headset.before = {};
    for (UINT turn = 0; turn < 40; ++turn) {
        const UINT width = 640 + 16 * turn, height = 360;
        const auto other = headset.gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, width, std::vector<Pixel>(std::size_t{width} * height, 0xFF102030), kShaderRead);
        const core::PixelRect all{0, 0, width, height};
        Must(headset.ring->Push(other.Get(), kShaderRead, all, false, kWhole), "a copy of the smaller interface");
        headset.gpu.Wait();
        headset.held = headset.ring->Newest(headset.held);
        const auto* view = headset.views.Of(headset.held.picture, *headset.blit, *headset.work, headset.error);
        Must(view && headset.work->TryOverlay([](ID3D12GraphicsCommandList*) {}, headset.error), "a view of it, and a list that uses it");
        headset.gpu.Wait();
        headset.views.Drawn(view, headset.work->submitted());
    }
    std::printf("%" PRIu64 " waits, %" PRIu64 " bytes after 40 sizes\n", headset.work->waits(), headset.views.bytes());
    // The ring took two of its four textures in turns, so the other two still have the first size.
    Check(headset.work->waits() == 0 && headset.views.bytes() <= std::uint64_t{2} * kWidth * kHeight * 4 + std::uint64_t{3} * 1264 * 360 * 4,
          "a change of resolution drops the old copies without a wait");
}
