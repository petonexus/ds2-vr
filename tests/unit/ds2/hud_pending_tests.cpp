// Exercise the lifetime of the actual subtitle copy on a deliberately stalled software command queue.
#include "../render/region_bench.h"
#include "ds2/hud_capture.h"
#include <wincodec.h>

#include <array>
#include <thread>

namespace {

void SaveAlpha(bench::Gpu& gpu, ds2::HudCapture& owner, const live::Presented& frame) {
    using namespace bench;
    const auto first = Bytes(0, 0, 0, 149), second = Bytes(17, 99, 53, 221);
    std::vector<Pixel> pixels(64 * 64, first);
    pixels[1] = second;
    const auto image = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, 64, pixels, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const auto ticket = owner.Request();
    owner.Supply(ticket, frame, {image, D3D12_RESOURCE_STATE_COPY_SOURCE});
    gpu.Wait();
    const auto copy = owner.Take(ticket);
    Must(copy && copy->snapshot && copy->error.empty(), "capture the known interface");
    Must(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "start the PNG codec");
    const auto path = std::filesystem::temp_directory_path() / (L"ds2-hud-alpha-" + std::to_wstring(GetCurrentProcessId()) + L".png");
    std::string error;
    std::array<Pixel, 2> saved{};
    bool decoded = copy->snapshot->Save(path, error, true);
    {
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> png;
        ComPtr<IWICBitmapSource> rgba;
        const WICRect pair{0, 0, 2, 1};
        decoded = decoded &&
            SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) &&
            SUCCEEDED(decoder->GetFrame(0, &png)) && SUCCEEDED(WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA, png.Get(), &rgba)) &&
            SUCCEEDED(rgba->CopyPixels(&pair, sizeof saved, sizeof saved, reinterpret_cast<BYTE*>(saved.data())));
    }
    CoUninitialize();
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    Check(decoded && saved == std::array{first, second}, "the HUD PNG keeps alpha independently of colour");
}

}  // namespace

