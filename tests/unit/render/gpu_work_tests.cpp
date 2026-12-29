// The GPU is held back on purpose, so the test sees whether the mod waits for it. Software D3D12: no graphics card needed.
#include "render/gpu_work.h"

#include <dxgi1_4.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>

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
    ComPtr<ID3D12Fence> gate;
    const D3D12_COMMAND_QUEUE_DESC description{};
    Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&software))) &&
              SUCCEEDED(D3D12CreateDevice(software.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) &&
              SUCCEEDED(device->CreateCommandQueue(&description, IID_PPV_ARGS(&queue))) &&
              SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))),
          "software D3D12");
    std::string error;
    const auto nothing = [](ID3D12GraphicsCommandList*) {};

    auto work = render::GpuWork::Create(device.Get(), queue.Get(), error);
    Check(work != nullptr, "the work starts");
    queue->Wait(gate.Get(), 1);  // from here on the GPU does nothing until the gate opens
    for (int i = 0; i < 5; ++i) Check(work->available() && work->TryOverlay(nothing, error), "five overlays fit without waiting");
    Check(!work->TryOverlay(nothing, error) && error.empty() && work->submitted() == 5 && work->available(),
          "an overlay cannot take the last allocator from the next pair");
    Check(work->Run(nothing, error), "the next pair can still go in without waiting");
    Check(!work->available(), "a seventh would wait");
    Check(work->submitted() == 6 && work->finished(0) && !work->finished(1) && !work->retired(), "nothing has finished yet");

    bool recorded = false;
    auto attempt = std::async(std::launch::async, [&] {
        return work->TryOverlay([&](ID3D12GraphicsCommandList*) { recorded = true; }, error);
    });
    Check(attempt.wait_for(std::chrono::seconds(2)) == std::future_status::ready && !attempt.get() &&
              !recorded && error.empty() && work->submitted() == 6 && work->allocator_waits() == 0,
          "an overlay skips a busy queue without a wait, an error or a recording");

    std::atomic<bool> seventh = false;
    std::thread game([&] { seventh = work->Run(nothing, error); });
    Sleep(200);
    Check(!seventh, "the seventh waits: its memory is still in use");
    gate->Signal(1);
    game.join();
    Check(work->finished(1), "the first has finished");
    Check(seventh, "and goes in when the GPU is done with the first");

    work->Wait();
    const auto waits = work->allocator_waits();
    for (int i = 0; i < 12; ++i) {
        Check((i & 1) ? work->TryOverlay(nothing, error) : work->Run(nothing, error), "the next allocator has retired");
        work->Wait();
    }
    Check(work->submitted() == 19 && work->allocator_waits() == waits, "no blocking fence call for an allocator already free");

    // How long the card is at a list, told once its memory is used again. Overlays are not in it.
    D3D12_RESOURCE_DESC large{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 1024, 1024, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                              D3D12_RESOURCE_FLAG_NONE};
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> from, to;
    Check(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &large, D3D12_RESOURCE_STATE_COPY_SOURCE, nullptr, IID_PPV_ARGS(&from))) &&
              SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &large, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&to))),
          "two large pictures");
    auto timed = render::GpuWork::Create(device.Get(), queue.Get(), error);
    const auto large_copy = [&](ID3D12GraphicsCommandList* list) { list->CopyResource(to.Get(), from.Get()); };
    LARGE_INTEGER began{}, ended{}, rate{};
    QueryPerformanceFrequency(&rate);
    double longest = 0;
    const auto run = [&](UINT count) {
        bool ran = true;
        for (UINT i = 0; i < count; ++i) {
            QueryPerformanceCounter(&began);
            ran &= timed->Run(large_copy, error);
            timed->Wait();
            QueryPerformanceCounter(&ended);
            longest = std::max(longest, static_cast<double>(ended.QuadPart - began.QuadPart) * 1e6 / static_cast<double>(rate.QuadPart));
            ran &= timed->TryOverlay(nothing, error);
            timed->Wait();
        }
        return ran;
    };
    Check(run(render::GpuWork::kTimed - 1) && timed->least_us() == 0, "nothing is said before enough of them ran");
    Check(run(12) && timed->least_us() > 0 && timed->least_us() <= longest, "then the least that a list took, and an overlay is none");
    std::printf("  least %u us, longest with the wait %.0f us\n", timed->least_us(), longest);
    timed.reset();

    // A second queue, of the other kind, that goes on where the first is done.
    const D3D12_COMMAND_QUEUE_DESC compute{D3D12_COMMAND_LIST_TYPE_COMPUTE};
    ComPtr<ID3D12CommandQueue> other;
    Check(SUCCEEDED(device->CreateCommandQueue(&compute, IID_PPV_ARGS(&other))), "a compute queue");
    auto beside = render::GpuWork::Create(device.Get(), other.Get(), error);
    Check(beside && work->After(*beside), "nothing to wait for yet");
    queue->Wait(gate.Get(), 2);
    Check(work->Run(nothing, error), "one more");
    Check(beside->Run(nothing, error), "a list of its own on the compute queue");
    beside->Wait();
    Check(beside->finished(1), "which does not wait for the first queue by itself");
    Check(beside->After(*work) && beside->Run(nothing, error), "the next one goes after that list");
    Sleep(200);
    Check(!beside->finished(2), "and the card does not begin it before");
    std::atomic<bool> gone = false;
    std::thread stop([&] {
        work.reset();
        gone = true;
    });
    Sleep(200);
    Check(!gone, "the work cannot go while the GPU is on it");
    gate->Signal(2);
    stop.join();
    beside->Wait();
    Check(beside->finished(2), "the list that went after it is done too");
    Check(gone, "and goes once the GPU is done");
}
