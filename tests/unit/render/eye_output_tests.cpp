// The right half of a game's picture goes to a picture of its own and back. Software D3D12.
#include "render/eye_output.h"
#include "render/sky_motion.h"

#include <dxgi1_4.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "render/gpu_work.h"
#include "region_bench.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT kWidth = 64, kHeight = 16, kSplit = 32;
constexpr auto kUav = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr auto kBoth = D3D12_RESOURCE_STATES(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) {
        std::fflush(stdout);
        std::_Exit(1);
    }
}

struct Bench {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    std::unique_ptr<render::GpuWork> gpu;

    Bench() {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> software;
        const D3D12_COMMAND_QUEUE_DESC description{};
        std::string error;
        Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&software))) &&
                  SUCCEEDED(D3D12CreateDevice(software.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) &&
                  SUCCEEDED(device->CreateCommandQueue(&description, IID_PPV_ARGS(&queue))) &&
                  (gpu = render::GpuWork::Create(device.Get(), queue.Get(), error)) != nullptr,
              "software D3D12");
    }

    ComPtr<ID3D12Resource> Make(const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
        const D3D12_HEAP_PROPERTIES heap{type};
        ComPtr<ID3D12Resource> made;
        Check(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made))), "a resource");
        return made;
    }
    ComPtr<ID3D12Resource> Picture(DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = kWidth;
        desc.Height = kHeight;
        desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Flags = flags;
        return Make(desc, D3D12_HEAP_TYPE_DEFAULT, state);
    }
    void Run(const std::function<void(ID3D12GraphicsCommandList*)>& record) {
        std::string error;
        Check(gpu->Run(record, error), "the commands run");
        gpu->Wait();
        Check(SUCCEEDED(device->GetDeviceRemovedReason()), "the device goes on");
    }

    // Four bytes a pixel, one for the hint. A stencil picture transfers only its depth plane.
    std::vector<std::uint32_t> Transfer(ID3D12Resource* picture, D3D12_RESOURCE_STATES state, const std::vector<std::uint32_t>* write) {
        const auto desc = picture->GetDesc();
        const auto width = static_cast<std::size_t>(desc.Width), height = static_cast<std::size_t>(desc.Height);
        constexpr std::size_t kPitch = 256;
        D3D12_RESOURCE_DESC flat{};
        flat.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        flat.Width = kPitch * height;
        flat.Height = flat.DepthOrArraySize = flat.MipLevels = 1;
        flat.SampleDesc.Count = 1;
        flat.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const auto buffer = Make(flat, write ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK,
                                 write ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST);
        std::byte* data = nullptr;
        Check(SUCCEEDED(buffer->Map(0, nullptr, reinterpret_cast<void**>(&data))), "map");
        const bool mask = desc.Format == DXGI_FORMAT_R8_UNORM;
        if (write) for (std::size_t y = 0; y < height; ++y) {
            if (mask) for (std::size_t x = 0; x < width; ++x) data[y * kPitch + x] = static_cast<std::byte>((*write)[y * width + x]);
            else std::memcpy(data + y * kPitch, write->data() + y * width, width * 4);
        }
        Run([&](ID3D12GraphicsCommandList* list) {
            const auto during = write ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_SOURCE;
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Transition = {picture, 0, state, during};
            if (state != during) list->ResourceBarrier(1, &barrier);
            D3D12_TEXTURE_COPY_LOCATION texture{picture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, memory{};
            memory.pResource = buffer.Get();
            memory.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            memory.PlacedFootprint.Footprint = {desc.Format == DXGI_FORMAT_R32G8X24_TYPELESS ? DXGI_FORMAT_R32_TYPELESS : desc.Format,
                                                static_cast<UINT>(width), static_cast<UINT>(height), 1, static_cast<UINT>(kPitch)};
            list->CopyTextureRegion(write ? &texture : &memory, 0, 0, 0, write ? &memory : &texture, nullptr);
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
            if (state != during) list->ResourceBarrier(1, &barrier);
        });
        std::vector<std::uint32_t> pixels(width * height);
        if (!write) for (std::size_t y = 0; y < height; ++y) {
            if (mask) for (std::size_t x = 0; x < width; ++x) pixels[y * width + x] = static_cast<unsigned>(data[y * kPitch + x]);
            else std::memcpy(pixels.data() + y * width, data + y * kPitch, width * 4);
        }
        buffer->Unmap(0, nullptr);
        return pixels;
    }
};

std::uint32_t Number(std::size_t x, std::size_t y) { return static_cast<std::uint32_t>(1000 + y * 100 + x); }

std::vector<std::uint32_t> Numbered() {
    std::vector<std::uint32_t> pixels;
    for (std::size_t y = 0; y < kHeight; ++y) for (std::size_t x = 0; x < kWidth; ++x) pixels.push_back(Number(x, y));
    return pixels;
}

