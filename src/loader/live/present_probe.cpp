// Development's own look at the pictures the game shows: the counters of `present`, and one copy of a picture when asked.
#include "loader/live/present_probe.h"

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <charconv>
#include <memory>
#include <string_view>

#include "loader/live/command.h"
#include "loader/present_watch.h"
#include "render/present_copy.h"

namespace ds2vr {
namespace presentation_probe {
namespace {

using Microsoft::WRL::ComPtr;

const char* ColorSource(ColorOrigin origin) {
    switch (origin) {
    case ColorOrigin::DefaultSrgb: return "dxgi_default";
    case ColorOrigin::Set: return "set";
    default: return "unknown";
    }
}

enum class CapturePhase { Preparing, Armed, Submitting, Returned };

struct Capture {
    std::shared_ptr<Seen> chain;
    std::unique_ptr<render::PresentCopy> work;
    std::atomic<CapturePhase> phase = CapturePhase::Preparing;
    std::atomic<bool> cancelled = false, client_done = false;
    std::uint64_t revision = 0, serial = 0;
    std::int64_t qpc = 0;
    UINT index = 0;
    HRESULT submitted = E_PENDING, presented = E_PENDING;
    DXGI_COLOR_SPACE_TYPE color_space = DXGI_COLOR_SPACE_CUSTOM;
    ColorOrigin color_origin = ColorOrigin::Unknown;
};

// Never destroyed: on abrupt process teardown never call into a stopped GPU driver from the CRT.
struct Held {
    std::shared_ptr<Capture> capture, saved;
};
Held* g_held = nullptr;

std::uintptr_t Object(const void* pointer) { return reinterpret_cast<std::uintptr_t>(pointer); }

void CapturePresentation(Attempt& sample, IDXGISwapChain3* chain) {
    // Never delay Present for a resize or a command that holds the state lock.
    const std::unique_lock buffer_lock(sample.chain->buffers, std::try_to_lock);
    if (!buffer_lock.owns_lock()) return;
    std::shared_ptr<Capture> held;
    {
        const std::unique_lock lock(g_displays->reports, std::try_to_lock);
        if (!lock.owns_lock() || !g_held->capture || g_held->capture->cancelled || g_held->capture->phase != CapturePhase::Armed ||
            g_held->capture->chain != sample.chain || g_held->capture->revision != sample.chain->resizes ||
            sample.chain->resizes_in_flight || !sample.chain->queue_confirmed || sample.chain->proxied) return;
        held = g_held->capture;
        held->color_space = sample.chain->color_space;
        held->color_origin = sample.chain->color_origin;
        held->phase = CapturePhase::Submitting;
    }

    sample.note = held;
    auto& capture = *held;
    capture.qpc = sample.qpc;
    capture.index = sample.index;
    // Keep COM calls inside the fence and the owning lock outside it so a dependency fault cannot leave resize blocked.
    Observe([&] {
        const CopyScope scope;
        ComPtr<ID3D12Resource> buffer;
        capture.submitted = chain->GetBuffer(sample.index, IID_PPV_ARGS(&buffer));
        if (SUCCEEDED(capture.submitted) && !capture.cancelled) capture.submitted = capture.work->Submit(buffer.Get());
    });
}

void Returned(const Attempt& sample, bool extended, HRESULT result) {
    if (sample.note) {
        auto& capture = *static_cast<Capture*>(sample.note.get());
        capture.presented = result;
        capture.phase = CapturePhase::Returned;
    }
    std::unique_lock lock(g_displays->reports, std::try_to_lock);
    if (!lock.owns_lock()) return;
    auto& row = *sample.chain;
    if (extended) ++row.present1;
    else ++row.present;
    if (sample.test) ++row.tests;
    else if (result == S_OK) ++row.submitted;
    if (FAILED(result)) ++row.failures;
    row.last_result = result;
    row.last_qpc = sample.qpc;
    row.index = sample.index;
    row.thread = sample.thread;
}

void ResizedUnderCopy(const std::shared_ptr<Seen>& row) {
    if (g_held->capture && g_held->capture->chain == row && !g_held->capture->client_done) g_held->capture->cancelled = true;
}

void ColoredUnderCopy(const std::shared_ptr<Seen>& row, DXGI_COLOR_SPACE_TYPE space) {
    if (g_held->capture && g_held->capture->chain == row && g_held->capture->phase == CapturePhase::Submitting &&
        (row->color_space != space || row->color_origin == ColorOrigin::Unknown)) {
        g_held->capture->cancelled = true;
    }
}

void Submitted(ID3D12CommandQueue* queue) {
    const std::unique_lock lock(g_displays->reports, std::try_to_lock);
    if (!lock.owns_lock()) return;
    for (const auto& row : g_displays->all) {
        if (!row || row->queue.Get() != queue) continue;
        ++row->render_submits;
        row->last_submit_qpc = Qpc();
        row->submit_thread = GetCurrentThreadId();
    }
}

std::string Report() {
    if (g_faulted) return Refuse("presentation observation faulted; the game remains in charge of DXGI");
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    std::string rows = "[";
    const std::lock_guard lock(g_displays->reports);
    for (const auto& seen : g_displays->all) {
        if (!seen) continue;
        const auto luid = seen->luid;
        if (rows.size() != 1) rows += ',';
        rows += core::Json().Add("id", seen->id).Add("hwnd", Object(seen->window)).Add("device", Object(seen->device.Get()))
            .Add("queue", Object(seen->queue.Get())).Add("chain", Object(seen->address))
            .Add("luid_high", luid.HighPart).Add("luid_low", luid.LowPart).Add("width", seen->desc.Width)
            .Add("height", seen->desc.Height).Add("format", static_cast<unsigned>(seen->desc.Format)).Add("buffers", seen->desc.BufferCount)
            .Add("proxy", seen->proxied).Add("queue_confirmed", seen->queue_confirmed)
            .Add("present", seen->present).Add("present1", seen->present1).Add("tests", seen->tests)
            .Add("submitted", seen->submitted).Add("failures", seen->failures).Add("resizes", seen->resizes)
            .Add("last_qpc", seen->last_qpc).Add("index", seen->index).Add("tid", seen->thread)
            .Add("render_submits", seen->render_submits).Add("submit_qpc", seen->last_submit_qpc)
            .Add("submit_tid", seen->submit_thread)
            .Add("last_hresult", seen->last_result).Add("color_space", static_cast<unsigned>(seen->color_space))
            .Add("color_source", ColorSource(seen->color_origin)).Add("color_sets", seen->color_sets)
            .Add("color_hresult", seen->color_result).Text();
    }
    rows += ']';
    return core::Json().Add("ok", true).Add("factory_hooks", g_factory_hooks.load()).Add("measuring", g_measuring.load())
        .Add("handoff_lookup_busy", g_displays->lookup_busy.load()).Add("handoff_source_busy", g_displays->handoff_busy.load())
        .Add("handoff_calls", g_handed.load()).Add("handoff_get_buffer_failed", g_buffer_failed.load())
        .Add("handoff_buffer_busy", g_buffer_busy.load())
        .Add("qpc_frequency", frequency.QuadPart).Add("saved_copy", g_held->saved ? g_held->saved->serial : 0)
        .Add("pending_copy", g_held->capture && !g_held->capture->client_done ? g_held->capture->serial : 0)
        .Raw("chains", rows).Text();
}

std::atomic<std::uint64_t> g_copies = 0;
constexpr ULONGLONG kCaptureBudget = 2500;

struct ClientDone {
    Capture& capture;
    bool success = false;
    ~ClientDone() {
        const std::lock_guard lock(g_displays->reports);
        if (!success) capture.cancelled = true;
        capture.client_done = true;
    }
};

bool Discardable(const std::shared_ptr<Capture>& capture) {
    return !capture || (capture->client_done && capture->phase != CapturePhase::Submitting &&
                        (!capture->work || capture->work->CanDiscard()));
}

// The copies of chains that ended, outside the delivery locks.
void ReapCopies() {
    if (g_faulted) return;
    std::shared_ptr<Capture> saved, old;
    {
        const std::lock_guard lock(g_displays->reports);
        if (g_held->capture && g_held->capture->chain->ended->load()) g_held->capture->cancelled = true;
        if (g_held->saved && g_held->saved->chain->ended->load()) saved.swap(g_held->saved);
        if (g_held->capture && g_held->capture->cancelled) old = g_held->capture;
    }
    bool clear = false;
    if (old) Observe([&] { clear = Discardable(old); });
    if (clear) {
        const std::lock_guard lock(g_displays->reports);
        if (g_held->capture == old) g_held->capture.reset();
    }
}

bool SafeName(std::string_view value) {
    constexpr std::string_view valid = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
    return !value.empty() && value.size() <= 40 && value.find_first_not_of(valid) == std::string_view::npos;
}

std::string Copy(Live& live, const Words& args) {
    std::uint64_t id = 0;
    const char* end = args[1].data() + args[1].size();
    const auto parsed = std::from_chars(args[1].data(), end, id);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !id) return Refuse("use the exact swapchain id from present");
    std::filesystem::path file;
    if (args.size() == 3) {
        if (!SafeName(args[2]) || live.host.folder().empty()) return Refuse("give a safe evidence name and configure private logs");
        file = std::filesystem::path(live.host.folder()) / (args[2] + "_present.png");
        std::error_code error;
        if (std::filesystem::exists(file, error) || error) return Refuse("the evidence name is not available");
    }

