// The eye that goes to the recording, on software Direct3D: copied by the headset's device, drawn by the recording's own.
#include "render/record_stage.h"

#include <algorithm>
#include <cmath>

#include "region_bench.h"

using namespace bench;

namespace {

constexpr UINT kEye = 64, kTall = 72;
constexpr auto kImage = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
constexpr auto kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;

// Red grows to the right and green downward. The right eye is all blue: none of it may be seen.
ComPtr<ID3D12Resource> Eyes(Gpu& gpu, unsigned blue) {
    std::vector<Pixel> left(kEye * kTall), right(kEye * kTall, Bytes(0, 0, 255, 255));
    for (UINT y = 0; y < kTall; ++y) for (UINT x = 0; x < kEye; ++x) left[y * kEye + x] = Bytes(x * 4, y * 3, blue, 255);
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, kEye, kTall, 2, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, {1, 0},
                                   D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    auto both = gpu.Make(desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
    for (UINT eye = 0; eye < 2; ++eye) {
        const auto one = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kEye, eye ? right : left, D3D12_RESOURCE_STATE_COPY_SOURCE);
        const D3D12_TEXTURE_COPY_LOCATION from{one.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
        D3D12_TEXTURE_COPY_LOCATION to{both.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
        to.SubresourceIndex = eye;
        gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        gpu.Finish();
    }
    gpu.Barrier(both.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kTarget);
    gpu.Finish();
    return both;
}

struct Screen {
    ComPtr<ID3D11Texture2D> picture, memory;
    UINT width, height;
    Screen(ID3D11Device* device, UINT w, UINT h) : width(w), height(h) {
        D3D11_TEXTURE2D_DESC desc{w, h, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
        Must(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &picture)), "a target");
        desc.Usage = D3D11_USAGE_STAGING, desc.BindFlags = 0, desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Must(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &memory)), "memory to read it");
    }
    std::vector<Pixel> Read(ID3D11DeviceContext* context) {
        context->CopyResource(memory.Get(), picture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Must(SUCCEEDED(context->Map(memory.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "it maps");
        std::vector<Pixel> pixels(width * height);
        for (UINT y = 0; y < height; ++y) std::memcpy(&pixels[y * width], static_cast<const char*>(mapped.pData) + y * mapped.RowPitch, width * 4);
        context->Unmap(memory.Get(), 0);
        return pixels;
    }
};

}  // namespace

int main() {
    Gpu gpu;
    std::string error;
    const auto stage = render::RecordStage::Create(gpu.device.Get(), gpu.queue.Get(), kImage, kEye, kTall, error);
    Must(!!stage, error.c_str());
    const auto hand_over = [&](ID3D12Resource* eyes, const render::RecordPicture& picture) {
        const bool copied = stage->Copy(gpu.list.Get(), eyes, picture);
        gpu.Finish();
        stage->Submitted(true);
        gpu.Wait();
        return copied;
    };
    Check(!stage->Newest(), "nothing to show before the first picture");
    Screen screen(stage->device(), 128, 72);
    const POINT corner{};
    Check(!stage->Draw(screen.picture.Get(), corner, 128, 72, core::MapWhole(1, 1)), "and nothing to draw");

    const auto first = Eyes(gpu, 10), second = Eyes(gpu, 200);
    render::RecordPicture told;
    told.flat = 1.5f;
    {
        BarrierSpy spy(gpu);
        Check(hand_over(first.Get(), told), "the first picture is taken");
        D3D12_RESOURCE_STATES left{};
        Check(spy.Count(first.Get()) == 2 && spy.Follows(first.Get(), kTarget, left) && left == kTarget, "the headset's image is given back as it came");
    }
    const auto* seen = stage->Newest();
    Check(seen && seen->flat == 1.5f, "it comes with what was said of it");

    // Twice as wide, the same height: red must still grow evenly from side to side, and the bytes must be those of the headset.
    Check(stage->Draw(screen.picture.Get(), corner, 128, 72, core::MapWhole(1, 1)), "it is drawn");
    auto pixels = screen.Read(stage->context());
    int off = 0;
    for (UINT y = 4; y < 68; ++y) for (UINT x = 8; x < 120; ++x) {
        const auto pixel = pixels[y * 128 + x];  // blue first
        off = std::max({off, std::abs(static_cast<int>(Channel(pixel, 2)) - static_cast<int>(std::lround((x + .5) * 2 - 2))),
                        std::abs(static_cast<int>(Channel(pixel, 1)) - static_cast<int>(y * 3)), std::abs(static_cast<int>(Channel(pixel, 0)) - 10)});
    }
    Check(off <= 1, "every place shows the left eye's own bytes");

    // A map that reaches past the right and the lower side.
    Check(stage->Draw(screen.picture.Get(), corner, 128, 72, {{{1, 0, .5f, 0}, {0, 1, .5f, 0}, {0, 0, 1, 0}}}), "a moved one is drawn");
    pixels = screen.Read(stage->context());
    Check(pixels[10 * 128 + 100] == Bytes(0, 0, 0, 255) && pixels[60 * 128 + 10] == Bytes(0, 0, 0, 255), "past the picture it is black, not the other eye");
    Check(std::abs(static_cast<int>(Channel(pixels[10 * 128 + 20], 2)) - 167) <= 1, "and inside it is moved by just that much");

    // The compositor gives a corner of a larger texture.
    Check(stage->Draw(screen.picture.Get(), {64, 0}, 64, 72, core::MapWhole(1, 1)), "a corner is drawn");
    const auto after = screen.Read(stage->context());
    Check(std::equal(after.begin() + 640, after.begin() + 640 + 64, pixels.begin() + 640), "nothing left of the corner changes");
    Check(std::abs(static_cast<int>(Channel(after[640 + 64 + 32], 2)) - 128) <= 2, "and the picture fills the rest");

    told.flat = 2.5f;
    Check(hand_over(second.Get(), told), "a second picture is taken while the first is shown");
    Check(stage->Newest()->flat == 2.5f && stage->Draw(screen.picture.Get(), corner, 128, 72, core::MapWhole(1, 1)), "it takes the place of the first");
    Check(Channel(screen.Read(stage->context())[640 + 64], 0) == 200, "with its own bytes");

    // Nobody shows them: the places run out and the headset's thread is told so, with nothing recorded.
    int taken = 0;
    while (taken < 10 && hand_over(first.Get(), told)) ++taken;
    Check(taken >= 2 && taken <= 3, "with no reader there is an end to the places, and no wait");
    {
        BarrierSpy spy(gpu);
        Check(!hand_over(first.Get(), told) && spy.seen.empty(), "a refused picture touches nothing");
    }
    Check(!!stage->Newest(), "the reader comes back");
    Check(hand_over(first.Get(), told), "and there is room again");

    Check(stage->Copy(gpu.list.Get(), first.Get(), told) || stage->Newest(), "a list is begun");
    stage->Submitted(false);
    gpu.Finish();
    Check(!!stage->Newest(), "a list that never ran leaves the last picture");

    const auto tiny = gpu.Texture(kImage, 32, 32, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
    Check(!stage->Copy(gpu.list.Get(), tiny.Get(), told) && !stage->Copy(gpu.list.Get(), nullptr, told), "an image of another size is not taken");
    Check(!render::RecordStage::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, kEye, kTall, error) && !error.empty(),
          "a format that a window does not show is refused");
    stage->WaitForCopies();
    return 0;
}