int main() {
    using namespace bench;
    using namespace ds2;
    Gpu gpu;
    ComPtr<ID3D12Fence> gate;
    Must(SUCCEEDED(gpu.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))), "create test gate");
    auto image = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 64, 64, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const auto refs = [&] { image->AddRef(); return image->Release(); };
    const auto clean = refs();
    Must(SUCCEEDED(gpu.queue->Wait(gate.Get(), 1)), "hold the software queue");
    const live::Presented frame{gpu.device.Get(), gpu.queue.Get(), nullptr, 1, 1, 0};
    HudCapture owner;
    const auto first = owner.Request();
    Must(first != 0 && owner.wanted() == first && !owner.Request(), "one active command");
    owner.Supply(first, frame, {image, D3D12_RESOURCE_STATE_COPY_SOURCE});
    Must(!owner.wanted() && !owner.Take(first), "a real interface copy is still pending");
    owner.Cancel(first);
    const bool held = refs() > clean;
    Check(!owner.Request(), "a timeout cannot discard an unretired HUD command");
    Must(SUCCEEDED(gate->Signal(1)), "unblock the software queue");
    gpu.Wait();
    const auto second = owner.Request();
    Check(second && second != first, "a new command can retire the old storage");
    Check(held, "the HUD command owns its source until the copy has retired");
    Check(refs() == clean, "retiring the HUD copy releases its source");
    owner.Supply(first, frame, {image, D3D12_RESOURCE_STATE_COPY_SOURCE});
    owner.Cancel(first);
    Check(owner.wanted() == second, "a late presentation and cancel cannot satisfy the next request");
    owner.Supply(second, frame, {image, D3D12_RESOURCE_STATE_COPY_SOURCE});
    gpu.Wait();
    Check(!owner.Take(first), "a timed-out reader cannot take the new result");
    auto picture = owner.Take(second);
    Check(picture && picture->error.empty() && picture->snapshot && picture->source.picture == image,
          "the next command gets its own completed snapshot");
    const auto key = picture->retention;
    UINT bytes = 0;
    Check(SUCCEEDED(gpu.queue->GetPrivateData(key, &bytes, nullptr)) && bytes == sizeof(IUnknown*),
          "a submitted diagnostic has native ownership if the module is stopped");
    picture.reset();
    bytes = 0;
    Check(FAILED(gpu.queue->GetPrivateData(key, &bytes, nullptr)) && refs() == clean,
          "the queue releases the reservation after a normal readback");
    const auto fresh = owner.Request(5);
    owner.Supply(fresh, frame, {image, D3D12_RESOURCE_STATE_COPY_SOURCE, 5});
    Check(owner.wanted() == fresh, "the previous composite cannot satisfy a request for the current gesture");
    owner.Supply(fresh, frame, {image, D3D12_RESOURCE_STATE_COPY_SOURCE, 6});
    gpu.Wait();
    auto captured = owner.Take(fresh);
    Check(captured && captured->source.composite == 6, "the first later composite fulfils the capture");
    captured.reset();
    SaveAlpha(gpu, owner, frame);
    const auto invalid = owner.Request();
    auto unsupported = gpu.Texture(DXGI_FORMAT_R32_FLOAT, 64, 64, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    owner.Supply(invalid, frame, {unsupported, D3D12_RESOURCE_STATE_COPY_SOURCE});
    auto rejected = owner.Take(invalid);
    Check(rejected && !rejected->submitted && !rejected->error.empty(), "a failed recording has no pending GPU lifetime");
    // A command list of type DIRECT cannot run on a copy queue. Use a rejected format
    // so the negative control can run on the previous implementation without submitting it.
    D3D12_COMMAND_QUEUE_DESC other{};
    other.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    ComPtr<ID3D12CommandQueue> transfer;
    Must(SUCCEEDED(gpu.device->CreateCommandQueue(&other, IID_PPV_ARGS(&transfer))), "make a copy-only queue");
    const live::Presented wrong{gpu.device.Get(), transfer.Get(), nullptr, 1, 1, 0};
    const auto next = owner.Request();
    owner.Supply(next, wrong, {unsupported, D3D12_RESOURCE_STATE_COPY_SOURCE});
    Check(owner.wanted() == next && !owner.Take(next), "a non-graphics queue cannot consume a pending HUD request");
    owner.Supply(next, frame, {image, D3D12_RESOURCE_STATE_COPY_SOURCE});
    gpu.Wait();
    auto accepted = owner.Take(next);
    Check(accepted && accepted->submitted && accepted->error.empty(), "a later graphics queue fulfils the same ticket");
    accepted.reset();
    const auto last = owner.Request();
    Must(last && SUCCEEDED(gpu.queue->Wait(gate.Get(), 2)), "hold the last request");
    owner.Supply(last, frame, {image, D3D12_RESOURCE_STATE_COPY_SOURCE});
    owner.Cancel(last);
    std::atomic<bool> done = false, entered = false;
    std::jthread stop([&] { entered = true; owner.Stop(); done = true; });
    while (!entered) Sleep(1);
    Sleep(25);
    const bool waited = !done && refs() > clean;
    Must(SUCCEEDED(gate->Signal(2)), "release the last queued copy");
    stop.join();
    gpu.Wait();
    Check(waited && done && refs() == clean, "an explicit stop drains the queue and releases the final source");
    // A wedged queue must neither hang the loader nor let the GPU read destroyed memory.
    Must(SUCCEEDED(gpu.queue->Wait(gate.Get(), 3)), "hold through the stop deadline");
    const auto overdue = owner.Request();
    owner.Supply(overdue, frame, {image, D3D12_RESOURCE_STATE_COPY_SOURCE});
    owner.Cancel(overdue);
    owner.Stop(0);
    Check(refs() > clean, "overdue resources remain owned by the native queue");
    Must(SUCCEEDED(gate->Signal(3)), "complete work after the stop deadline");
    gpu.Wait();
    gpu.queue.Reset();
    Check(refs() == clean, "the final reference goes with the native queue, without code in the unloaded DLL");
}
