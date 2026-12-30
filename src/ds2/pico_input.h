// A reduced PICO view can outlive the game's switch to native input.
// Only a witnessed apply can authorize that combination for per-eye DLSS.
#pragma once

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>

#include "decima/dlss.h"

namespace ds2 {

struct PicoTarget {
    void* app;
    const void* chain;
    std::array<std::int32_t, 2> output;
    bool operator==(const PicoTarget&) const = default;
};

struct PicoInput {
    PicoTarget target;
    decima::dlss::Options profile;
    std::uint64_t revision;
    bool operator==(const PicoInput&) const = default;
};

class PicoInputs {
public:
    // Called on the game's pending apply. The game runs with no mod lock held.
    std::uint64_t Begin(const void* game, PicoTarget target) {
        const std::lock_guard lock(mutex_);
        Reset();
        if (input_.Prepare(game, target.app, decima::fsr::selection) != decima::dlss::NativeInput::Change::PicoQuality ||
            !decima::dlss::CanReplacePico(game, target.app)) return 0;
        original_ = target;
        return revision_;
    }

    void ReturnInput(const void* game, void* app) {
        const std::lock_guard lock(mutex_);
        Reset();
        input_.Restore(game, app);
    }

    bool Fits(const void* game, PicoTarget current, const std::array<std::int32_t, 4>& view, float scale) {
        const std::lock_guard lock(mutex_);
        if (!input_.changed()) return true;
        return current.chain && input_.Applied(game, current.app) && scale == 1.f && current.output[0] &&
               view == std::array<std::int32_t, 4>{0, 0, current.output[0], current.output[1]};
    }

    void Applied(const void* game, std::uint64_t id, PicoTarget target) {
        const std::lock_guard lock(mutex_);
        if (!id || id != revision_ || !original_ || confirmed_) return;
        if (*original_ != target || !target.chain || !target.output[0] || !target.output[1] ||
            !decima::dlss::CanReplacePico(game, target.app, decima::dlss::kPicoAa)) return Reset();
        confirmed_ = true;
    }

    // A native sample, new display request or session exit retires the old input.
    // A delayed cancellation must never invalidate a newer request.
    void Forget(const PicoInput* canceled = nullptr) {
        const std::lock_guard lock(mutex_);
        if (!canceled || canceled->revision == revision_) Reset();
    }

    std::optional<PicoInput> Sample(const void* game, PicoTarget current, std::uint64_t now) {
        const std::lock_guard lock(mutex_);
        return Current(game, current, now);
    }

    std::optional<decima::dlss::OptionChange> Borrow(const void* game, const PicoInput& sample,
                                                   PicoTarget current, std::uint64_t now) {
        const std::lock_guard lock(mutex_);
        if (Current(game, current, now) != sample) return {};
        auto change = decima::dlss::SwapOptions(game, decima::dlss::kDlss, sample.profile, sample.target.app);
        // A return from a screen can borrow the same targets with a fresh sample.
        if (change && sample.profile == decima::dlss::kPicoAa) ++revision_;
        return change;
    }

    // Other writers need not share this lock. Keep the loan for the normal, guarded
    // release even on failure. Never restore an individual field over a later edit.
    bool Confirm(const PicoInput& sample, const decima::dlss::OptionChange& loan, PicoTarget current) {
        const std::lock_guard lock(mutex_);
        const auto spent = sample.profile == decima::dlss::kPicoAa ? 1u : 0u;
        if (revision_ != sample.revision + spent) return false;
        if (sample.target == current && loan.app == current.app && loan.before == sample.profile &&
            decima::dlss::PicoHeld(loan)) return true;
        Reset();
        return false;
    }

private:
    void Reset() {
        ++revision_;
        original_.reset();
        ready_at_ = 0;
        confirmed_ = false;
    }

    std::optional<PicoInput> Current(const void* game, PicoTarget current, std::uint64_t now) {
        using decima::dlss::kPicoAa;
        if (original_) {
            if (!confirmed_) return {};
            if (*original_ == current && decima::dlss::CanReplacePico(game, current.app, kPicoAa)) {
                // Only the mismatch waits. Lead already requests fresh samples.
                if (!ready_at_) ready_at_ = now + 250;
                if (now < ready_at_) return {};
                return PicoInput{current, kPicoAa, revision_};
            }
            Reset();
        }
        if (!current.app || !current.chain || !current.output[0] || !current.output[1] ||
            !decima::dlss::CanReplacePico(game, current.app)) return {};
        return PicoInput{current, decima::dlss::kPico, revision_};
    }

    std::mutex mutex_;
    decima::dlss::NativeInput input_;
    std::optional<PicoTarget> original_;
    std::uint64_t revision_ = 0, ready_at_ = 0;
    bool confirmed_ = false;
};

}  // namespace ds2
