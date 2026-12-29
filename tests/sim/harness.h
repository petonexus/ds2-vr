// What every simulator test needs: a graphics device, the headset's commands and the pictures it would show.
// The simulator is chosen by XR_RUNTIME_JSON and keeps its files in XRSIM_DIR; python tools/vrdev.py check sets both.
#pragma once

#include <dxgi1_4.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "xr/convert.h"
#include "xr/session.h"

namespace sim {

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

[[noreturn]] inline void Fail(const std::string& what) {
    std::printf("FAIL: %s\n", what.c_str());
    std::fflush(stdout);
    std::_Exit(1);
}

inline void Check(bool ok, const std::string& what) {
    if (!ok) Fail(what);
    std::printf("ok: %s\n", what.c_str());
}

inline void Ok(HRESULT result, const char* what) {
    if (FAILED(result)) Fail(std::string(what) + " (" + std::to_string(static_cast<unsigned>(result)) + ")");
}

// A device on the headset's graphics card, or the software one when the runtime names none (a machine without a GPU).
class Gpu {
public:
    Gpu(LUID adapter, D3D_FEATURE_LEVEL level) {
        ComPtr<IDXGIFactory4> factory;
        Ok(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "DXGI factory");
        ComPtr<IDXGIAdapter1> chosen;
        if (adapter.LowPart == 0 && adapter.HighPart == 0) {
            Ok(factory->EnumWarpAdapter(IID_PPV_ARGS(&chosen)), "software adapter");
        } else {
            Ok(factory->EnumAdapterByLuid(adapter, IID_PPV_ARGS(&chosen)), "the headset's adapter");
        }
        DXGI_ADAPTER_DESC1 description{};
        Ok(chosen->GetDesc1(&description), "adapter description");
        std::printf("graphics card: %ls\n", description.Description);
        Ok(D3D12CreateDevice(chosen.Get(), level, IID_PPV_ARGS(&device)), "D3D12 device");
        D3D12_COMMAND_QUEUE_DESC queue_description{};
        Ok(device->CreateCommandQueue(&queue_description, IID_PPV_ARGS(&queue)), "queue");
        Ok(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_)), "allocator");
        Ok(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_)),
           "command list");
        Ok(list_->Close(), "close");
        Ok(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "fence");
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        Ok(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets_)), "descriptor heap");
    }

    // Records, submits and waits for one list of work.
    void Run(const std::function<void(ID3D12GraphicsCommandList*)>& record) {
        Ok(allocator_->Reset(), "reset allocator");
        Ok(list_->Reset(allocator_.Get(), nullptr), "reset list");
        record(list_.Get());
        Ok(list_->Close(), "close list");
        ID3D12CommandList* lists[] = {list_.Get()};
        queue->ExecuteCommandLists(1, lists);
        Ok(queue->Signal(fence_.Get(), ++submitted_), "signal");
        Ok(fence_->SetEventOnCompletion(submitted_, nullptr), "wait for the GPU");  // no event: returns when done
    }

    void FillEyes(ID3D12Resource* image, DXGI_FORMAT format, const float (&colors)[2][4]) {
        Run([&](ID3D12GraphicsCommandList* list) {
            D3D12_CPU_DESCRIPTOR_HANDLE target = targets_->GetCPUDescriptorHandleForHeapStart();
            for (UINT eye = 0; eye < 2; ++eye) {
                D3D12_RENDER_TARGET_VIEW_DESC view{};
                view.Format = format;
                view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                view.Texture2DArray.FirstArraySlice = eye;
                view.Texture2DArray.ArraySize = 1;
                device->CreateRenderTargetView(image, &view, target);
                list->ClearRenderTargetView(target, colors[eye], 0, nullptr);
                target.ptr += device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
            }
        });
    }

    // Clears a one-slice picture to a colour, or only the part of it inside `area`.
    void Fill(ID3D12Resource* image, DXGI_FORMAT format, const float (&color)[4], const D3D12_RECT* area = nullptr) {
        Run([&](ID3D12GraphicsCommandList* list) {
            const D3D12_CPU_DESCRIPTOR_HANDLE target = targets_->GetCPUDescriptorHandleForHeapStart();
            D3D12_RENDER_TARGET_VIEW_DESC view{};
            view.Format = format;
            view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(image, &view, target);
            list->ClearRenderTargetView(target, color, area ? 1 : 0, area);
        });
    }

    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;