// Everything of the eye at the corner, as wide as the game's picture holds an eye.
void CheckEye(const std::vector<std::uint32_t>& pixels, std::size_t pitch, const render::EyePlace& place, const char* what) {
    bool all = true;
    for (std::size_t y = 0; y < place.height; ++y)
        for (std::size_t x = 0; x < place.width; ++x) all &= pixels[y * pitch + x] == Number(place.left + x, y);
    Check(all, what);
}

}  // namespace

int main() {
    Bench bench;
    std::string why;
    const auto numbers = Numbered();
    {
        const auto z=bench.Picture(DXGI_FORMAT_R32G8X24_TYPELESS,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,kBoth);
        const auto v=bench.Picture(DXGI_FORMAT_R16G16_FLOAT,D3D12_RESOURCE_FLAG_NONE,kBoth);
        const render::EyePlace where{kSplit,kSplit,kHeight};
        std::vector<std::uint32_t> plane(kWidth*kHeight,0);
        for (UINT i=0;i<plane.size();++i) {
            if (i%3==1) plane[i]=0x3f000000;
            if (i%3==2) plane[i]=0x30800000;  // a very distant solid, not the clear value
        }
        bench.Transfer(z.Get(),kBoth,&plane);
        bench.Transfer(v.Get(),kBoth,&numbers);
        auto* tile=render::EyeInput(v.Get(),where,why);
        Check(tile!=nullptr,"the regular right motion tile exists");
        const render::EyeWarp rows{{
            1,0,1,-1.f/16, 0,1,1,1.f/8, 0,0,1,0,
            1,0,-2,-1.f/32, 0,1,1,1.f/8, 0,0,1,0},{},1};
        for (int i=0;i<2;++i) {
            ID3D12Resource* first=nullptr;
            bench.Run([&](ID3D12GraphicsCommandList* list){
                const render::EyeSource motion{tile,v.Get(),kBoth};
                Check(!render::SkyMotion(list,where,motion,v.Get(),kBoth,rows,true,why),"refuse a motion map as depth");
                Check(!render::SkyMotion(list,where,motion,z.Get(),kUav,rows,true,why),"refuse a writable depth plane");
                first=render::SkyMotion(list,where,motion,z.Get(),kBoth,rows,true,why);
                Check(first && first!=tile,first?"two private inputs":why.c_str());
            });
            for (int j=0;j<2;++j) {
                auto* eye=j ? tile : first;
                const auto data=bench.Transfer(eye,render::kEyeInputState,nullptr);
                bool ok=true;
                for (UINT y=0;y<kHeight;++y) for (UINT x=0;x<kSplit;++x) {
                    const auto k=y*kWidth+x+kSplit*j;
                    const auto wanted=plane[k]?numbers[k]:(j?0x30002c00u:0x3000ac00u);
                    ok &= data[y*eye->GetDesc().Width+x]==wanted;
                }
                Check(ok,"reproject the clear pixels once per eye and keep every geometric motion bit");
            }
            Check(bench.Transfer(v.Get(),kBoth,nullptr)==numbers && bench.Transfer(z.Get(),kBoth,nullptr)==plane,
                  "preserve native motion and scene depth, including on reuse");
        }
        why.clear();
    }

    const auto output = bench.Picture(DXGI_FORMAT_R32_UINT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, kUav);
    const render::EyePlace right{kSplit, kWidth - kSplit, kHeight};
    auto* own = render::EyeOutput(output.Get(), right, why);
    Check(own && why.empty() && own->GetDesc().Width >= right.width, "an output of its own");
    Check(render::EyeOutput(output.Get(), right, why) == own, "a later version of the mod finds the same one");
    bench.Transfer(output.Get(), kUav, &numbers);
    auto mark = std::vector<std::uint32_t>(static_cast<std::size_t>(own->GetDesc().Width) * kHeight, 7);
    bench.Transfer(own, kUav, &mark);
    bench.Run([&](ID3D12GraphicsCommandList* list) { render::PutInPlace(list, own, output.Get(), right); });
    const auto joined = bench.Transfer(output.Get(), kUav, nullptr);
    bool placed = true;
    for (std::size_t i = 0; i < joined.size(); ++i) placed &= joined[i] == (i % kWidth >= kSplit ? 7u : numbers[i]);
    Check(placed, "the right half comes from the eye, and the left half stays");

    for (const auto format : {DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32G8X24_TYPELESS}) {
        const bool depth = format != DXGI_FORMAT_R32_UINT;
        const auto input = bench.Picture(format, depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_NONE, kBoth);
        bench.Transfer(input.Get(), kBoth, &numbers);
        for (const auto& place : {right, render::EyePlace{16, 16, 8}}) {  // drawn at full size, and smaller
            auto* eye = render::EyeInput(input.Get(), place, why);
            Check(eye && (!depth || eye->GetDesc().Format == DXGI_FORMAT_R32_FLOAT), "an input of its own, with the depth as numbers");
            bench.Run([&](ID3D12GraphicsCommandList* list) { render::TakeFromPlace(list, place, {eye, input.Get(), kBoth}); });
            CheckEye(bench.Transfer(eye, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr),
                     static_cast<std::size_t>(eye->GetDesc().Width), place, "the eye starts at the corner");
        }
        Check(bench.Transfer(input.Get(), kBoth, nullptr) == numbers, "the game's picture is as it was");
    }

    Check(!render::EyeOutput(output.Get(), {kSplit, kSplit + 1, kHeight}, why) && !why.empty(), "an eye beyond the edge is refused");
    const auto plain = bench.Picture(DXGI_FORMAT_R32_UINT, D3D12_RESOURCE_FLAG_NONE, kBoth);
    Check(!render::EyeHint(plain.Get(), right, kWidth, kHeight, kBoth, why), "only the observed R8 format is a hint");
    const auto mask = bench.Picture(DXGI_FORMAT_R8_UNORM, D3D12_RESOURCE_FLAG_NONE, kBoth);
    auto marks = numbers;
    for (auto& value : marks) value &= 0xff;
    bench.Transfer(mask.Get(), kBoth, &marks);
    const render::EyePlace scaled{16, 16, 8};
    Check(!render::EyeHint(mask.Get(), scaled, kWidth * 2, kHeight, kBoth, why) &&
          !render::EyeHint(mask.Get(), scaled, kWidth, kHeight, D3D12_RESOURCE_STATE_COPY_SOURCE, why),
          "an unexpected extent or state keeps the existing tag path");
    auto* hint = render::EyeHint(mask.Get(), scaled, kWidth, kHeight, kBoth, why);
    Check(hint && hint->GetDesc().Format == DXGI_FORMAT_R8_UNORM, "the hint retains its single channel");
    bench.Transfer(plain.Get(), kBoth, &numbers);
    auto* private_vectors = render::EyeInput(plain.Get(), scaled, why);
    Check(private_vectors != nullptr, "motion can be copied together with the hint");
    for (auto place : {scaled, right}) {
        Check(render::EyeHint(mask.Get(), place, kWidth, kHeight, kBoth, why) == hint, "a scale change reuses the same hint");
        bench.Run([&](ID3D12GraphicsCommandList* list) {
            render::TakeFromPlace(list, place, {private_vectors, plain.Get(), kBoth}, {hint, mask.Get(), kBoth});
        });
        CheckEye(bench.Transfer(private_vectors, render::kEyeInputState, nullptr), static_cast<std::size_t>(private_vectors->GetDesc().Width),
                 place, "the motion tile is intact when the hint is copied with it");
        const auto pixels = bench.Transfer(hint, render::kEyeInputState, nullptr);
        const auto pitch = static_cast<std::size_t>(hint->GetDesc().Width);
        bool correct = true;
        for (UINT y = 0; y < place.height; ++y)
            for (UINT x = 0; x < place.width; ++x)
                correct &= pixels[y * pitch + x] == marks[y * kWidth + place.left + x];
        Check(correct, "each right-eye hint byte is at the origin, including when the drawing occupies only a corner");
    }
    Check(bench.Transfer(mask.Get(), kBoth, nullptr) == marks, "the shared mask remains intact for the left eye");
    {
        bench::Gpu gpu;
        bench::BarrierSpy spy(gpu);
        const auto vectors = gpu.Texture(DXGI_FORMAT_R16G16_FLOAT, kWidth, kHeight, D3D12_RESOURCE_FLAG_NONE, kBoth);
        const auto hints = gpu.Texture(DXGI_FORMAT_R8_UNORM, kWidth, kHeight, D3D12_RESOURCE_FLAG_NONE, kBoth);
        auto* motion = render::EyeInput(vectors.Get(), right, why);
        auto* own_hint = render::EyeHint(hints.Get(), right, kWidth, kHeight, kBoth, why);
        Check(motion && own_hint, "two inputs for the same eye");
        render::TakeFromPlace(gpu.list.Get(), right, {motion, vectors.Get(), kBoth}, {own_hint, hints.Get(), kBoth});
        gpu.Finish();
        Check(spy.seen.size() == 8 && spy.seen[2].after == D3D12_RESOURCE_STATE_COPY_SOURCE &&
                  spy.seen[3].after == D3D12_RESOURCE_STATE_COPY_DEST, "both inputs enter copying before either leaves");
        D3D12_RESOURCE_STATES end{};
        Check(spy.Follows(vectors.Get(), kBoth, end) && end == kBoth && spy.Follows(hints.Get(), kBoth, end) && end == kBoth &&
                  spy.Follows(motion, render::kEyeInputState, end) && end == render::kEyeInputState &&
                  spy.Follows(own_hint, render::kEyeInputState, end) && end == render::kEyeInputState,
              "both inputs and both copies return to their own states");
    }
    Check(!render::EyeOutput(plain.Get(), right, why), "so is an output that no shader can write");
    Check(render::EyeInput(plain.Get(), {48, 16, kHeight}, why) != nullptr, "a narrow eye gets room for half of the picture");
    Check(render::EyeInput(plain.Get(), right, why) != nullptr, "so a wider one fits later");
    Check(!render::EyeInput(plain.Get(), {0, kWidth, kHeight}, why), "but never a whole picture in the room of an eye");
    return 0;
}
