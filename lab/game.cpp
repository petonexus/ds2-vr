// Stands in for DS2.exe, so that nothing has to be tried in the real one first: a window, Direct3D 12 and a loop of its
// own, the imports the mod relies on, and code that matches every signature. It shows the lab room and never stops for
// the mod. The window stays hidden unless asked for, and the program ends by itself.
//   fake_game [--show] [--seconds <n>]
#include <winsock2.h>
#include "game.h"

#include <Xinput.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <thread>

#include "decima/signatures.h"
#include "decima/record.h"
#include "render/gpu_work.h"
#include "room.h"

using Microsoft::WRL::ComPtr;

extern "C" __declspec(dllimport) void SteamAPI_RunCallbacks();

namespace {

// The bytes of every signature, 16 apart, in the program's code like in the game's. Nobody runs them.
constexpr std::size_t kCodeBytes = [] {
    std::size_t bytes = 0;
    for (const decima::Signature& signature : decima::kSignatures) bytes += (signature.pattern.size() + 1) / 3 + 16;
    return bytes;
}();
constexpr std::array<std::uint8_t, kCodeBytes> Code() {
    std::array<std::uint8_t, kCodeBytes> code{};
    const auto digit = [](char c) { return static_cast<std::uint8_t>(c <= '9' ? c - '0' : (c | 32) - 'a' + 10); };
    std::size_t at = 0;
    for (const decima::Signature& signature : decima::kSignatures) {
        for (std::size_t i = 0; i < signature.pattern.size(); i += 3, ++at) {
            const char high = signature.pattern[i], low = signature.pattern[i + 1];
            code[at] = high == '?' ? 0 : static_cast<std::uint8_t>(digit(high) << 4 | digit(low));
        }
        at += 16;
    }
    return code;
}
#pragma section(".gamesig", read, execute)
#pragma comment(linker, "/MERGE:.gamesig=.text")
// Not watched by AddressSanitizer: it would put a fence around the bytes, and the search for signatures reads all code.
extern "C" __declspec(no_sanitize_address) __declspec(allocate(".gamesig")) const std::array<std::uint8_t, kCodeBytes> g_signature_code = Code();

fakegame::State* g_state = nullptr;

// A compound in .data with the same first virtual method as the records the tools inspect.
decima::Attribute g_fields[] = {{&g_fields, 8, 0, 0, "ticks"}, {&g_fields, 12, 0, 0, "setting"}};
decima::Record g_record{1, 4, 0, 0, 0, 0, 255, 2, 0, 16, 8, {}, "LabCounter", {}, nullptr, g_fields};
struct Counter {
    __declspec(noinline) virtual decima::Record* Type() { return &g_record; }
    volatile unsigned ticks = 0;
    unsigned setting = 0;
};
Counter g_counter;
DWORD g_main = 0;

[[noreturn]] void Fail(const char* what) {
    std::printf("fake game: %s\n", what);
    std::fflush(stdout);
    std::_Exit(1);
}
void Ok(HRESULT result, const char* what) {
    if (FAILED(result)) Fail(what);
}

constexpr UINT kWidth = 1280, kHeight = 720, kBuffers = 2;

struct Screen {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGISwapChain3> chain;
    ComPtr<ID3D12Resource> buffers[kBuffers];
    ComPtr<ID3D12Resource> picture;  // the scene draws two eyes; the game shows the first
};

Screen Open(HWND window, DXGI_FORMAT format, UINT width, UINT height) {
    Screen screen;
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter1> adapter;
    Ok(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "no DXGI");
    Ok(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)), "no graphics card");
    Ok(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&screen.device)), "no Direct3D 12");
    const D3D12_COMMAND_QUEUE_DESC queue{};
    Ok(screen.device->CreateCommandQueue(&queue, IID_PPV_ARGS(&screen.queue)), "no queue");
    DXGI_SWAP_CHAIN_DESC1 chain{};
    chain.Width = width;
    chain.Height = height;
    chain.Format = format;
    chain.SampleDesc.Count = 1;
    chain.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    chain.BufferCount = kBuffers;
    chain.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ComPtr<IDXGISwapChain1> made;
    Ok(factory->CreateSwapChainForHwnd(screen.queue.Get(), window, &chain, nullptr, nullptr, &made), "no swap chain");
    Ok(made.As(&screen.chain), "an old swap chain");
    for (UINT i = 0; i < kBuffers; ++i) Ok(screen.chain->GetBuffer(i, IID_PPV_ARGS(&screen.buffers[i])), "no back buffer");

    D3D12_RESOURCE_DESC picture = screen.buffers[0]->GetDesc();
    picture.DepthOrArraySize = 2;
    picture.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    Ok(screen.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &picture, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                              nullptr, IID_PPV_ARGS(&screen.picture)),
       "no picture");
    return screen;
}

