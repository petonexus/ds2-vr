// A game window in the background must go on believing it has the front. Two windows of this process stand in for the
// game and for a program that took the front: the stand-in's window procedure records what it is told. What the system
// sends when another window gets the front (WM_NCACTIVATE 0, WM_ACTIVATE 0, WM_KILLFOCUS, WM_ACTIVATEAPP 0) must never
// reach it, and what it sends when the window gets the front must reach it, in the system's order, while the controller is
// not read. The foreground window and the cursor must not move.
#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

#include "loader/live/quiet.h"

namespace {

using namespace std::chrono_literals;

struct Seen {
    std::atomic<int> lost{0}, kept{0};  // deactivating and activating messages
    std::mutex lock;
    std::vector<UINT> order;  // the activating messages, as they came
};
Seen game, other, owned;
HWND game_window = nullptr, other_window = nullptr, owned_window = nullptr;
std::atomic<bool> ready{false};
std::atomic<DWORD> window_thread{0};
ds2vr::Log keeper_log;  // never opened; it outlives the keeper, which runs until the process ends

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "quiet window: %s\n", why);
    std::exit(1);
}

LRESULT CALLBACK Record(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    const bool deactivating = (message == WM_NCACTIVATE || message == WM_ACTIVATEAPP) ? !wparam
                              : message == WM_ACTIVATE ? LOWORD(wparam) == WA_INACTIVE : message == WM_KILLFOCUS;
    const bool activating = message == WM_SETFOCUS || ((message == WM_NCACTIVATE || message == WM_ACTIVATEAPP ||
                                                        message == WM_ACTIVATE) && !deactivating);
    Seen& seen = window == game_window ? game : window == other_window ? other : owned;
    if (deactivating) ++seen.lost;
    if (activating) {
        ++seen.kept;
        const std::lock_guard guard(seen.lock);
        seen.order.push_back(message);
    }
    // These are only recorded: the default procedure would answer some of them with messages of its own.
    const bool recorded = deactivating || activating || message == WM_ACTIVATE;
    return recorded ? (message == WM_NCACTIVATE ? TRUE : 0) : DefWindowProcW(window, message, wparam, lparam);
}

// The windows live on a thread of their own, as the game's window lives on the game's thread.
void Windows() {
    window_thread = GetCurrentThreadId();
    WNDCLASSW type{};
    type.lpfnWndProc = Record;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"GameNxApp";
    RegisterClassW(&type);
    type.lpszClassName = L"SomeOtherProgram";
    RegisterClassW(&type);
    // Hidden: the case needs no window on the person's screen. The other window is the bigger one.
    game_window = CreateWindowExW(0, L"GameNxApp", L"stand-in game", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, nullptr, nullptr,
                                  type.hInstance, nullptr);
    other_window = CreateWindowExW(0, L"SomeOtherProgram", L"another program", WS_OVERLAPPEDWINDOW, 0, 0, 800, 600, nullptr,
                                   nullptr, type.hInstance, nullptr);
    // A window that another one owns, and the biggest of all, is never the game's window.
    owned_window = CreateWindowExW(0, L"SomeOtherProgram", L"owned by another program", WS_POPUP, 0, 0, 1600, 1200,
                                   other_window, nullptr, type.hInstance, nullptr);
    ready = true;
    for (MSG message; GetMessageW(&message, nullptr, 0, 0) > 0;) {
        if (message.message == WM_APP) DestroyWindow(game_window);  // the game's window goes away
        DispatchMessageW(&message);
    }
}

template <typename Condition>
bool Within(std::chrono::milliseconds time, Condition done) {
    for (const auto end = std::chrono::steady_clock::now() + time; std::chrono::steady_clock::now() < end;) {
        if (done()) return true;
        std::this_thread::sleep_for(10ms);
    }
    return done();
}

}  // namespace

