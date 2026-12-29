// The recording's window on a real desktop, with software Direct3D: it comes and goes when asked, and never gets in the way.
#include "render/record_window.h"

#include <array>
#include <mutex>

#include "region_bench.h"

using namespace bench;
using render::RecordWindow;

namespace {

constexpr UINT kEye = 64, kTall = 72;
constexpr auto kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;

// Of this process alone: the real one may be up beside the test.
HWND Window() {
    for (HWND found = nullptr; (found = FindWindowExW(nullptr, found, RecordWindow::kClass, RecordWindow::kTitle)) != nullptr;) {
        DWORD process = 0;
        if (GetWindowThreadProcessId(found, &process); process == GetCurrentProcessId()) return found;
    }
    return nullptr;
}

bool Until(auto&& true_now, int ms = 5000) {
    for (; ms > 0; ms -= 5, Sleep(5)) if (true_now()) return true;
    return false;
}

}  // namespace

int main() {
    Gpu gpu;
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, kEye, kTall, 2, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, {1, 0},
                                   D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    const auto eyes = gpu.Make(desc, D3D12_HEAP_TYPE_DEFAULT, kTarget);
    render::RecordPicture picture;
    picture.eye = picture.drawn.field = core::FrustumFromAngles(-.94f, .7f, -.96f, .77f);

    std::atomic<bool> wanted = false;
    std::mutex lock;
    std::string said;
    RecordWindow::Counts counts;
    const auto front = GetForegroundWindow();
    auto recording = std::make_unique<RecordWindow>(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kEye, kTall,
                                                    [&] { return wanted.load(); },
                                                    [&](const std::string& line) { const std::lock_guard hold(lock); said += line + "\n"; }, counts);
    double time = 50;
    const auto loop = [&] {
        recording->Look({}, time += .034, 1);
        recording->Copy(gpu.list.Get(), eyes.Get(), picture);
        gpu.Finish();
        recording->Submitted(true);
        Sleep(10);
    };
    for (int i = 0; i < 20; ++i) loop();
    Check(!Window() && !counts.open && counts.copied == 0, "nobody records: no window and no copy");

    wanted = true;
    Must(Until([&] { return counts.open.load(); }), "the window opens");
    Check(Until([&] { loop(); return counts.drawn > 20 && counts.copied > 5; }), "it draws what the headset gets");
    const auto window = Window();
    RECT box{};
    Check(window && IsWindowVisible(window) && GetClientRect(window, &box) && box.right == 2560 && box.bottom == 1440, "a recorder finds it, in its full size");
    Check(GetWindow(window, GW_OWNER) != nullptr, "it is owned, so nobody takes it for the game's window");
    Check(!(GetWindowLongW(window, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_TOPMOST)), "it is no tool window, which recorders leave out");
    Check(GetForegroundWindow() != window && (GetForegroundWindow() == front || front == nullptr || !IsWindow(front) || GetForegroundWindow() != window),
          "it never comes to the front");
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Check(!(GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOPMOST), "not even when it is told to");
    SendMessageW(window, WM_CLOSE, 0, 0);
    Check(IsWindow(window), "a request to close the game's windows does not close it");
    const auto before = counts.drawn.load();
    Check(Until([&] { return counts.drawn > before + 20; }), "with no new picture the last one goes on");

    wanted = false;
    Check(Until([&] { loop(); return !counts.open && !Window(); }), "the recorder ends and the window goes");
    const auto copied = counts.copied.load();
    for (int i = 0; i < 5; ++i) loop();
    Check(counts.copied == copied, "and so do the copies");
    wanted = true;
    Check(Until([&] { loop(); return counts.open && counts.copied > copied; }), "it comes back with the next recorder");

    // The eyes' thread stands still between a copy and its submission, longer than the window waits for it.
    auto skipped = counts.skipped.load();
    do {
        skipped = counts.skipped;
        recording->Copy(gpu.list.Get(), eyes.Get(), picture);
    } while (counts.skipped != skipped);
    const auto before_it = counts.copied.load();
    wanted = false;
    Check(Until([] { return !Window(); }), "the window goes without the eyes' thread");
    gpu.Finish();
    recording->Submitted(true);
    Check(counts.copied == before_it + 1, "which ends its copy unharmed when it goes on");
    wanted = true;
    Check(Until([&] { loop(); return counts.open && counts.copied > before_it + 1; }), "and the next recorder gets a window again");

    const auto began = GetTickCount64();
    recording.reset();
    Check(!Window() && GetTickCount64() - began < 5000, "the end of the session takes it along");  // a busy machine needs its time
    const std::lock_guard hold(lock);
    Check(said.find("faulted") == std::string::npos && said.find("no window") == std::string::npos, "with no fault on the way");
    return 0;
}
