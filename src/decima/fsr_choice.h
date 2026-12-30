// The player's D3D12 adapter decides the upscaler once per process. The simulator is separate.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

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
        if (Failure()) return false;
        if (!support.adapter || !support.hardware) return Refuse("VR stopped. Could not verify the game's graphics card.");
        if (adapter_ && adapter_ != support.adapter) return Refuse("VR stopped. The game's graphics card changed.");
        if (support.vendor == 0x10DE && route_ == Route::Player) {
            adapter_ = support.adapter;
            return true;
        }
        if (support.vendor != 0x1002) return Refuse("VR stopped. This graphics card is unsupported.");
        if (support.headset && support.headset != support.adapter)
            return Refuse("VR stopped. The headset and game are on different graphics cards.");
        if (!protected_) return Refuse("VR stopped. Desktop graphics settings could not be protected.");
        if (!support.game || !support.functions) return Refuse("VR stopped. The game's AMD FSR upscaler is unavailable.");
        if (!support.marker) return Refuse("VR stopped. The card cannot confirm completion of AMD FSR work.");
        if (!support.room) return Refuse("VR stopped. There is too little available video memory for both FSR eyes.");
        adapter_ = support.adapter;  // Present needs the verified adapter as soon as it sees the Radeon route
        route_ = Route::Radeon;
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
            if (++missing_ >= 60) Refuse("VR stopped. AMD FSR did not deliver matching stereo pairs.");
            return false;
        }
        missing_ = 0;
        return true;
    }

    Route route() const noexcept { return route_; }
    bool ProtectedPlayer() const noexcept { return adapter_ && protected_ && route_ != Route::Development && !Failure(); }
    bool Matches(std::uint64_t adapter) const noexcept { return route_ == Route::Radeon && adapter_ == adapter && !Failure(); }
    bool CheckPresent(std::uint64_t adapter) noexcept {
        if (route_ != Route::Radeon) return true;
        if (adapter != adapter_) return Refuse("VR stopped. The game's graphics card changed.");
        return !Failure();
    }
    const char* Failure() const noexcept { return failure_; }

private:
    std::array<std::atomic<std::uint64_t>, 16> complete_{};
    std::atomic<unsigned> missing_ = 0;
    std::atomic<Route> route_ = Route::Development;
    std::atomic<bool> protected_ = false;
    std::atomic<std::uint64_t> adapter_ = 0;
    std::atomic<const char*> failure_ = nullptr;
};

// The player's host embeds the mod in one DLL. Both sides of the render lease see the same selection.
inline constinit Selection selection;

}  // namespace decima::fsr