int main() {
    std::thread thread(Windows);
    thread.detach();
    Check(Within(5s, [] { return ready.load(); }), "the windows were not made");
    const HWND front = GetForegroundWindow();
    LASTINPUTINFO input{sizeof input};
    GetLastInputInfo(&input);
    const DWORD input_before = input.dwTime;
    POINT cursor{};
    GetCursorPos(&cursor);
    RECT clip{};
    GetClipCursor(&clip);

    // What the system sends to a window that lost the front reaches an ordinary window as it is.
    const auto lose = [](HWND window) {
        SendMessageW(window, WM_NCACTIVATE, FALSE, 0);
        SendMessageW(window, WM_ACTIVATE, WA_INACTIVE, 0);
        SendMessageW(window, WM_KILLFOCUS, 0, 0);
        SendMessageW(window, WM_ACTIVATEAPP, FALSE, 0);
    };
    lose(game_window);
    lose(other_window);
    Check(game.lost == 4 && other.lost == 4, "an ordinary window does not hear that it lost the front");

    ds2vr::KeepActive(keeper_log);
    ds2vr::KeepActive(keeper_log);  // the second call does nothing
    Check(Within(3s, [] { return game.kept >= 4; }), "the game's window was never told that it is active");
    {
        const std::lock_guard guard(game.lock);  // the order of the system, and nothing else
        const std::vector<UINT> expected{WM_ACTIVATEAPP, WM_ACTIVATE, WM_SETFOCUS, WM_NCACTIVATE};
        Check(game.order.size() >= 4 && std::vector<UINT>(game.order.begin(), game.order.begin() + 4) == expected,
              "the game's window was not told in the order the system uses");
    }

    // From now on the game's window hears nothing of a loss, and the answer is that the change is accepted.
    for (int i = 0; i < 3; ++i) Check(SendMessageW(game_window, WM_NCACTIVATE, FALSE, 0) == TRUE, "the answer must be TRUE");
    SendMessageW(game_window, WM_ACTIVATE, WA_INACTIVE, 0);
    SendMessageW(game_window, WM_KILLFOCUS, 0, 0);
    SendMessageW(game_window, WM_ACTIVATEAPP, FALSE, 0);
    PostMessageW(game_window, WM_NCACTIVATE, FALSE, 0);
    PostMessageW(game_window, WM_KILLFOCUS, 0, 0);
    std::this_thread::sleep_for(200ms);
    Check(game.lost == 4, "the game's window heard that it lost the front");  // the four from before the keeper
    Check(game.kept >= 5, "a loss of the front did not reach the game as being active");  // the NCACTIVATE passed on

    // A window that is not the game's, and a bigger one, is left as it is.
    lose(other_window);
    Check(other.lost == 8 && other.kept == 0, "another window was touched");

    // The controller is not read here, so the keeper reminds the window every second or so.
    const int before = game.kept;
    Check(Within(3500ms, [before] { return game.kept >= before + 8; }), "the window was not reminded while polls stood still");

    // The window goes away; the next one of this process, whichever it is, takes its place.
    PostThreadMessageW(window_thread, WM_APP, 0, 0);
    Check(Within(3s, [] { return other.kept >= 4; }), "the keeper did not move to the window that is left");
    const int lost = other.lost;
    lose(other_window);
    Check(other.lost == lost, "the window that is left still heard of a loss");
    Check(owned.kept == 0, "a window that another one owns was taken for the game's");

    // Nothing was done to the front, the cursor or the clip.
    POINT cursor_after{};
    GetCursorPos(&cursor_after);
    RECT clip_after{};
    GetClipCursor(&clip_after);
    const HWND front_after = GetForegroundWindow();
    const bool same = front_after == front && cursor.x == cursor_after.x && cursor.y == cursor_after.y &&
                      clip.left == clip_after.left && clip.right == clip_after.right && clip.top == clip_after.top &&
                      clip.bottom == clip_after.bottom;
    DWORD owner = 0;
    GetWindowThreadProcessId(front_after, &owner);
    GetLastInputInfo(&input);
    // Someone at the PC moves the front and the cursor too: then only a front taken by this process is the keeper's doing.
    if (!same && owner != GetCurrentProcessId() && input.dwTime != input_before) {
        std::fprintf(stderr, "quiet window: skipped: someone used the PC while the test ran\n");
        return 77;
    }
    Check(same, "the foreground window, the cursor or its clip moved");
    return 0;
}
