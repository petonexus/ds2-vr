// Observe the exact native DXGI swapchain created for a top-level game window and the direct queue passed at creation.
#include "loader/present_watch.h"

#include <wrl/implements.h>

#include "loader/present_hooks.h"
#include "loader/presented.h"

namespace ds2vr::presentation_probe {
namespace {

using Microsoft::WRL::ComPtr;
using namespace present_detail;

const Watcher* g_watcher = nullptr;

// The documented third-party QueryInterface identifier in Streamline's programming guide, section 5.3.
struct __declspec(uuid("ADEC44E2-61F0-45C3-AD9F-1B37379284FF")) StreamlineNative;
struct __declspec(uuid("f148fbec-07da-4f28-a858-c0dc963fb95e")) Observation;
const GUID& kStreamlineNative = __uuidof(StreamlineNative);
const GUID& kObservation = __uuidof(Observation);

std::atomic<std::uint64_t> g_serial = 0;
thread_local unsigned g_present_depth = 0;

// The swapchain owns only this notification, never the queue or our copy of a frame.
// Do not take host locks or call D3D from a DXGI release callback.
std::atomic<bool> g_retired = false;
struct __declspec(uuid("1DB744AC-223D-4FEA-B90F-ED14EE87A812")) ChainToken;
class ChainLife final : public Microsoft::WRL::RuntimeClass<
                            Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IUnknown> {
public:
    explicit ChainLife(std::shared_ptr<std::atomic<bool>> ended) : ended_(std::move(ended)) {}
    ~ChainLife() override {
        *ended_ = true;
        g_retired = true;
    }

private:
    std::shared_ptr<std::atomic<bool>> ended_;
};

struct PresentScope {
    PresentScope() { ++g_present_depth; }
    ~PresentScope() { --g_present_depth; }
};

void* Entry(IUnknown* object, Slot slot) { return (*reinterpret_cast<void***>(object))[slot]; }

template <typename Interface>
ComPtr<Interface> Native(IUnknown* incoming, bool& proxy) {
    if (!incoming) return {};
    ComPtr<IUnknown> underlying;
    const auto result = incoming->QueryInterface(kStreamlineNative, reinterpret_cast<void**>(underlying.GetAddressOf()));
    if (SUCCEEDED(result) && underlying) proxy = true;
    else if (result != E_NOINTERFACE) return {};
    ComPtr<Interface> answer;
    (underlying ? underlying.Get() : incoming)->QueryInterface(IID_PPV_ARGS(&answer));
    return answer;
}

std::uint64_t Tag(IDXGISwapChain* chain) {
    std::uint64_t id = 0;
    UINT bytes = sizeof id;
    return SUCCEEDED(chain->GetPrivateData(kObservation, &bytes, &id)) && bytes == sizeof id ? id : 0;
}

void Hand(const Attempt& sample, IDXGISwapChain3* chain) {
    // As with a copy: never delay the game for a resize or a command, and keep a resize out meanwhile.
    const std::unique_lock buffer_lock(sample.chain->buffers, std::try_to_lock);
    if (!buffer_lock.owns_lock()) {
        ++g_buffer_busy;
        return;
    }
    const auto& row = *sample.chain;
    const auto color = g_displays->ForDelivery(row);
    if (!color) return;
    live::Presented picture{row.device.Get(), row.queue.Get(), nullptr, ++g_handed, sample.qpc,
                            static_cast<std::uint32_t>(*color)};
    Observe([&] {
        const CopyScope scope;
        ComPtr<ID3D12Resource> buffer;
        if (FAILED(chain->GetBuffer(sample.index, IID_PPV_ARGS(&buffer)))) {
            ++g_buffer_failed;
            return;
        }
        picture.buffer = buffer.Get();
        CallPresented(picture);
    });
}

Attempt Before(IDXGISwapChain* chain, UINT flags, bool partial = false) {
    const auto found = g_displays->Find(chain);
    if (!found || Tag(chain) != found->id) return {};
    ComPtr<IDXGISwapChain3> modern;
    if (FAILED(chain->QueryInterface(IID_PPV_ARGS(&modern)))) return {};
    Attempt sample{found, {}, Qpc(), modern->GetCurrentBackBufferIndex(), GetCurrentThreadId(),
                   (flags & DXGI_PRESENT_TEST) != 0};
    constexpr UINT kUnsupported = DXGI_PRESENT_TEST | DXGI_PRESENT_DO_NOT_WAIT | DXGI_PRESENT_DO_NOT_SEQUENCE;
    if (!partial && !(flags & kUnsupported)) {
        if (g_watcher) g_watcher->before(sample, modern.Get());
        Hand(sample, modern.Get());
    }
    return sample;
}

void After(const Attempt& sample, bool extended, HRESULT result) {
    if (sample.chain && g_watcher) g_watcher->after(sample, extended, result);
}

using PresentFn = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
HRESULT Present(PresentFn original, IDXGISwapChain* chain, UINT interval, UINT flags) {
    const PresentScope scope;
    Attempt sample;
    const DWORD entry = GetLastError();
    if (g_measuring && g_present_depth == 1) Observe([&] { sample = Before(chain, flags); });
    SetLastError(entry);
    const auto result = original(chain, interval, flags);
    const DWORD last = GetLastError();
    Observe([&] { After(sample, false, result); });
    SetLastError(last);
    return result;
}

using Present1Fn = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
HRESULT Present1(Present1Fn original, IDXGISwapChain1* chain, UINT interval, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
    const PresentScope scope;
    Attempt sample;
    const DWORD entry = GetLastError();
    if (g_measuring && g_present_depth == 1) Observe([&] {
        const bool partial = params && (params->DirtyRectsCount || params->pScrollRect || params->pScrollOffset);
        sample = Before(chain, flags, partial);
    });
    SetLastError(entry);
    const auto result = original(chain, interval, flags, params);
    const DWORD last = GetLastError();
    Observe([&] { After(sample, true, result); });
    SetLastError(last);
    return result;
}

std::shared_ptr<Seen> Resizing(IDXGISwapChain* chain) {
    const auto row = g_displays->Find(chain, true);
    if (!row || Tag(chain) != row->id) return {};
    const auto lock = g_displays->Edit();
    ++row->resizes_in_flight;
    return row;
}

void Resized(const std::shared_ptr<Seen>& row, IDXGISwapChain* chain, HRESULT result, bool explicit_queues) {
    if (!row) return;
    DXGI_SWAP_CHAIN_DESC1 desc{};
    ComPtr<IDXGISwapChain1> modern;
    const bool described = SUCCEEDED(chain->QueryInterface(IID_PPV_ARGS(&modern))) && SUCCEEDED(modern->GetDesc1(&desc));
    const auto lock = g_displays->Edit();
    --row->resizes_in_flight;
    if (SUCCEEDED(result)) {
        if (g_watcher) g_watcher->resized(row);
        ++row->resizes;
        row->color_space = DXGI_COLOR_SPACE_CUSTOM;
        row->color_origin = ColorOrigin::Unknown;
        if (described) row->desc = desc;
        if (explicit_queues || !described) row->queue_confirmed = false;
    }
}

using ResizeFn = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
HRESULT Resize(ResizeFn original, IDXGISwapChain* chain, UINT count, UINT width, UINT height, DXGI_FORMAT format, UINT flags) {
    std::shared_ptr<Seen> seen;
    const DWORD entry = GetLastError();
    Observe([&] { seen = Resizing(chain); });
    // A resize can wait for a short CPU recording. Present only tries this lock and always runs its original.
    std::unique_lock<std::recursive_mutex> buffers;
    if (seen) buffers = std::unique_lock(seen->buffers);
    SetLastError(entry);
    const auto result = original(chain, count, width, height, format, flags);
    const DWORD last = GetLastError();
    Observe([&] { Resized(seen, chain, result, false); });
    SetLastError(last);
    return result;
}

using Resize1Fn = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*);
HRESULT Resize1(Resize1Fn original, IDXGISwapChain3* chain, UINT count, UINT width, UINT height, DXGI_FORMAT format, UINT flags,
                const UINT* masks, IUnknown* const* queues) {
    std::shared_ptr<Seen> seen;
    const DWORD entry = GetLastError();
    Observe([&] { seen = Resizing(chain); });
    // A resize can wait for a short CPU recording. Present only tries this lock and always runs its original.
    std::unique_lock<std::recursive_mutex> buffers;
    if (seen) buffers = std::unique_lock(seen->buffers);
    SetLastError(entry);
    const auto result = original(chain, count, width, height, format, flags, masks, queues);
    const DWORD last = GetLastError();
    Observe([&] { Resized(seen, chain, result, queues != nullptr); });
    SetLastError(last);
    return result;
}

using Presents = Routes<HRESULT(IDXGISwapChain*, UINT, UINT), Present>;
using Presents1 = Routes<HRESULT(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*), Present1>;
using Resizes = Routes<HRESULT(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT), Resize>;
using Resizes1 = Routes<HRESULT(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*), Resize1>;

constexpr Slot kSetColorSlot = static_cast<Slot>(38);  // IDXGISwapChain3::SetColorSpace1
using SetColorFn = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE);
HRESULT SetColor(SetColorFn original, IDXGISwapChain3* chain, DXGI_COLOR_SPACE_TYPE space) {
    std::shared_ptr<Seen> seen;
    const DWORD entry = GetLastError();
    Observe([&] {
        auto candidate = g_displays->Find(chain, true);
        if (candidate && Tag(chain) == candidate->id) seen = std::move(candidate);
    });
    // Serialize color mutation with CPU recording, the same way as resize. Present only tries this lock.
    std::unique_lock<std::recursive_mutex> buffers;
    if (seen) buffers = std::unique_lock(seen->buffers);
    SetLastError(entry);
    const HRESULT result = original(chain, space);
    const DWORD last = GetLastError();
    if (seen) Observe([&] {
        const auto lock = g_displays->Edit();
        seen->color_result = result;
        if (result != S_OK) return;
        ++seen->color_sets;
        if (g_watcher) g_watcher->colored(seen, space);
        seen->color_space = space;
        seen->color_origin = ColorOrigin::Set;
    });
    SetLastError(last);
    return result;
}
using SetColors = Routes<HRESULT(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE), SetColor>;

