#include "camera_window_png.h"

#include <dwmapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <iterator>
#include <limits>
#include <thread>

namespace {
using CaptureError = camera_window::Error;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice;

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

template <typename UInt>
UInt decimal(const wchar_t* value, const char* error, bool allow_zero = false) {
    if (!*value) {
        throw CaptureError{error};
    }
    UInt result = 0;
    while (*value >= L'0' && *value <= L'9') {
        const auto digit = static_cast<UInt>(*value - L'0');
        if (result > (std::numeric_limits<UInt>::max() - digit) / 10) {
            throw CaptureError{error};
        }
        result = result * 10 + digit;
        ++value;
    }
    if (*value || (!result && !allow_zero)) {
        throw CaptureError{error};
    }
    return result;
}

void require_live_process(HANDLE process) {
    if (WaitForSingleObject(process, 0) != WAIT_TIMEOUT) {
        throw CaptureError{"target process is no longer running"};
    }
}

winrt::handle open_game(DWORD pid, std::uint64_t expected_creation) {
    winrt::handle process{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid)};
    if (!process) {
        throw CaptureError{"cannot open target PID"};
    }
    require_live_process(process.get());

    wchar_t path[32768];
    DWORD length = static_cast<DWORD>(std::size(path));
    if (!QueryFullProcessImageNameW(process.get(), 0, path, &length)) {
        throw CaptureError{"cannot query target process image"};
    }
    const wchar_t* basename = std::wcsrchr(path, L'\\');
    basename = basename ? basename + 1 : path;
    if (CompareStringOrdinal(basename, -1, L"DS2.exe", -1, TRUE) != CSTR_EQUAL) {
        throw CaptureError{"target process is not DS2.exe"};
    }

    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(process.get(), &created, &exited, &kernel, &user)) {
        throw CaptureError{"cannot query target process creation time"};
    }
    const auto creation = (std::uint64_t{created.dwHighDateTime} << 32) | created.dwLowDateTime;
    if (creation != expected_creation) {
        throw CaptureError{"target process creation time changed"};
    }
    return process;
}

