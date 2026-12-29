// Native DXGI observations and the eligibility of their buffers for stereo delivery.
#pragma once

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>

namespace ds2vr::presentation_probe {

enum class ColorOrigin { Unknown, DefaultSrgb, Set };

struct Seen {
    std::shared_ptr<std::atomic<bool>> ended = std::make_shared<std::atomic<bool>>(false);
    HWND window = nullptr;
    IDXGISwapChain* address = nullptr;  // identity only; never hold a flip-model chain alive
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    DXGI_SWAP_CHAIN_DESC1 desc{};
    LUID luid{};
    std::uint64_t id = 0;
    std::uint64_t present = 0, present1 = 0, tests = 0, submitted = 0, failures = 0, resizes = 0;
    std::uint64_t render_submits = 0;
    std::int64_t last_qpc = 0, last_submit_qpc = 0;
    DWORD thread = 0, submit_thread = 0;
    std::recursive_mutex buffers;
    UINT index = 0;
    HRESULT last_result = S_OK;
    DXGI_COLOR_SPACE_TYPE color_space = DXGI_COLOR_SPACE_CUSTOM;
    ColorOrigin color_origin = ColorOrigin::Unknown;
    std::uint64_t color_sets = 0;
    HRESULT color_result = E_PENDING;
    bool proxied = false, queue_confirmed = true;
    unsigned resizes_in_flight = 0;
};

// Reports, command-list counters and one-shot copies share reports. Present must
// never wait for those, or lose a stereo pair just because a counter is being
// updated. Only the set of native chains and their delivery eligibility use
// delivery_. Change either under both locks. The device and queue of a published
// row never change. Its separate buffer lock still excludes an actual resize.
class Sources {
    std::mutex delivery_;

public:
    std::mutex reports;
    std::atomic<std::uint64_t> lookup_busy = 0, handoff_busy = 0;
    std::array<std::shared_ptr<Seen>, 8> all;

    [[nodiscard]] auto Edit() { return std::scoped_lock(reports, delivery_); }

    std::shared_ptr<Seen> Find(IDXGISwapChain* chain, bool wait = false) {
        std::unique_lock lock(delivery_, std::defer_lock);
        if (wait) lock.lock();
        else if (!lock.try_lock()) {
            ++lookup_busy;
            return {};
        }
        const auto found = std::ranges::find_if(all, [&](const auto& row) {
            return row && row->address == chain;
        });
        return found == all.end() ? nullptr : *found;
    }

    std::optional<DXGI_COLOR_SPACE_TYPE> ForDelivery(const Seen& row) {
        const std::unique_lock lock(delivery_, std::try_to_lock);
        if (!lock) {
            ++handoff_busy;
            return {};
        }
        if (row.resizes_in_flight || !row.queue_confirmed || row.proxied ||
            row.color_origin == ColorOrigin::Unknown) return {};
        // A second chain for the same window may have arrived since Find.
        if (std::ranges::none_of(all, [&](const auto& held) { return held.get() == &row; })) return {};
        return row.color_space;
    }
};

}  // namespace ds2vr::presentation_probe
