#include "render/record_window.h"

#include <dcomp.h>
#include <windows.h>

#include <cmath>
#include <utility>

namespace render {
namespace {

using Microsoft::WRL::ComPtr;

double Seconds() {
    static const double rate = [] {
        LARGE_INTEGER hz{};
        QueryPerformanceFrequency(&hz);
        return static_cast<double>(hz.QuadPart);
    }();
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) / rate;
}

HMODULE ThisModule() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&ThisModule), &module);
    return module;
}

// It takes no input, never comes to the front, and stays when the other windows of the process are asked to close.
LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM first, LPARAM second) {
    switch (message) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATEANDEAT;
    case WM_WINDOWPOSCHANGING: reinterpret_cast<WINDOWPOS*>(second)->hwndInsertAfter = HWND_BOTTOM; return 0;
    case WM_CLOSE: return 0;
    default: return DefWindowProcW(window, message, first, second);
    }
}

}  // namespace

// The window and what it shows. Its pictures go to the desktop's compositor directly: with no swapchain, nothing that watches the
// game's own (the mod, Streamline, an overlay) ever meets a second one.
struct RecordWindow::Screen {
    HWND owner = nullptr, window = nullptr;
    bool classed = false;
    ComPtr<IDCompositionDevice> composition;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<IDCompositionSurface> surface;

    bool Open(ID3D11Device* device) {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);  // 2560 pixels, whatever the desktop's scale
        WNDCLASSEXW look{};
        look.cbSize = sizeof look;
        look.lpfnWndProc = Procedure;
        look.hInstance = ThisModule();
        look.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // the arrow
        look.lpszClassName = kClass;
        classed = RegisterClassExW(&look) != 0;
        // Owned by a hidden one: whoever looks for the game's window passes over windows that have an owner.
        owner = CreateWindowExW(WS_EX_TOOLWINDOW, kClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, look.hInstance, nullptr);
        window = !owner ? nullptr : CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP, kClass, kTitle, WS_POPUP, 0, 0,
                                                    kWidth, kHeight, owner, nullptr, look.hInstance, nullptr);
        ComPtr<IDXGIDevice> shared;
        if (!window || FAILED(device->QueryInterface(IID_PPV_ARGS(&shared))) ||
            FAILED(DCompositionCreateDevice(shared.Get(), IID_PPV_ARGS(&composition))) ||
            FAILED(composition->CreateTargetForHwnd(window, FALSE, &target)) || FAILED(composition->CreateVisual(&visual)) ||
            FAILED(composition->CreateSurface(kWidth, kHeight, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_IGNORE, &surface)) ||
            FAILED(visual->SetContent(surface.Get())) || FAILED(target->SetRoot(visual.Get()))) return false;
        SetWindowPos(window, HWND_BOTTOM, 0, 0, kWidth, kHeight, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return true;
    }

    // The compositor shows windows at the desktop's rate, and Windows hands a recorder a new picture of one 16 ms after the last at
    // the earliest. Seen with a desktop of 100 Hz: a window that drew 60 or 100 times a second was recorded 50 times, and with 60
    // each of those was up to 17 ms old. So the window draws for every composition that can be recorded and for no other one.
    struct Beat {
        double period = 1. / 60, last = 0;  // seconds
        double step() const { return std::ceil(.016 / period - .01) * period; }
        double Near(double time) const { return last + std::round((time - last) / period) * period; }
    };
    Beat Compositions() const {
        DCOMPOSITION_FRAME_STATISTICS seen{};
        if (FAILED(composition->GetFrameStatistics(&seen)) || !seen.timeFrequency.QuadPart || !seen.currentCompositionRate.Numerator) return {};
        const Beat beat{static_cast<double>(seen.currentCompositionRate.Denominator) / seen.currentCompositionRate.Numerator,
                        static_cast<double>(seen.lastFrameTime.QuadPart) / static_cast<double>(seen.timeFrequency.QuadPart)};
        return beat.period > .003 && beat.period < .05 ? beat : Beat{};
    }

    bool Draw(RecordStage& stage, const core::PictureMap& map) {
        ComPtr<ID3D11Texture2D> texture;
        POINT corner{};
        if (FAILED(surface->BeginDraw(nullptr, IID_PPV_ARGS(&texture), &corner))) return false;
        const bool drawn = stage.Draw(texture.Get(), corner, kWidth, kHeight, map);
        texture.Reset();
        return SUCCEEDED(surface->EndDraw()) && drawn && SUCCEEDED(composition->Commit());
    }

    ~Screen() {
        surface.Reset();
        visual.Reset();
        target.Reset();
        composition.Reset();
        if (window) DestroyWindow(window);
        if (owner) DestroyWindow(owner);
        if (classed) UnregisterClassW(kClass, ThisModule());
    }
};

RecordWindow::RecordWindow(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format, UINT eye_width, UINT eye_height,
                           std::function<bool()> wanted, std::function<void(const std::string&)> log, Counts& counts)
    : device_(device), queue_(queue), format_(format), eye_width_(eye_width), eye_height_(eye_height), wanted_(std::move(wanted)),
      log_(std::move(log)), counts_(counts), thread_([this] {
          if (Contained(this) == 0) return;
          // What this thread left behind may be broken. The eyes' thread may still hold the stage, so it stays where it is.
          counts_.open = false;
          static_cast<void>(stage_.release());
          if (log_) log_("recording: the window faulted and stays away");
      }) {}

