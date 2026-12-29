// The game's own native swapchains and each picture they show, handed to the mod (presented.h). Development adds a watcher.
#pragma once

#include <atomic>
#include <memory>
#include <type_traits>

#include "loader/fence.h"
#include "loader/present_sources.h"

namespace ds2vr::presentation_probe {

struct Attempt {
    std::shared_ptr<Seen> chain;
    std::shared_ptr<void> note;  // a watcher's own
    std::int64_t qpc = 0;
    UINT index = 0;
    DWORD thread = 0;
    bool test = false;
};

// What development hears of. All of them run inside Observe; `resized` and `colored` with both locks of Sources held.
struct Watcher {
    void (*before)(Attempt& sample, IDXGISwapChain3* chain);
    void (*after)(const Attempt& sample, bool extended, HRESULT result);
    void (*resized)(const std::shared_ptr<Seen>& row);
    void (*colored)(const std::shared_ptr<Seen>& row, DXGI_COLOR_SPACE_TYPE space);  // before the row takes the new one
    void (*submitted)(ID3D12CommandQueue* queue);
};

// Call off the loader lock, once, before the first mod starts. `watcher` may be null and must outlive the process.
void WatchPresents(const Watcher* watcher);
// Lets go of the swapchains that ended. Call it now and then from a thread that is not the game's.
void TendPresents();

inline Sources* g_displays = nullptr;  // from WatchPresents on, and never destroyed
inline std::atomic<bool> g_faulted = false, g_measuring = true;
inline std::atomic<unsigned> g_factory_hooks = 0;
inline std::atomic<std::uint64_t> g_handed = 0, g_buffer_busy = 0, g_buffer_failed = 0;

// The host's own work on the GPU, which is none of the game's.
inline thread_local bool g_copy_work = false;
struct CopyScope {
    CopyScope() { g_copy_work = true; }
    ~CopyScope() { g_copy_work = false; }
};

inline std::int64_t Qpc() {
    LARGE_INTEGER timestamp{};
    QueryPerformanceCounter(&timestamp);
    return timestamp.QuadPart;
}

bool IsGameWindow(HWND hwnd);

template <typename Callable>
void Observe(Callable&& body) noexcept {
    if (g_faulted) return;
    Fault fault{};
    using Callback = std::remove_reference_t<Callable>;
    if (!Fence([](void* context) {
        try { (*static_cast<Callback*>(context))(); }
        catch (...) { g_faulted = true; }
    }, &body, fault)) g_faulted = true;
}

}  // namespace ds2vr::presentation_probe
