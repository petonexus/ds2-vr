// The player's D3D12 adapter decides the upscaler once per process. The simulator is separate.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "core/fsr_stop.h"

namespace decima::fsr {

enum class Route { Development, Player, Radeon };

// FSR upscales each real eye before OpenXR receives the pair. An external layer
// can generate frames from the submitted images without changing this choice.
struct Support {
    std::uint32_t vendor = 0;
    std::uint64_t adapter = 0;
    bool hardware = false;
    bool game = false;
    bool functions = false;
    bool marker = false;
    bool room = false;
    std::uint64_t headset = 0;  // OpenXR may leave its adapter unspecified.
};

// There is no retry after a refusal. Keep a stable reason available to both the session and the player host.
class Selection {
public:
    void PlayerGraphicsReady(bool ready) noexcept {
        if (route_ == Route::Development) route_ = Route::Player;
        protected_ = ready;
    }

    bool Refuse(const char* reason) noexcept {
        const char* none = nullptr;
        failure_.compare_exchange_strong(none, reason);
        return false;
    }

    bool Begin(const Support& support) noexcept {
        accepted_ = false;
        if (Failure()) return false;
        // Only a previous Radeon session can lose its FSR device. Keep the
        // initial checks and other vendors independent of FSR diagnostics.
        if (route_ == Route::Radeon && (!support.hardware || support.adapter != adapter_ || support.vendor != 0x1002))
            return Refuse(core::FsrStop::kLostAdapter);
        if (!support.adapter || !support.hardware) return Refuse("VR stopped. Could not verify the game's graphics card.");
        if (adapter_ && adapter_ != support.adapter) return Refuse("VR stopped. The game's graphics card changed.");
        const bool different = support.headset && support.headset != support.adapter;
        if (support.vendor == 0x10DE && route_ == Route::Player) {
            // The XR runtime can come back on the correct adapter. Keep the
            // presenting card's identity, but disallow changes until then.
            if (different) return false;
            adapter_ = support.adapter;
            accepted_ = true;
            return true;
        }
        if (support.vendor != 0x1002) return Refuse("VR stopped. This graphics card is unsupported.");
        if (different)
            return Refuse(core::FsrStop::kAdapter);
        if (!protected_) return Refuse(core::FsrStop::kProtect);
        if (!support.game || !support.functions) return Refuse(core::FsrStop::kUnavailable);
        if (!support.marker) return Refuse(core::FsrStop::kCompletion);
        if (!support.room) return Refuse(core::FsrStop::kMemory);
        adapter_ = support.adapter;  // Present needs the verified adapter as soon as it sees the Radeon route
        route_ = Route::Radeon;
        accepted_ = true;
        return true;
    }

    // Render and Present run on different threads. A successful call for one draw cannot certify another.
    void Paired(std::uint64_t draw) noexcept {
        if (draw) complete_[draw % complete_.size()] = draw;
    }

    bool PairReady(std::uint64_t draw) noexcept {
        if (route_ != Route::Radeon) return true;
        if (Failure()) return false;
        if (!draw || complete_[draw % complete_.size()] != draw) {
            if (++missing_ >= 60) Refuse(core::FsrStop::kUnmatched);
            return false;
        }
        missing_ = 0;
        return true;
    }

    Route route() const noexcept { return route_; }
    bool ProtectedPlayer() const noexcept { return accepted_ && protected_ && !Failure(); }
    bool MayBorrowGraphics() const noexcept { return route_ == Route::Development || ProtectedPlayer(); }
    bool Matches(std::uint64_t adapter) const noexcept { return route_ == Route::Radeon && adapter_ == adapter && !Failure(); }
    bool CheckPresent(std::uint64_t adapter) noexcept {
        if (route_ != Route::Radeon) return true;
        if (adapter != adapter_) return Refuse(core::FsrStop::kLostAdapter);
        return !Failure();
    }
    const char* Failure() const noexcept { return failure_; }

private:
    std::array<std::atomic<std::uint64_t>, 16> complete_{};
    std::atomic<unsigned> missing_ = 0;
    std::atomic<Route> route_ = Route::Development;
    std::atomic<bool> protected_ = false;
    std::atomic<bool> accepted_ = false;
    std::atomic<std::uint64_t> adapter_ = 0;
    std::atomic<const char*> failure_ = nullptr;
};

// The player's host embeds the mod in one DLL. Both sides of the render lease see the same selection.
inline constinit Selection selection;

}  // namespace decima::fsr