bool eligible_window(HWND window, DWORD pid) {
    DWORD owner_pid{};
    if (!GetWindowThreadProcessId(window, &owner_pid) || owner_pid != pid || GetWindow(window, GW_OWNER) ||
        !IsWindowVisible(window) || IsIconic(window) || (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
        return false;
    }
    DWORD cloaked{};
    RECT client{};
    return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && !cloaked &&
           GetClientRect(window, &client) && client.right > client.left && client.bottom > client.top;
}

struct Search {
    DWORD pid;
    HWND window = nullptr;
    bool ambiguous = false;
};

BOOL CALLBACK consider_window(HWND window, LPARAM context) {
    auto& search = *reinterpret_cast<Search*>(context);
    if (eligible_window(window, search.pid)) {
        search.ambiguous = search.window != nullptr;
        search.window = window;
        if (search.ambiguous) {
            return FALSE;
        }
    }
    return TRUE;
}

HWND find_game_window(DWORD pid, HANDLE process) {
    require_live_process(process);
    Search search{pid};
    const BOOL completed = EnumWindows(consider_window, reinterpret_cast<LPARAM>(&search));
    if (search.ambiguous) {
        throw CaptureError{"target PID has multiple visible game windows"};
    }
    if (!completed || !search.window || !eligible_window(search.window, pid)) {
        throw CaptureError{"target PID has no visible game window"};
    }
    DWORD affinity{};
    if (GetWindowDisplayAffinity(search.window, &affinity) && affinity != WDA_NONE) {
        throw CaptureError{"target window is protected from capture"};
    }
    return search.window;
}

std::int64_t system_relative_ticks() {
    LARGE_INTEGER count{}, frequency{};
    if (!QueryPerformanceCounter(&count) || !QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) {
        throw CaptureError{"cannot read the frame clock"};
    }
    // SystemRelativeTime counts QPC time in 100 ns units. Split seconds to keep the product small.
    constexpr std::int64_t ticks_per_second = 10'000'000;
    return count.QuadPart / frequency.QuadPart * ticks_per_second +
           (count.QuadPart % frequency.QuadPart) * ticks_per_second / frequency.QuadPart;
}

Direct3D11CaptureFrame capture_frame(const Direct3D11CaptureFramePool& pool, HWND window, DWORD pid, HANDLE process,
                                     winrt::Windows::Graphics::SizeInt32 size, std::int64_t start,
                                     Clock::time_point deadline) {
    auto previous = start;
    while (Clock::now() < deadline) {
        require_live_process(process);
        if (!eligible_window(window, pid)) {
            throw CaptureError{"target window became unavailable"};
        }
        if (auto frame = pool.TryGetNextFrame()) {
            const auto content = frame.ContentSize();
            if (content.Width != size.Width || content.Height != size.Height) {
                throw CaptureError{"target window changed size during capture"};
            }
            const auto time = frame.SystemRelativeTime().count();
            if (time > previous) {
                if (previous > start) {
                    return frame;
                }
                // Require a new presentation after the initial frame, which can come from cached composition.
                previous = time;
            }
            frame.Close();
        } else {
            std::this_thread::sleep_until(std::min(Clock::now() + 10ms, deadline));
        }
    }
    throw CaptureError{"timed out waiting for a fresh target frame"};
}

// Close the WinRT objects before releasing the device and COM apartment, including on errors.
template <typename T>
struct CaptureResource {
    T value;

    void Close() {
        value.Close();
        value = nullptr;
    }

    ~CaptureResource() {
        if (value) {
            try {
                Close();
            } catch (...) {
                // The original capture error remains the one reported.
            }
        }
    }
};

std::int64_t capture(DWORD pid, HANDLE process, HWND window, const wchar_t* output) {
    winrt::init_apartment();
    struct Apartment {
        ~Apartment() { winrt::uninit_apartment(); }
    } apartment;
    const char* operation = "check Windows Graphics Capture support";
    try {
        if (!GraphicsCaptureSession::IsSupported()) {
            throw CaptureError{"Windows Graphics Capture is unavailable"};
        }

        operation = "create D3D11 capture device";
        winrt::com_ptr<ID3D11Device> device;
        winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                              D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                                              device.put(), nullptr, nullptr));
        auto dxgi = device.as<IDXGIDevice>();
        winrt::com_ptr<::IInspectable> inspectable;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspectable.put()));
        auto direct3d = inspectable.as<IDirect3DDevice>();

        operation = "create capture item for target window";
        if (find_game_window(pid, process) != window) {
            throw CaptureError{"target window changed before capture"};
        }
        auto interop = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        GraphicsCaptureItem item{nullptr};
        winrt::check_hresult(interop->CreateForWindow(window, winrt::guid_of<GraphicsCaptureItem>(), winrt::put_abi(item)));
        const auto size = item.Size();
        if (size.Width <= 0 || size.Height <= 0 || size.Width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
            size.Height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION) {
            throw CaptureError{"target window has unsupported capture dimensions"};
        }

        operation = "start cursor-free window capture";
        CaptureResource pool{Direct3D11CaptureFramePool::CreateFreeThreaded(
            direct3d, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size)};
        CaptureResource session{pool.value.CreateCaptureSession(item)};
        session.value.IsCursorCaptureEnabled(false);
        // Leave the system's capture border and access policy in effect.
        const auto start = system_relative_ticks();
        const auto deadline = Clock::now() + 2s;
        session.value.StartCapture();
        operation = "receive and read target frame";
        CaptureResource frame{capture_frame(pool.value, window, pid, process, size, start, deadline)};
        const auto frame_time = frame.value.SystemRelativeTime().count();

        auto access = frame.value.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        winrt::com_ptr<ID3D11Texture2D> texture;
        winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), texture.put_void()));
        const auto current_size = item.Size();
        if (current_size.Width != size.Width || current_size.Height != size.Height) {
            throw CaptureError{"target window changed size during capture"};
        }
        if (find_game_window(pid, process) != window) {
            throw CaptureError{"target window changed during capture"};
        }
        camera_window::save_texture_png(*texture, static_cast<UINT>(size.Width), static_cast<UINT>(size.Height), output);
        operation = "close window capture";
        frame.Close();
        session.Close();
        pool.Close();
        return frame_time;
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "cannot %s (HRESULT 0x%08lX)\n", operation,
                     static_cast<unsigned long>(error.code().value));
        return 0;
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 5) {
        std::fputs("usage: camera_window.exe PID CREATION_FILETIME EXPECTED_HWND OUTPUT.png\n", stderr);
        return 1;
    }
    try {
        const auto pid = decimal<DWORD>(argv[1], "invalid target PID");
        const auto created = decimal<std::uint64_t>(argv[2], "invalid target creation FILETIME");
        const auto expected = decimal<std::uintptr_t>(argv[3], "invalid expected HWND", true);
        const auto* extension = std::wcsrchr(argv[4], L'.');
        if (!extension || CompareStringOrdinal(extension, -1, L".png", -1, TRUE) != CSTR_EQUAL) {
            throw CaptureError{"output path must end in .png"};
        }
        const auto process = open_game(pid, created);
        const auto window = find_game_window(pid, process.get());
        const auto handle = reinterpret_cast<std::uintptr_t>(window);
        if (expected && expected != handle) {
            throw CaptureError{"target window does not match the expected HWND"};
        }
        const auto frame_time = capture(pid, process.get(), window, argv[4]);
        if (frame_time <= 0) return 1;
        std::printf("{\"hwnd\":%llu,\"frame_100ns\":%lld}\n",
                    static_cast<unsigned long long>(handle), static_cast<long long>(frame_time));
        return 0;
    } catch (const CaptureError& error) {
        std::fprintf(stderr, "%s\n", error.message);
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "cannot initialize Windows capture (HRESULT 0x%08lX)\n",
                     static_cast<unsigned long>(error.code().value));
    } catch (...) {
        std::fputs("unexpected window capture failure\n", stderr);
    }
    return 1;
}