    std::shared_ptr<Capture> previous;
    {
        const std::lock_guard lock(g_displays->reports);
        previous = g_held->capture;
    }
    // Inspect a finished request outside the render-facing state lock.
    bool cleared = false;
    Observe([&] { cleared = Discardable(previous); });
    if (!cleared) return Refuse("a presentation copy is still using the GPU");
    const auto current = std::make_shared<Capture>();
    DXGI_SWAP_CHAIN_DESC1 description{};
    {
        const std::lock_guard lock(g_displays->reports);
        if (g_held->capture != previous) return Refuse("another command reserved the presentation copy");
        const auto found = std::ranges::find_if(g_displays->all, [id](const auto& row) { return row && row->id == id; });
        if (found == g_displays->all.end()) return Refuse("no swapchain with that id was observed in this process");
        const auto& row = *found;
        if (!g_measuring || row->ended->load() || !IsGameWindow(row->window) || row->proxied || !row->queue_confirmed ||
            row->resizes_in_flight || !row->submitted) {
            return Refuse("the chain needs active observation, a proved native queue and no active resize");
        }
        description = row->desc;
        current->chain = row;
        current->revision = row->resizes;
        current->serial = ++g_copies;
        g_held->capture = current;
    }
    ClientDone done{*current};
    HRESULT created = E_FAIL;
    Observe([&] {
        current->work = render::PresentCopy::Create(current->chain->device.Get(), current->chain->queue.Get(), description, created);
    });
    if (!current->work || g_faulted) return Refuse("the device did not create the format-matched capture texture");
    current->phase = CapturePhase::Armed;