private:
    ComPtr<ID3D12CommandAllocator> allocator_;
    ComPtr<ID3D12GraphicsCommandList> list_;
    ComPtr<ID3D12Fence> fence_;
    ComPtr<ID3D12DescriptorHeap> targets_;
    UINT64 submitted_ = 0;
};

inline bool Near(float a, float b, float tolerance = 0.001f) { return std::fabs(a - b) < tolerance; }

struct Pixel {
    BYTE red, green, blue;
};

// A picture the simulator saved, as 24-bit RGB.
class Picture {
public:
    explicit Picture(const fs::path& file) {
        ComPtr<IWICImagingFactory> factory;
        Ok(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "WIC");
        ComPtr<IWICBitmapDecoder> decoder;
        Ok(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                              &decoder),
           "open picture");
        ComPtr<IWICBitmapFrameDecode> frame;
        Ok(decoder->GetFrame(0, &frame), "picture frame");
        ComPtr<IWICFormatConverter> rgb;
        Ok(factory->CreateFormatConverter(&rgb), "converter");
        Ok(rgb->Initialize(frame.Get(), GUID_WICPixelFormat24bppRGB, WICBitmapDitherTypeNone, nullptr, 0,
                           WICBitmapPaletteTypeCustom),
           "convert picture");
        Ok(rgb->GetSize(&width_, &height_), "picture size");
        bytes_.resize(static_cast<std::size_t>(width_) * height_ * 3);
        Ok(rgb->CopyPixels(nullptr, width_ * 3, static_cast<UINT>(bytes_.size()), bytes_.data()), "read picture");
    }

    UINT width() const { return width_; }
    UINT height() const { return height_; }
    Pixel at(UINT x, UINT y) const {
        const BYTE* pixel = &bytes_[(static_cast<std::size_t>(y) * width_ + x) * 3];
        return {pixel[0], pixel[1], pixel[2]};
    }
    Pixel center() const { return at(width_ / 2, height_ / 2); }

private:
    UINT width_ = 0, height_ = 0;
    std::vector<BYTE> bytes_;
};

// A file the simulator may be replacing right now. It is never in the simulator's way, and a moment when the file is
// not there is waited out, not taken for an answer. Empty only when there is no such file for a whole second.
inline std::string ReadShared(const fs::path& file) {
    for (int attempt = 0; attempt < 200; ++attempt) {
        const HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                          nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            std::string text(static_cast<std::size_t>(GetFileSize(handle, nullptr)), '\0');
            DWORD read = 0;
            const BOOL complete = ReadFile(handle, text.data(), static_cast<DWORD>(text.size()), &read, nullptr);
            CloseHandle(handle);
            if (complete && read == text.size() && read > 0) return text;
        }
        Sleep(5);
    }
    return {};
}

// The number after "key": in the simulator's state, or -1.
inline long long StateNumber(const fs::path& folder, const std::string& key) {
    const std::string state = ReadShared(folder / "state.json");
    const std::size_t at = state.find("\"" + key + "\":");
    return at == std::string::npos ? -1 : std::strtoll(state.c_str() + at + key.size() + 3, nullptr, 10);
}

// The folder the simulator of this run writes to.
inline fs::path RunFolder() {
    wchar_t name[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"XRSIM_DIR", name, MAX_PATH) == 0) Fail("XRSIM_DIR is not set; run vrdev check");
    return name;
}

// Plays the part of the game: keeps showing frames while the test moves the headset.
class Player {
public:
    Player(xr::Session& session, xr::DrawStereo draw) : session_(session), draw_(std::move(draw)) {}

