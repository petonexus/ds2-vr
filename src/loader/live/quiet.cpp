// The game's own sound off, and its window kept awake, for this process alone.
//
// Muting the process's audio session is the plain way, but Windows remembers that mute for the program: on this machine
// a session muted by one run began the next run muted, so a crash would leave the player's own game silent. Here every
// buffer the process hands to the audio engine is marked as silence instead. That ends with the process, and it
// touches no volume, no mute and no other program.
#include "loader/live/quiet.h"

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <cwchar>
#include <string_view>

#include "loader/gate.h"
#include "loader/live/pad.h"

namespace ds2vr {
namespace {

using Microsoft::WRL::ComPtr;
using ReleaseBuffer = HRESULT(STDMETHODCALLTYPE*)(IAudioRenderClient*, UINT32, DWORD);

std::atomic<void*> real_release{};
std::atomic<bool> silenced{};

HRESULT STDMETHODCALLTYPE ReleaseSilent(IAudioRenderClient* self, UINT32 frames, DWORD flags) {
    return reinterpret_cast<ReleaseBuffer>(real_release.load())(self, frames, flags | AUDCLNT_BUFFERFLAGS_SILENT);
}

// Windows runs every render client of a process on the same code, so a client of our own shows where that is. The
// client is never started: it makes no sound and is gone when this returns.
void* ReleaseBufferOfTheEngine(std::string& why) {
    const HRESULT started = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(started) && started != RPC_E_CHANGED_MODE) {
        why = "COM does not start";
        return nullptr;
    }
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    WAVEFORMATEX* format = nullptr;
    const bool found =
        SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))) &&
        SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
        SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                   reinterpret_cast<void**>(client.GetAddressOf()))) &&
        SUCCEEDED(client->GetMixFormat(&format)) &&
        SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 10'000'000, 0, format, nullptr)) &&
        SUCCEEDED(client->GetService(IID_PPV_ARGS(&render)));
    CoTaskMemFree(format);
    if (!found) {
        why = "there is no audio device to learn the engine from";
        return nullptr;
    }
    // IUnknown has three methods, then GetBuffer, then ReleaseBuffer.
    return (*reinterpret_cast<void***>(render.Get()))[4];
}

using GetFactory = HRESULT(WINAPI*)(void* name, REFIID iid, void** factory);  // the name is an HSTRING
using GetText = const wchar_t*(WINAPI*)(void* name, UINT32* length);
std::atomic<void*> real_factory{};
GetText text_of = nullptr;

HRESULT WINAPI FactoryButForPads(void* name, REFIID iid, void** factory) {
    const std::wstring_view wanted = text_of(name, nullptr);
    if (wanted.starts_with(L"Windows.Gaming.Input.")) return REGDB_E_CLASSNOTREG;
    return reinterpret_cast<GetFactory>(real_factory.load())(name, iid, factory);
}

// A game that is in the background draws on but stops reading its controller, until its window is told, as the system
// tells it when it gets the front, that it is active: WM_ACTIVATEAPP, WM_ACTIVATE, WM_SETFOCUS and WM_NCACTIVATE are one
// state to it. The window procedure never lets the deactivating half through, and the keeper sends the activating half.
constexpr wchar_t kGameClass[] = L"GameNxApp";  // the game's own window; another program's window is only a second choice
constexpr wchar_t kOriginal[] = L"ds2vr.quiet.original";
constexpr ULONGLONG kTellEvery = 1000;  // ms between two reminders while the controller is not read

// What the system sends to a window that lost the front, except WM_NCACTIVATE, which is answered and passed on as active.
bool Deactivating(UINT message, WPARAM wparam) {
    switch (message) {
        case WM_ACTIVATEAPP: return !wparam;
        case WM_ACTIVATE: return LOWORD(wparam) == WA_INACTIVE;
        case WM_KILLFOCUS: return true;
        default: return false;
    }
}

LRESULT CALLBACK StayActive(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    const auto original = reinterpret_cast<WNDPROC>(GetPropW(window, kOriginal));
    if (!original) return DefWindowProcW(window, message, wparam, lparam);
    if (message == WM_NCACTIVATE && !wparam) {
        CallWindowProcW(original, window, message, TRUE, lparam);
        return TRUE;
    }
    if (Deactivating(message, wparam)) return 0;
    const LRESULT result = CallWindowProcW(original, window, message, wparam, lparam);
    if (message == WM_NCDESTROY) RemovePropW(window, kOriginal);
    return result;
}