using ExecuteFn = void (STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
void Execute(ExecuteFn original, ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists) {
    const DWORD last = GetLastError();
    if (g_measuring && count && !g_copy_work) Observe([&] { g_watcher->submitted(queue); });
    SetLastError(last);
    original(queue, count, lists);
}
using Executes = Routes<void(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*), Execute>;

bool SameDevice(ID3D12Device* queue_device, IDXGISwapChain3* chain) {
    ComPtr<ID3D12Resource> buffer;
    ComPtr<IUnknown> buffer_device, queue_identity;
    return SUCCEEDED(chain->GetBuffer(chain->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&buffer))) &&
           SUCCEEDED(buffer->GetDevice(IID_PPV_ARGS(&buffer_device))) &&
           SUCCEEDED(queue_device->QueryInterface(IID_PPV_ARGS(&queue_identity))) &&
           buffer_device.Get() == queue_identity.Get();
}

void Created(IUnknown* device, HWND window, IDXGISwapChain* chain) {
    if (!IsGameWindow(window)) return;
    bool proxied = false;
    auto queue = Native<ID3D12CommandQueue>(device, proxied);
    const auto swapchain = Native<IDXGISwapChain3>(chain, proxied);
    if (!queue || !swapchain || queue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return;

    auto row = std::make_shared<Seen>();
    row->window = window;
    row->address = swapchain.Get();
    row->queue = std::move(queue);
    row->proxied = proxied;
    HWND actual = nullptr;
    if (FAILED(row->queue->GetDevice(IID_PPV_ARGS(&row->device))) || !SameDevice(row->device.Get(), swapchain.Get()) ||
        FAILED(swapchain->GetDesc1(&row->desc)) || FAILED(swapchain->GetHwnd(&actual)) || actual != window) return;
    row->luid = row->device->GetAdapterLuid();
    if (const auto duplicate = g_displays->Find(swapchain.Get(), true); duplicate && Tag(swapchain.Get()) == duplicate->id) {
        const auto lock = g_displays->Edit();
        duplicate->proxied |= proxied;
        if (proxied && duplicate->color_origin == ColorOrigin::DefaultSrgb) {
            duplicate->color_space = DXGI_COLOR_SPACE_CUSTOM;
            duplicate->color_origin = ColorOrigin::Unknown;
        }
        duplicate->queue_confirmed &= duplicate->queue.Get() == row->queue.Get();
        return;
    }

    const bool present = Presents::Install(Entry(swapchain.Get(), SwapPresent));
    const bool present1 = Presents1::Install(Entry(swapchain.Get(), SwapPresent1));
    if (!present && !present1) return;
    const bool resize = Resizes::Install(Entry(swapchain.Get(), SwapResize));
    const bool resize1 = Resizes1::Install(Entry(swapchain.Get(), SwapResize1));
    if (SetColors::Install(Entry(swapchain.Get(), kSetColorSlot)) && !proxied &&
        (row->desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM || row->desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
         row->desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM)) {
        // The DXGI Advanced Color contract defaults these native swapchains to sRGB without a SetColorSpace1 call.
        row->color_space = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
        row->color_origin = ColorOrigin::DefaultSrgb;
    }
    if (g_watcher) Executes::Install(Entry(row->queue.Get(), QueueExecute));
    row->queue_confirmed = resize && resize1;
    row->id = ++g_serial;
    const auto life = Microsoft::WRL::Make<ChainLife>(row->ended);
    if (!life || FAILED(swapchain->SetPrivateDataInterface(__uuidof(ChainToken), life.Get()))) return;
    if (FAILED(swapchain->SetPrivateData(kObservation, sizeof row->id, &row->id))) return;

    const auto lock = g_displays->Edit();
    for (auto& slot : g_displays->all) {
        if (slot && (slot->window == window || slot->address == row->address)) {
            slot.swap(row);
            return;
        }
    }
    for (auto& slot : g_displays->all) {
        if (!slot) {
            slot.swap(row);
            return;
        }
    }
}

using CreateFn = HRESULT (STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
HRESULT Create(CreateFn original, IDXGIFactory* factory, IUnknown* device, DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** chain) {
    const auto result = original(factory, device, desc, chain);
    const DWORD last = GetLastError();
    if (SUCCEEDED(result) && desc && chain && *chain) Observe([&] { Created(device, desc->OutputWindow, *chain); });
    SetLastError(last);
    return result;
}

using HwndFn = HRESULT (STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*,
                                            const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
HRESULT CreateForHwnd(HwndFn original, IDXGIFactory2* factory, IUnknown* device, HWND window, const DXGI_SWAP_CHAIN_DESC1* desc,
                      const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen, IDXGIOutput* output, IDXGISwapChain1** chain) {
    const auto result = original(factory, device, window, desc, fullscreen, output, chain);
    const DWORD last = GetLastError();
    if (SUCCEEDED(result) && chain && *chain) Observe([&] { Created(device, window, *chain); });
    SetLastError(last);
    return result;
}

using Creates = Routes<HRESULT(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**), Create>;
using CreatesForHwnd = Routes<HRESULT(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*,
    const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**), CreateForHwnd>;

void WatchFactory(IUnknown* source) {
    ComPtr<IDXGIFactory> original;
    if (FAILED(source->QueryInterface(IID_PPV_ARGS(&original)))) return;
    bool proxied = false;
    const auto native = Native<IDXGIFactory>(source, proxied);
    const auto watch = [](IDXGIFactory* factory) {
        Creates::Install(Entry(factory, FactoryCreate));
        ComPtr<IDXGIFactory2> modern;
        if (SUCCEEDED(factory->QueryInterface(IID_PPV_ARGS(&modern)))) {
            CreatesForHwnd::Install(Entry(modern.Get(), FactoryCreateForHwnd));
        }
    };
    if (native && native.Get() != original.Get()) watch(native.Get());
    watch(original.Get());
}

using FactoryFn = HRESULT (WINAPI*)(REFIID, void**);
HRESULT Factory(FactoryFn original, REFIID iid, void** output) {
    const auto result = original(iid, output);
    const DWORD last = GetLastError();
    if (SUCCEEDED(result) && output && *output) Observe([&] { WatchFactory(static_cast<IUnknown*>(*output)); });
    SetLastError(last);
    return result;
}

using Factory2Fn = HRESULT (WINAPI*)(UINT, REFIID, void**);
HRESULT Factory2(Factory2Fn original, UINT flags, REFIID iid, void** output) {
    const auto result = original(flags, iid, output);
    const DWORD last = GetLastError();
    if (SUCCEEDED(result) && output && *output) Observe([&] { WatchFactory(static_cast<IUnknown*>(*output)); });
    SetLastError(last);
    return result;
}

}  // namespace

bool IsGameWindow(HWND hwnd) {
    DWORD pid = 0;
    return hwnd && GetAncestor(hwnd, GA_ROOT) == hwnd && GetWindowThreadProcessId(hwnd, &pid) && pid == GetCurrentProcessId();
}

void TendPresents() {
    if (g_faulted || !g_retired.exchange(false)) return;
    // Let the last D3D reference go on the host thread and outside the delivery locks.
    decltype(g_displays->all) retired;
    const auto lock = g_displays->Edit();
    for (std::size_t i = 0; i < g_displays->all.size(); ++i) {
        auto& row = g_displays->all[i];
        if (row && row->ended->load()) retired[i].swap(row);
    }
}

void WatchPresents(const Watcher* watcher) {
    g_watcher = watcher;
    g_displays = new Sources;
    Observe([] {
        for (const auto name : {L"dxgi.dll", L"sl.interposer.dll"}) {
            const auto module = GetModuleHandleW(name);
            if (!module) continue;
            for (const auto export_name : {"CreateDXGIFactory", "CreateDXGIFactory1"}) {
                if (Routes<HRESULT(REFIID, void**), Factory>::Install(
                        reinterpret_cast<void*>(GetProcAddress(module, export_name)))) ++g_factory_hooks;
            }
            if (Routes<HRESULT(UINT, REFIID, void**), Factory2>::Install(
                    reinterpret_cast<void*>(GetProcAddress(module, "CreateDXGIFactory2")))) ++g_factory_hooks;
        }
    });
}

}  // namespace ds2vr::presentation_probe