RecordWindow::~RecordWindow() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

int RecordWindow::Contained(RecordWindow* self) noexcept {
    __try {
        self->Run();
        return 0;
    } __except (GetExceptionCode() < 0x80000000 ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
}

void RecordWindow::Look(core::Quat look, double time, std::uint64_t epoch) {
    if (!counts_.open) return;
    const auto given = given_.load(std::memory_order_relaxed);
    if (given - taken_.load(std::memory_order_acquire) >= samples_.size()) return;
    samples_[given % samples_.size()] = {look, time, Seconds(), epoch};
    given_.store(given + 1, std::memory_order_release);
}

void RecordWindow::Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* eyes, const RecordPicture& picture) {
    if (!counts_.open || using_stage_.test_and_set(std::memory_order_acquire)) return;
    const auto stage = stage_.get();
    if (stage && stage->Copy(list, eyes, picture)) {
        copying_ = stage;
        return;
    }
    counts_.skipped += stage != nullptr;
    using_stage_.clear(std::memory_order_release);
}

void RecordWindow::Submitted(bool ran) {
    const auto stage = std::exchange(copying_, nullptr);
    if (!stage) return;
    stage->Submitted(ran);
    counts_.copied += ran;
    using_stage_.clear(std::memory_order_release);
}

void RecordWindow::Run() {
    while (!stop_) {
        std::string error;
        if (wanted_() && !Show(error)) {
            if (log_) log_("recording: no window: " + error);
            while (!stop_ && wanted_()) Sleep(100);  // not again before the recorder went and came back
        }
        for (int i = 0; i < 10 && !stop_; ++i) Sleep(50);
    }
}

bool RecordWindow::Hold() {
    for (const double until = Seconds() + 1; using_stage_.test_and_set(std::memory_order_acquire); Sleep(1)) {
        if (Seconds() > until) return false;
    }
    return true;
}

void RecordWindow::Follow(core::SteadyLook& steady) {
    auto taken = taken_.load(std::memory_order_relaxed);
    for (const auto given = given_.load(std::memory_order_acquire); taken != given; ++taken) {
        const auto& sample = samples_[taken % samples_.size()];
        steady.Follow(sample.look, sample.time, sample.arrived, sample.epoch);
    }
    taken_.store(taken, std::memory_order_release);
}

// While the window is wanted. False, with the reason in `error`, when it cannot be, or no longer.
bool RecordWindow::Show(std::string& error) {
    auto stage = RecordStage::Create(device_.Get(), queue_.Get(), format_, eye_width_, eye_height_, error);
    if (!stage) return false;
    Screen screen;
    if (!screen.Open(stage->device())) {
        error = "Windows gives no window for it";
        return false;
    }
    const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) {
        error = "Windows gives no timer for it";
        return false;
    }
    RecordStage& pictures = *stage;
    if (!Hold()) {
        CloseHandle(timer);
        error = "the headset's pictures stand still";
        return false;
    }
    stage_ = std::move(stage);
    using_stage_.clear(std::memory_order_release);
    counts_.open = true;
    if (log_) log_("recording: window open");

    core::SteadyLook steady;
    std::uint64_t pulled = 0;
    double shown_at = 0;  // the composition that takes the next frame
    while (!stop_ && wanted_()) {
        const auto beat = screen.Compositions();
        const double wanted_at = shown_at + beat.step(), now = Seconds();
        const bool behind = wanted_at < now + .1 * beat.period;  // or the first one
        counts_.late += behind && shown_at > 0;
        shown_at = beat.Near(behind || wanted_at > now + .2 ? now + beat.period : wanted_at);
        // Right after the composition before it: nearly a whole period is left for the card, which the game keeps busy.
        const double begin = shown_at - .85 * beat.period;
        if (begin > now) {
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>((begin - now) * 1e7);
            SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
        }
        for (DWORD woke = begin > now ? WAIT_OBJECT_0 + 1 : WAIT_OBJECT_0;;) {
            for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&message);
            if (woke != WAIT_OBJECT_0 + 1) break;
            woke = MsgWaitForMultipleObjects(1, &timer, FALSE, 100, QS_ALLINPUT);
        }
        const double began = Seconds();
        Follow(steady);
        const auto* picture = pictures.Newest();
        if (pictures.lost()) {
            error = "the graphics card is gone";
            break;
        }
        if (!picture) continue;
        const auto lens = picture->flat > 0 ? std::nullopt : core::RecordLens(picture->eye);
        if (!(picture->flat > 0) && !lens) continue;
        const auto map = lens ? core::MapInto(picture->drawn, steady.At(begin, picture->drawn, *lens), *lens)
                              : core::MapWhole(picture->flat, static_cast<float>(kWidth) / kHeight);
        if (!screen.Draw(pictures, map)) {
            error = "Windows takes no more pictures for it";
            break;
        }
        ++counts_.drawn;
        counts_.pulled += steady.pulled() - std::exchange(pulled, steady.pulled());
        counts_.work_us += static_cast<std::uint64_t>((Seconds() - began) * 1e6);
    }

    counts_.open = false;
    CloseHandle(timer);
    if (!Hold()) {  // the eyes' thread died in the middle of a copy: what it used stays where it is
        static_cast<void>(stage_.release());
        return error.empty();
    }
    pictures.WaitForCopies();
    stage = std::move(stage_);
    using_stage_.clear(std::memory_order_release);
    if (log_) log_("recording: window closed");
    return error.empty();
}

}  // namespace render