    const auto deadline = GetTickCount64() + kCaptureBudget;
    bool ready = false;
    while (!current->cancelled && !g_faulted && GetTickCount64() < deadline) {
        if (current->phase == CapturePhase::Returned) {
            if (FAILED(current->submitted) || current->presented != S_OK) {
                return core::Json().Add("ok", false).Add("why", "copy or native Present failed")
                    .Add("copy_hresult", current->submitted).Add("present_hresult", current->presented).Text();
            }
            Observe([&] { ready = current->work->Ready(); });
            if (ready) break;
        }
        Sleep(2);
    }
    if (!ready || current->cancelled || g_faulted) {
        return Refuse("the presentation copy was cancelled or did not retire within 2500 ms");
    }

    std::filesystem::path staged;
    struct RemoveDraft {
        const std::filesystem::path& path;
        ~RemoveDraft() { if (!path.empty()) DeleteFileW(path.c_str()); }
    } draft{staged};
    if (!file.empty()) {
        const auto temporary = file.wstring() + L"." + std::to_wstring(current->serial) + L".pending";
        const HANDLE handle = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) return Refuse("the temporary evidence name is not available");
        CloseHandle(handle);
        staged = temporary;
        std::string error;
        bool saved = false;
        const auto now = GetTickCount64();
        if (now >= deadline) return Refuse("no time remains for the presentation readback");
        {
            const CopyScope scope;
            Observe([&] { saved = current->work->Save(staged, static_cast<DWORD>(deadline - now), error); });
        }
        if (!saved) return Refuse(error.empty() ? "presentation readback failed" : error);
    }
    {
        const std::lock_guard lock(g_displays->reports);
        if (current->cancelled || g_faulted) return Refuse("the presentation copy was cancelled before publication");
        if (!staged.empty()) {
            // The final name is published only after the request is accepted. A failed rename cannot replace a file.
            if (!MoveFileExW(staged.c_str(), file.c_str(), 0)) return Refuse("the presentation PNG could not be published");
            staged.clear();
        }
        g_held->saved = current;
        done.success = true;
    }
    return core::Json().Add("ok", true).Add("copy", current->serial).Add("chain_id", id)
        .Add("texture", Object(current->work->texture())).Add("width", description.Width).Add("height", description.Height)
        .Add("index", current->index).Add("qpc", current->qpc)
        .Add("color_space", static_cast<unsigned>(current->color_space)).Add("color_source", ColorSource(current->color_origin))
        .Add("file", Utf8(file.wstring())).Text();
}

const Register present("present", "swapchain cadence, start, copy, or stop", [](Live& live, const Words& args) {
    if (args.empty()) return Report();
    if (g_faulted) return Refuse("presentation observation faulted; the game remains in charge of DXGI");
    if (args.size() == 1 && args[0] == "start") {
        const std::lock_guard lock(g_displays->reports);
        g_measuring = true;
        return core::Json().Add("ok", true).Text();
    }
    if (args.size() == 1 && args[0] == "stop") {
        std::shared_ptr<Capture> saved;
        {
            const std::lock_guard lock(g_displays->reports);
            g_measuring = false;
            if (g_held->capture) g_held->capture->cancelled = true;
            saved.swap(g_held->saved);
        }
        ReapCopies();
        return core::Json().Add("ok", true).Text();
    }
    if ((args.size() == 2 || args.size() == 3) && args[0] == "copy") return Copy(live, args);
    return Refuse("present, present start, present copy <chain id> [name], or present stop");
});

constexpr Watcher kWatcher{.before = CapturePresentation, .after = Returned, .resized = ResizedUnderCopy,
                           .colored = ColoredUnderCopy, .submitted = Submitted};

}  // namespace

void Start() {
    g_held = new Held;
    WatchPresents(&kWatcher);
}

}  // namespace presentation_probe

void StartPresentProbe() { presentation_probe::Start(); }
void TendPresentProbe() {
    presentation_probe::ReapCopies();
    presentation_probe::TendPresents();
}

}  // namespace ds2vr