void Change(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &barrier);
}

void Show(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, ID3D12Resource* screen) {
    Change(list, picture, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Change(list, screen, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION from{picture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
    D3D12_TEXTURE_COPY_LOCATION to{screen, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Change(list, screen, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT);
    Change(list, picture, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
}

fakegame::State* Share() {
    const HANDLE memory = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(fakegame::State),
                                             fakegame::StateName(GetCurrentProcessId()).c_str());
    void* view = memory ? MapViewOfFile(memory, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(fakegame::State)) : nullptr;
    if (!view) Fail("no shared memory");
    return new (view) fakegame::State{};
}

}  // namespace

// Called through volatile pointers, so the compiler keeps them as functions of their own.
extern "C" __declspec(dllexport) __declspec(noinline) void GameFrame(ID3D12Device*, ID3D12CommandQueue*, ID3D12Resource*) {
    ++g_state->frames;
}
extern "C" __declspec(dllexport) __declspec(noinline) float GameHeadHeight(float metres) {
    g_state->head_height = metres;
    return g_state->head_height;
}
void (*volatile g_frame)(ID3D12Device*, ID3D12CommandQueue*, ID3D12Resource*) = &GameFrame;
float (*volatile g_head_height)(float) = &GameHeadHeight;

extern "C" __declspec(dllexport) unsigned GameAdd(unsigned value) {
    return GetCurrentThreadId() == g_main ? g_counter.setting + value : 0;
}

int main(int argc, char** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    bool show = false, presentation_fixture = false, sbs_colors = false, motion = false, hdr = false;
    int seconds = 300;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--show") == 0) show = true;
        if (std::strcmp(argv[i], "--presentation-fixture") == 0) presentation_fixture = true;
        if (std::strcmp(argv[i], "--sbs-colors") == 0) sbs_colors = true;
        if (std::strcmp(argv[i], "--ofxr-motion") == 0) motion = true;
        if (std::strcmp(argv[i], "--hdr-fixture") == 0) presentation_fixture = hdr = true;
        if (std::strcmp(argv[i], "--seconds") == 0 && i + 1 < argc) seconds = std::atoi(argv[i + 1]);
    }
    DWORD unused = 0;
    GetFileVersionInfoSizeW(L"kernel32.dll", &unused);  // the import that brings version.dll in
    WSADATA sockets{};
    WSAStartup(MAKEWORD(2, 2), &sockets);
    g_state = Share();
    g_main = GetCurrentThreadId();
    g_state->counter = reinterpret_cast<std::uintptr_t>(&g_counter);

    WNDCLASSW type{};
    type.lpfnWndProc = [](HWND window, UINT message, WPARAM w, LPARAM l) -> LRESULT {
        if (message != WM_CLOSE) return DefWindowProcW(window, message, w, l);
        g_state->quit = true;
        return 0;
    };
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"ds2vr-fake-game";
    RegisterClassW(&type);
    const HWND window = CreateWindowExW(WS_EX_NOACTIVATE, type.lpszClassName, L"ds2vr fake game", WS_OVERLAPPEDWINDOW, 0, 0,
                                        kWidth, kHeight, nullptr, nullptr, type.hInstance, nullptr);
    if (show) ShowWindow(window, SW_SHOWNOACTIVATE);

    if (presentation_fixture) {
        g_state->presentation_window = reinterpret_cast<std::uintptr_t>(window);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (!g_state->presentation_begin && !g_state->quit) {
            if (std::chrono::steady_clock::now() >= deadline) Fail("the presentation fixture was never started");
            Sleep(5);
        }
    }

    UINT presentation_width = hdr ? 3440u : kWidth, presentation_height = hdr ? 1440u : kHeight;
    if (motion) {
        presentation_width = 2 * 1536;
        presentation_height = 1728;
    }
    const auto format = hdr ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    Screen screen = Open(window, format, presentation_width, presentation_height);
    if (hdr) {
        Ok(screen.chain->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020), "the test needs HDR10 PQ on its own swapchain");
    }
    std::string error;
    xr::SessionPlan plan;
    plan.color_format = format;
    plan.eye_width = kWidth;
    plan.eye_height = kHeight;
    const auto scene = lab::Scene::Create(screen.device.Get(), plan, error);
    auto work = render::GpuWork::Create(screen.device.Get(), screen.queue.Get(), error);
    if (!scene || !work) Fail(error.c_str());
    const std::vector<lab::Box> room = lab::Room();
    ComPtr<ID3D12DescriptorHeap> presentation_rtv;
    if (presentation_fixture) {
        const D3D12_DESCRIPTOR_HEAP_DESC rtv{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
        Ok(screen.device->CreateDescriptorHeap(&rtv, IID_PPV_ARGS(&presentation_rtv)), "no presentation fixture RTV");
    }

    using Clock = std::chrono::steady_clock;
    const auto end = Clock::now() + std::chrono::seconds(seconds);
    for (auto last = Clock::now(); Clock::now() < end && !g_state->quit;) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        SteamAPI_RunCallbacks();
        g_counter.ticks = g_counter.ticks + 1;
        g_state->setting = g_counter.setting;
        if (!g_state->offline) {
            SOCKET probe = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (probe == INVALID_SOCKET) g_state->offline = WSAGetLastError() == WSAEACCES;
            else closesocket(probe);
        }
        g_state->paused = g_state->pause_pad.load();
        if (!g_state->paused) {
            XINPUT_STATE pad{};
            const auto result = XInputGetState(0, &pad);
            const auto& controls = pad.Gamepad;
            g_state->chord = result == ERROR_SUCCESS && (controls.wButtons & XINPUT_GAMEPAD_A) &&
                             controls.bLeftTrigger == 255;
            if (result == ERROR_SUCCESS) {
                const auto axes = fakegame::PadAxes(controls.sThumbLX, controls.sThumbLY, controls.sThumbRX, controls.sThumbRY);
                g_state->pad_axes = axes;
                g_state->pad_buttons = controls.wButtons;
                g_state->pad_packet = pad.dwPacketNumber;
                if (!axes && !controls.wButtons && !controls.bLeftTrigger && !controls.bRightTrigger)
                    g_state->pad_neutral_packet = pad.dwPacketNumber;
            }
            g_state->pad_result = result;
        }

        xr::StereoFrame frame{screen.picture.Get(), {{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}}, 0};
        for (XrView& view : frame.views) {
            view.pose = {{0, 0, 0, 1}, {0, g_head_height(1.6f), 0}};
            view.fov = {-0.7f, 0.7f, 0.45f, -0.45f};
        }
        while (presentation_fixture && g_state->presentation_pause && !g_state->quit) {
            g_state->presentation_paused = true;
            Sleep(2);
        }
        if (presentation_fixture) g_state->presentation_paused = false;
        if (presentation_fixture && g_state->presentation_end) {
            work->Wait();
            for (auto& buffer : screen.buffers) buffer.Reset();
            screen.chain.Reset();
            g_state->presentation_ended = true;
            while (!g_state->quit && Clock::now() < end) Sleep(2);
            break;
        }
        const auto resize = presentation_fixture ? g_state->presentation_resize.exchange(0) : 0u;
        if (resize) {
            // Its own last drawing is not the last word on the queue: a Present came after it, and so did what a mod sent. On a card
            // that another game keeps busy those were still to run when the buffers went, and the card reported an error.
            if (!work->Run([](ID3D12GraphicsCommandList*) {}, error)) Fail(error.c_str());
            work->Wait();
            for (auto& buffer : screen.buffers) buffer.Reset();
            presentation_width = resize == 4 ? 3440 : kWidth / 2;
            presentation_height = resize == 4 ? 1440 : kHeight / 2;
            if (resize == 2) {
                UINT nodes[kBuffers]{1, 1};
                IUnknown* queues[kBuffers]{screen.queue.Get(), screen.queue.Get()};
                Ok(screen.chain->ResizeBuffers1(kBuffers, presentation_width, presentation_height, DXGI_FORMAT_UNKNOWN, 0,
                                                nodes, queues),
                   "the presentation fixture could not resize with explicit queues");
            } else {
                DXGI_FORMAT resized_format = DXGI_FORMAT_UNKNOWN;
                if (resize == 3) resized_format = DXGI_FORMAT_B8G8R8A8_UNORM;
                if (resize == 4) resized_format = DXGI_FORMAT_R10G10B10A2_UNORM;
                Ok(screen.chain->ResizeBuffers(kBuffers, presentation_width, presentation_height, resized_format, 0),
                   "the presentation fixture could not resize");
                if (resize == 4) {
                    Ok(screen.chain->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709), "the fixture requires R10 SDR");
                }
            }
            for (UINT i = 0; i < kBuffers; ++i) {
                Ok(screen.chain->GetBuffer(i, IID_PPV_ARGS(&screen.buffers[i])), "no resized back buffer");
            }
        }
        const UINT backbuffer_index = screen.chain->GetCurrentBackBufferIndex();
        ID3D12Resource* buffer = screen.buffers[backbuffer_index].Get();
        const auto frame_number = g_state->frames.load() + 1;
        const bool drawn = work->Run(
            [&](ID3D12GraphicsCommandList* list) {
                if (presentation_fixture) {
                    const auto handle = presentation_rtv->GetCPUDescriptorHandleForHeapStart();
                    screen.device->CreateRenderTargetView(buffer, nullptr, handle);
                    const float low = static_cast<float>(frame_number & 255u) / 255.f;
                    const float high = static_cast<float>((frame_number >> 8) & 255u) / 255.f;
                    const float index = !motion && backbuffer_index ? 0.75f : 1.f;
                    const float left[]{index, low, high, 1.f}, right[]{high, low, 1.f, 1.f};
                    const auto width = static_cast<LONG>(presentation_width);
                    const auto height = static_cast<LONG>(presentation_height);
                    const D3D12_RECT halves[]{{0, 0, width / 2, height}, {width / 2, 0, width, height}};
                    Change(list, buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
                    if (hdr) {
                        const LONG first = width / 3, last = width * 2 / 3;
                        const D3D12_RECT patches[]{{0, 0, first, height}, {first, 0, last, height}, {last, 0, width, height},
                                                   {width * 4 / 9, height * 2 / 3, width * 5 / 9, height}};
                        // 100, 203 and 1000 cd/m2 in ST 2084, followed by a Rec.2020 red at 100 cd/m2.
                        constexpr float test_pq[]{520.f / 1023, 594.f / 1023, 769.f / 1023};
                        for (unsigned band = 0; band < 3; ++band) {
                            const float neutral[]{test_pq[band], test_pq[band], test_pq[band], 1};
                            list->ClearRenderTargetView(handle, neutral, 1, &patches[band]);
                        }
                        const float red[]{test_pq[0], 0, 0, 1};
                        list->ClearRenderTargetView(handle, red, 1, &patches[3]);
                    } else {
                        list->ClearRenderTargetView(handle, left, 1, &halves[0]);
                        list->ClearRenderTargetView(handle, right, 1, &halves[1]);
                    }
                    if (sbs_colors) {
                        const float left_color[]{64.f / 255, 121.f / 255, 183.f / 255, 1.f};
                        const float right_color[]{193.f / 255, 95.f / 255, 37.f / 255, 1.f};
                        const D3D12_RECT patches[]{{width / 8, height / 8, width * 3 / 8, height * 3 / 8},
                                                   {width * 5 / 8, height / 8, width * 7 / 8, height * 3 / 8}};
                        list->ClearRenderTargetView(handle, left_color, 1, &patches[0]);
                        list->ClearRenderTargetView(handle, right_color, 1, &patches[1]);
                        if (motion) {
                            // The 640 x 720 inspection grid maps to Balanced stereo source pixels.
                            const auto fill = [&](const float* color, D3D12_RECT rect) {
                                const auto scaled = [](LONG v) { return (v * 12 + 2) / 5; };
                                rect = {scaled(rect.left), scaled(rect.top), scaled(rect.right), scaled(rect.bottom)};
                                list->ClearRenderTargetView(handle, color, 1, &rect);
                            };
                            const LONG step = static_cast<LONG>((frame_number / 2) % 48);
                            const LONG x = 80 + 16 * (step <= 24 ? step : 48 - step);
                            const float dark[]{0.05f, 0.05f, 0.05f, 1}, bright[]{1, 1, 1, 1};
                            fill(dark, {0, 420, 1280, 560});
                            // Give the flow estimator corners to follow above and below the scan line.
                            for (const LONG start : {x, x + 640}) {
                                fill(bright, {start, 440, start + 80, 540});
                                const D3D12_RECT detail[]{{start, 456, start + 17, 476}, {start + 28, 440, start + 49, 463},
                                    {start + 56, 468, start + 80, 482}, {start + 12, 504, start + 38, 524},
                                    {start + 48, 511, start + 72, 540}, {start + 30, 472, start + 44, 502}};
                                for (const auto& rect : detail) fill(dark, rect);
                            }
                        }
                    }
                    Change(list, buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
                } else {
                    scene->Draw(list, frame, room);
                    Show(list, screen.picture.Get(), buffer);
                }
            },
            error);
        if (!drawn) Fail(error.c_str());
        g_frame(screen.device.Get(), screen.queue.Get(), buffer);
        if (presentation_fixture) {
            if (frame_number % 5 == 0) screen.chain->Present(0, DXGI_PRESENT_TEST);
            const DXGI_PRESENT_PARAMETERS full{};
            // The hidden stereo fixture already has its own clock. Waiting for the desktop refresh
            // inside Present can hold the queue that the VR thread needs for both eyes.
            const UINT interval = sbs_colors && !show ? 0u : 1u;
            const HRESULT result = (frame_number % 2 == 0) ? screen.chain->Present(interval, 0)
                                                            : screen.chain->Present1(interval, 0, &full);
            Ok(result, "the stand-in could not present");
            if (result == S_OK && sbs_colors) {
                auto& accepted = g_state->accepted_frames;
                accepted[frame_number % accepted.size()] = frame_number;
            }
            ++g_state->presentations;
        } else {
            screen.chain->Present(1, 0);
        }

        // Keep a minimum frame time even when Present returns immediately.
        // The motion run feeds about 55 pairs/s, just above the 45 needed by 2x at 90 Hz.
        std::this_thread::sleep_until(last + std::chrono::milliseconds(motion ? 17 : 8));
        const auto now = Clock::now();
        const double gap = std::chrono::duration<double, std::milli>(now - last).count();
        if (gap > g_state->longest_ms) g_state->longest_ms = gap;
        last = now;
        ++g_state->turns;
    }
    work.reset();
    std::printf("fake game: closed after %llu frames\n", static_cast<unsigned long long>(g_state->turns));
    return 0;
}
