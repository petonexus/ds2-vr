// Adapter for the small number of DXGI entry points that can have different native and proxy implementations.
#pragma once

#include <array>
#include <atomic>
#include <mutex>
#include <utility>

#include "loader/gate.h"

namespace ds2vr::present_detail {

// From the DXGI interfaces declared by the Windows SDK. All are inherited slots.
enum Slot : std::size_t {
    FactoryCreate = 10, FactoryCreateForHwnd = 15,
    SwapPresent = 8, SwapResize = 13, SwapPresent1 = 22, SwapResize1 = 39,
    QueueExecute = 10,
};

struct HookSites {
    std::mutex lock;
    std::array<void*, 48> addresses{};
    std::size_t used = 0;
};

inline HookSites g_sites;

template <typename Function, auto Detour>
class Routes;

template <typename Result, typename... Arguments, auto Detour>
class Routes<Result(Arguments...), Detour> {
    using Original = Result (STDMETHODCALLTYPE*)(Arguments...);
    static constexpr std::size_t kLimit = 8;

    template <std::size_t slot>
    static Result STDMETHODCALLTYPE Call(Arguments... args) {
        const auto original = reinterpret_cast<Original>(originals_[slot].load(std::memory_order_acquire));
        return Detour(original, args...);
    }

    template <std::size_t... i>
    static auto Stubs(std::index_sequence<i...>) { return std::array<Original, sizeof...(i)>{&Call<i>...}; }

public:
    static bool Install(void* target) {
        const std::lock_guard lock(g_sites.lock);
        if (!target) return false;
        for (std::size_t i = 0; i < used_; ++i) {
            if (addresses_[i] == target) return true;
        }
        if (used_ == kLimit || g_sites.used == g_sites.addresses.size()) return false;
        // A shared address must have the same signature as the slot through which it is called.
        for (std::size_t i = 0; i < g_sites.used; ++i) {
            if (g_sites.addresses[i] == target) return false;
        }
        std::string why;
        const auto entries = Stubs(std::make_index_sequence<kLimit>{});
        if (!Patch(target, reinterpret_cast<void*>(entries[used_]), originals_[used_], why)) {
            originals_[used_] = nullptr;
            return false;
        }
        g_sites.addresses[g_sites.used++] = target;
        addresses_[used_++] = target;
        return true;
    }

private:
    static inline std::array<void*, kLimit> addresses_{};
    static inline std::array<std::atomic<void*>, kLimit> originals_{};
    static inline std::size_t used_ = 0;
};

}  // namespace ds2vr::present_detail
