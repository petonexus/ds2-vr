// The GPU is held back on purpose, so the test sees what the ring does while nothing finishes. Software D3D12.
#include "render/frame_ring.h"
#include "render/keep_on_card.h"

#include <dxgi1_4.h>

#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    std::fflush(stdout);
    if (!ok) std::_Exit(1);
}

}  // namespace

int main() {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> software;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> gate, done;
    const D3D12_COMMAND_QUEUE_DESC description{};
    Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&software))) &&
              SUCCEEDED(D3D12CreateDevice(software.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) &&
              SUCCEEDED(device->CreateCommandQueue(&description, IID_PPV_ARGS(&queue))) &&
              SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))) &&
              SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&done))),
          "software D3D12");
    const auto buffer = [&](UINT width, DXGI_FORMAT format) {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = 32;
        desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        ComPtr<ID3D12Resource> made;
        Check(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_PRESENT, nullptr,
                                                        IID_PPV_ARGS(&made))), "a picture of the game");
        return made;
    };
    auto settle = [&, value = UINT64{0}]() mutable {
        queue->Signal(done.Get(), ++value);
        done->SetEventOnCompletion(value, nullptr);
    };
    constexpr auto kColor = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    const auto first = buffer(64, DXGI_FORMAT_R8G8B8A8_UNORM);
    std::string error;
    auto ring = render::FrameRing::Create(device.Get(), queue.Get(), error);
    Check(ring && !ring->Newest(), "an empty ring has nothing to show");

    Check(ring->Push(first.Get(), kColor, 1, 100, true, {0, core::HeadMiss::Stale}), "take the first picture");
    Check(render::Ranks().given == 1 && !render::Ranks().refused, "a full card keeps the picture longer than plain textures");
    const auto held = ring->Newest();
    Check(held && held->id == 1 && held->flat && held->width == 64 && held->qpc == 100 &&
              held->texture->GetDesc().Format == DXGI_FORMAT_R8G8B8A8_TYPELESS, "it can be read as it is and as sRGB");
    Check(!held->halves, "the screen shows one picture to both eyes");
    for (std::uint64_t id = 2; id < 40; ++id) {
        settle();
        Check(ring->Push(first.Get(), kColor, id, 0, false, id) && ring->Newest()->id == id && held->id == 1 &&
                  ring->Newest()->head.serial == id && held->head.miss == core::HeadMiss::Stale,
              "newer pictures never touch the one that is held");
    }
    Check(ring->Newest()->halves, "a picture for the eyes has one for each");
    settle();
    Check(ring->Push(first.Get(), kColor, 40, 0, true, {}, nullptr, {}, true) && ring->Newest()->flat && ring->Newest()->halves,
          "and so has one for the screen, when it says so");
    Check(ring->pushed() == 40 && ring->skipped() == 0, "nothing was skipped");
    Check(ring->behind() == 0, "a card that keeps up has no copy waiting");

    settle();
    queue->Wait(gate.Get(), 1);  // from here on the GPU does nothing until the gate opens
    unsigned taken = 0;
    for (std::uint64_t id = 100; id < 110; ++id) taken += ring->Push(first.Get(), kColor, id, 0, false);
    Check(taken == 3 && ring->skipped() == 7, "with one held and the GPU late, three more fit and the rest are skipped without waiting");
    Check(ring->behind() == 2, "the third picture finds two copies waiting on the card");
    gate->Signal(1);
    settle();

    const auto second = buffer(128, DXGI_FORMAT_R10G10B10A2_UNORM);
    Check(ring->Push(second.Get(), DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020, 200, 0, true) && ring->Newest()->width == 128 &&
              held->width == 64, "a new size or format gets a texture of its own");
    Check(!ring->Push(nullptr, kColor, 201, 0, true) && ring->Newest()->id == 200, "nothing is no picture");

    // At most three slots can be held here: held, the newest, and one that the reader took. The GPU is caught up.
    std::atomic<bool> seen = false, stop = false;
    std::thread reader([&] {
        while (!stop) {
            const auto latest = ring->Newest();
            if (latest && latest->id >= 200) seen = true;
        }
    });
    while (!seen) std::this_thread::yield();
    const auto skipped = ring->skipped();
    for (UINT64 id = 202; id < 458; ++id) {
        settle();
        ring->Push(first.Get(), kColor, id, 0, false);
    }
    stop = true;
    reader.join();
    Check(ring->skipped() == skipped && ring->Newest()->id == 457,
          "reading the newest picture never costs the writer a free slot");

    // A reader with a queue of its own that stood still for a while.
    const auto Ids = [](const auto& found) {
        std::vector<std::uint64_t> ids;
        for (const auto& picture : found)
            if (picture) ids.push_back(picture->id);
        return ids;
    };
    using List = std::vector<std::uint64_t>;
    Check(Ids(ring->After(0)) == List{457}, "a ring whose reader shares the queue keeps the newest alone");
    auto apart = render::FrameRing::Create(device.Get(), queue.Get(), error, true);
    Check(apart && Ids(apart->After(0)).empty(), "nothing came yet");
    std::vector<std::shared_ptr<const render::RingPicture>> kept;
    for (std::uint64_t id = 1; id <= 2; ++id) settle(), apart->Push(first.Get(), kColor, id, 0, false), kept.push_back(apart->Newest());
    Check(Ids(apart->After(2)).empty() && Ids(apart->After(1)) == List{2}, "what was seen does not come again");
    for (std::uint64_t id = 3; id <= 4; ++id) settle(), apart->Push(first.Get(), kColor, id, 0, false);
    Check(Ids(apart->After(2)) == List{3, 4}, "two that came in a stop are there in their order");
    for (std::uint64_t id = 5; id <= 9; ++id) settle(), apart->Push(first.Get(), kColor, id, 0, false);
    Check(Ids(apart->After(4)) == List{7, 8, 9} && kept[0]->id == 1 && kept[1]->id == 2, "after a longer one the last three, and what is held stays");
    settle();
    for (std::uint64_t seen_until = 9; kept.size() < 5; seen_until = kept.back()->publication) {
        apart->Push(first.Get(), kColor, seen_until + 1, 0, false);
        settle();
        kept.push_back(apart->Newest());
    }
    // Five are held, so with the newest there is one place left, and nothing for two earlier ones.
    bool all = true;
    for (std::uint64_t id = 13; id < 40; ++id) {
        settle();
        all &= apart->Push(first.Get(), kColor, id, 0, false) && apart->Newest()->id == id;
    }
    Check(all && !apart->skipped(), "the earlier ones never cost a new picture its place");

    stop = false;
    std::atomic<unsigned> wrong = 0, looks = 0;
    kept.clear();
    std::thread slow([&] {
        std::uint64_t last = 0;
        while (!stop) {
            for (const auto& picture : apart->After(last)) {
                if (!picture) continue;
                wrong += picture->publication <= last;
                last = picture->publication;
            }
            ++looks;
        }
    });
    for (std::uint64_t id = 40; id < 400; ++id) settle(), apart->Push(first.Get(), kColor, id, 0, false);
    stop = true;
    slow.join();
    Check(!wrong && looks && !apart->skipped(), "a reader and the writer at once: always in order, and nothing skipped");

    {
        // What a copy holds for the card goes back once the card is done, not when its slot gets its next picture.
        const auto lent = std::make_shared<int>(0);
        const render::FrameRing::Fill fill = [&](ID3D12GraphicsCommandList* list, ID3D12Resource* from, ID3D12Resource* to, render::FrameRing::Held& holds) {
            list->CopyResource(to, from);
            holds.push_back(lent);
            return true;
        };
        settle();
        Check(ring->Push(first.Get(), kColor, 500, 0, false, {}, nullptr, fill) && lent.use_count() == 2, "a copy holds what the card still reads");
        const auto filled = ring->Newest();  // its slot is not free, so nothing takes it again
        settle();
        Check(ring->Push(first.Get(), kColor, 501, 0, false) && filled->id == 500 && lent.use_count() == 1, "and gives it back when the card is done");
        const render::FrameRing::Fill none = [](ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, render::FrameRing::Held&) { return false; };
        settle();
        Check(!ring->Push(first.Get(), kColor, 502, 0, false, {}, nullptr, none) && ring->Newest()->id == 501, "a picture that was not made is not shown");
    }
}