// In the order the system uses when a window gets the front. From another thread, so each send waits for the window.
void TellActive(HWND window) {
    DWORD_PTR ignored = 0;
    const auto send = [&](UINT message, WPARAM wparam) {
        SendMessageTimeoutW(window, message, wparam, 0, SMTO_ABORTIFHUNG, 1000, &ignored);
    };
    send(WM_ACTIVATEAPP, TRUE);
    send(WM_ACTIVATE, WA_ACTIVE);
    send(WM_SETFOCUS, 0);
    send(WM_NCACTIVATE, TRUE);
}

struct Choice {
    HWND window = nullptr;
    bool named = false;
    long long area = -1;
};

// The game's window: a top-level window of this process that nothing owns, the game's own class first, else the biggest.
BOOL CALLBACK Consider(HWND window, LPARAM given) {
    auto& best = *reinterpret_cast<Choice*>(given);
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process != GetCurrentProcessId() || GetWindow(window, GW_OWNER)) return TRUE;
    wchar_t name[32]{};
    GetClassNameW(window, name, static_cast<int>(std::size(name)));
    RECT box{};
    GetWindowRect(window, &box);
    const Choice here{window, std::wcscmp(name, kGameClass) == 0,
                      static_cast<long long>(box.right - box.left) * (box.bottom - box.top)};
    if (here.named > best.named || (here.named == best.named && here.area > best.area)) best = here;
    return TRUE;
}

bool Subclass(HWND window, Log& log) {
    const auto original = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(window, GWLP_WNDPROC));
    if (!original || !IsWindowUnicode(window)) {
        log.Line("quiet: the game's window cannot be kept active: it is not a Unicode window");
        return false;
    }
    if (original == StayActive) return true;
    // From any thread of this process, the procedure is swapped in one write; the window thread sees either one.
    SetPropW(window, kOriginal, reinterpret_cast<HANDLE>(original));
    SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(StayActive));
    log.Line("quiet: the game's window is kept active");
    return true;
}

DWORD WINAPI KeepAwake(void* given) {
    Log& log = *static_cast<Log*>(given);
    HWND seen = nullptr;
    bool kept = false;
    std::uint64_t polls = ~0ULL;
    ULONGLONG told = 0;
    for (;; Sleep(250)) {
        Choice game;
        EnumWindows(Consider, reinterpret_cast<LPARAM>(&game));
        if (!game.window) continue;
        const bool new_window = game.window != seen;
        if (new_window) kept = Subclass(seen = game.window, log);
        const std::uint64_t now = PadPolls();
        const bool read = now != polls;
        polls = now;
        const ULONGLONG time = GetTickCount64();
        if (kept && (new_window || (!read && time - told >= kTellEvery))) {
            told = time;
            TellActive(game.window);
        }
    }
}

}  // namespace

void KeepActive(Log& log) {
    static std::atomic<bool> started{};
    if (started.exchange(true)) return;
    if (const HANDLE thread = CreateThread(nullptr, 0, KeepAwake, &log, 0, nullptr)) CloseHandle(thread);
}

bool Silence(std::string& why) {
    if (silenced) return true;
    void* target = ReleaseBufferOfTheEngine(why);
    if (!target || !Patch(target, reinterpret_cast<void*>(ReleaseSilent), real_release, why)) return false;
    silenced = true;
    return true;
}

bool OnlyVirtualPad(std::string& why) {
    if (real_factory) return true;
    const HMODULE runtime = LoadLibraryW(L"combase.dll");
    text_of = runtime ? reinterpret_cast<GetText>(GetProcAddress(runtime, "WindowsGetStringRawBuffer")) : nullptr;
    void* target = text_of ? reinterpret_cast<void*>(GetProcAddress(runtime, "RoGetActivationFactory")) : nullptr;
    if (!target) {
        why = "there is no Windows Runtime";
        return false;
    }
    if (!Patch(target, reinterpret_cast<void*>(FactoryButForPads), real_factory, why)) return false;
    IgnoreRealPads();
    return true;
}

void KeepQuiet(Log& log) {
    wchar_t value[2];
    if (GetEnvironmentVariableW(L"DS2VR_QUIET", value, 2) != 1 || value[0] != L'1') return;
    std::string why;
    if (!GetEnvironmentVariableW(L"DS2VR_HEADSET", nullptr, 0)) {  // in the headset the game is there to be heard
        log.Line(Silence(why) ? "quiet: the sound of this process is silenced" : "quiet: still loud: " + why);
    }
    log.Line(OnlyVirtualPad(why) ? "quiet: only the virtual controller counts" : "quiet: a real controller still counts: " + why);
    KeepActive(log);
}

}  // namespace ds2vr