    // `each_frame` runs before every frame, for input.
    std::function<void()> each_frame;
    // Shown over the eyes in every frame.
    std::span<const xr::Overlay> overlays;

    template <typename Done>
    void ShowUntil(const char* what, Done done) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (!done()) {
            if (std::chrono::steady_clock::now() > deadline) Fail(std::string("timed out: ") + what);
            std::string error;
            if (!session_.Poll(error)) Fail("the session ended early: " + error);
            if (!session_.running()) {
                Sleep(5);
                continue;
            }
            if (each_frame) each_frame();
            if (!session_.RunFrame([this](const xr::StereoFrame& frame) { return Draw(frame); }, error, nullptr, false, overlays)) {
                Fail(error);
            }
        }
    }

    // Sends simulator commands, one per line. A command that stops drawing requires only acknowledgement.
    void Command(const std::string& lines, bool wait_for_drawing = true) {
        const long long before = StateNumber(folder_, "cmdSeq");
        const auto tmp = folder_ / "next.txt";
        std::ofstream(tmp, std::ios::binary) << lines << '\n';
        static unsigned sequence = 0;
        fs::last_write_time(tmp, fs::file_time_type::clock::now() + std::chrono::seconds(++sequence));
        fs::rename(tmp, folder_ / "command.txt");
        ShowUntil("command not applied", [&] { return StateNumber(folder_, "cmdSeq") > before; });
        if (ReadShared(folder_ / "state.json").find("\"lastCmdError\": \"\"") == std::string::npos) {
            Fail("the simulator refused: " + lines);
        }
        if (wait_for_drawing) {
            const std::uint64_t shown = drawn_;
            ShowUntil("no new frame", [&] { return drawn_ > shown + 2; });
        }
    }

    // What the headset shows now, left and right. `name` must be new in this run.
    std::pair<Picture, Picture> Look(const std::string& name, int width = 256, int height = 256) {
        Command("capture size " + std::to_string(width) + " " + std::to_string(height) + "\ncapture tag " + name +
                "\ncapture next 1");
        const fs::path left = folder_ / "capture" / (name + "_left.png");
        const fs::path right = folder_ / "capture" / (name + "_right.png");
        ShowUntil("no picture", [&] {
            return StateNumber(folder_, "captureFiniteOutstanding") == 0 && fs::exists(left) && fs::exists(right);
        });
        return {Picture(left), Picture(right)};
    }

    // What the compositor made the picture `name` from, once Look has taken it: its layers, in order.
    std::string Record(const std::string& name) {
        std::string record;
        ShowUntil("no compositor record", [&] {
            record = ReadShared(folder_ / "capture" / (name + ".json"));
            return record.find("\"layerCount\":") != std::string::npos;
        });
        return record;
    }

    void Leave() {
        session_.RequestExit();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        std::string error;
        while (session_.Poll(error)) {
            if (std::chrono::steady_clock::now() > deadline) Fail("the session did not end");
            if (!session_.running()) {
                Sleep(5);
            } else if (!session_.RunFrame([](const xr::StereoFrame&) { return false; }, error)) {
                Fail(error);
            }
        }
        Check(error.empty(), "the session ends cleanly " + error);
    }

    core::EyePair eyes() const { return xr::ToEyes(views_); }
    const std::array<XrView, 2>& views() const { return views_; }
    std::uint64_t drawn() const { return drawn_; }
    long long state(const std::string& key) const { return StateNumber(folder_, key); }

private:
    bool Draw(const xr::StereoFrame& frame) {
        if (!draw_(frame)) return false;
        views_ = frame.views;
        ++drawn_;
        return true;
    }

    xr::Session& session_;
    xr::DrawStereo draw_;
    fs::path folder_ = RunFolder();
    std::array<XrView, 2> views_{};
    std::uint64_t drawn_ = 0;
};

}  // namespace sim
