// The native constants and evaluate hooks share five in-flight frame tokens on the render thread.
#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include "decima/dlss.h"
#include "decima/sky_motion.h"
#include "ds2/one_eye_part.h"
#include "ds2/pair_path.h"
#include "render/build_frame.h"

namespace ds2 {

// The native consumer may finish without calling constants. Its prepared camera must leave with it.
// Evaluation takes the stored token input and can run after this scope is gone.
class DlssSourceScope {
public:
    DlssSourceScope(decima::dlss::Size drawn, std::optional<decima::sky::Stereo>& prepared, NativeDraw draw)
        : drawn_(drawn), camera_(std::exchange(prepared, std::nullopt)), draw_(draw), previous_(std::exchange(active_, this)) {}
    ~DlssSourceScope() { active_ = previous_; }
    DlssSourceScope(const DlssSourceScope&) = delete;
    DlssSourceScope& operator=(const DlssSourceScope&) = delete;

    static DlssSourceScope* Current() { return active_; }
    decima::dlss::Size drawn() const { return drawn_; }
    NativeDraw draw() const { return draw_; }
    std::optional<decima::sky::Stereo> TakeCamera() { return std::exchange(camera_, std::nullopt); }

private:
    decima::dlss::Size drawn_;
    std::optional<decima::sky::Stereo> camera_;
    NativeDraw draw_;
    DlssSourceScope* previous_;
    inline static thread_local DlssSourceScope* active_ = nullptr;
};

class DlssFrames {
public:
    // The Player recognizes the specific size warning. A missing texture on
    // an earlier frame cannot suppress it for the rest of the session.
    bool FirstShared(bool no_room) noexcept {
        return !std::exchange(no_room ? told_size_ : told_other_, true);
    }

    struct Input {
        decima::dlss::Size drawn{};
        std::optional<decima::sky::Transfer> sky;
        NativeDraw draw{};
        std::int64_t constants_at = 0;
        std::optional<decima::dlss::MiddleSize> middle{};  // the constants went to the viewports of this one
        std::optional<render::BuildFrame> turn{};  // with the option of one eye
        std::optional<TurnLarger> larger{};        // and what goes through DLSS once more of it
    };

    struct Registration {
        std::size_t slot;
        std::uint64_t order;
    };

    Registration Remember(const void* frame, Input input) {
        auto* selected = &slots_.front();
        for (auto& slot : slots_) {
            if (slot.token == frame) {
                selected = &slot;
                break;
            }
            // Empty slots have order zero. Otherwise, replace the least recent registration.
            if (slot.order < selected->order) selected = &slot;
        }
        *selected = {frame, std::move(input), ++order_};
        return {static_cast<std::size_t>(selected - slots_.data()), order_};
    }

    // The middles of the eyes go with the sky: without it they are not made.
    void SetSky(Registration registered, std::optional<decima::sky::Transfer> sky, std::optional<decima::dlss::MiddleSize> middle = {}) {
        auto& slot = slots_[registered.slot];
        if (slot.order != registered.order) return;
        slot.input.sky = std::move(sky);
        slot.input.middle = middle;
    }

    void SetTurn(Registration registered, std::optional<decima::sky::Transfer> sky, std::optional<render::BuildFrame> turn, std::optional<TurnLarger> larger = {}) {
        SetSky(registered, std::move(sky));
        auto& slot = slots_[registered.slot];
        if (slot.order != registered.order) return;
        slot.input.turn = std::move(turn);
        slot.input.larger = larger;
    }

    void Forget(const void* frame) {
        const auto known = Find(frame);
        if (known != slots_.end()) *known = {};
    }

    Input Take(const void* frame) {
        if (!frame) return {};
        const auto known = Find(frame);
        if (known == slots_.end()) return {};
        // The engine repeats its frame token addresses. Only the next evaluation may use these constants.
        auto input = std::move(known->input);
        *known = {};
        return input;
    }

private:
    struct Slot {
        const void* token = nullptr;
        Input input;
        std::uint64_t order = 0;
    };
    std::array<Slot, 5>::iterator Find(const void* frame) {
        return std::ranges::find(slots_, frame, &Slot::token);
    }

    std::array<Slot, 5> slots_{};
    std::uint64_t order_ = 0;
    bool told_size_ = false, told_other_ = false;
};

// Only the primary eye calls count. A later optional middle can fail independently.
inline NativeLink MeasureDlssPair(NativeEvaluation& trace, const decima::dlss::Tile& left,
                                 const decima::dlss::Tile& right, bool refused) noexcept {
    if (refused) return NativeLink::NoInput;
    trace.input_left = left.drawn.width;
    trace.input_right = right.drawn.width;
    trace.input_height = left.drawn.height;
    trace.output_left = left.shown.width;
    trace.output_right = right.shown.width;
    trace.output_height = left.shown.height;
    return NativeLink::TwoEyes;
}

// What the DLSS of the middles saw last. Its viewports stay while the quality changes, so without this a pair would go on from a
// picture that can be minutes old.
class MiddleHistory {
public:
    // With the constants of every picture: until Follows is called, it has no middles.
    void Next() { before_ = std::exchange(told_, std::nullopt); }
    // Whether this one can go on from the picture before. That one had its middles too, at the same full size, and DLSS made the last
    // it was told of. How large the game drew them does not matter: DLSS goes on from what it made itself.
    bool Follows(const decima::dlss::MiddleSize& size) {
        told_ = size;
        return told_ == before_ && told_ == made_;
    }
    // With every picture that goes through DLSS: until Made is called, it had none.
    void Miss() { made_.reset(); }
    void Made(const decima::dlss::MiddleSize& size) { made_ = size; }

private:
    std::optional<decima::dlss::MiddleSize> before_, told_, made_;  // the constants may come a picture ahead of DLSS
};

}  // namespace ds2
