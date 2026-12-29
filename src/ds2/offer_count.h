// How often and for how long the game offered each of its inputs, for `vr status`. The runner writes that down all through a headset
// session, so his own play says which prompts there are and how they want their button. It is also what a low hand may collect now.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "decima/ride_offer.h"

namespace ds2 {

// The XR thread alone writes, any thread reads.
class OfferCount {
public:
    // No more looks than the guide for X takes (RideHint). The game rewrites its records, so a look at a standing offer misses now
    // and then: one that is back within `kGapMs` is the same.
    static constexpr std::uint64_t kLookMs = 40, kGapMs = 240;

    // Once a frame. `player` is null where the pad is not his, as in a menu.
    template <class Read>
    void Follow(const void* player, std::uint64_t now, Read read) {
        if (!player) collects_ = false;
        if (!player || now - looked_ < kLookMs) return;
        looked_ = now;
        const std::optional<decima::MechanicsOffers> offers = read(player);
        collects_ = offers && decima::OnlyCollects(*offers);
        ++looks_;
        missed_ += !offers || !offers->whole;
        for (std::size_t i = 0; offers && i < rows_.size(); ++i) {
            const auto& offer = offers->selected[i];
            if (!offer) continue;
            auto& row = rows_[i];
            auto& last = last_[i];
            const auto passed = now - last.at;
            const bool same = last.at && passed <= kGapMs;
            row.times += !same;
            row.tickets += !same || offer->ticket != last.ticket;
            if (same) {
                row.ms += passed;
                if (offer->tap) row.tap_ms += passed;
                if (offer->hold) row.hold_ms += passed;
                if (offer->disabled) row.refused_ms += passed;
            }
            last = {now, offer->ticket};
        }
    }
    bool collects() const { return collects_; }

    void Reset() noexcept {
        looks_ = missed_ = 0;
        for (auto& row : rows_) row.times = row.tickets = row.ms = row.tap_ms = row.hold_ms = row.refused_ms = 0;
        last_ = {};
    }
    // Only what was offered at least once: function, button, times, tickets, ms, of these as a tap, as a hold and refused.
    std::string Json() const {
        std::string rows;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const auto& row = rows_[i];
            if (!row.times.load()) continue;
            const auto& input = decima::kInputFunctions[i];
            rows += (rows.empty() ? "[" : ", [") + std::to_string(input.function) + ", " + std::to_string(input.button);
            for (const auto* number : {&row.times, &row.tickets, &row.ms, &row.tap_ms, &row.hold_ms, &row.refused_ms})
                rows += ", " + std::to_string(number->load());
            rows += "]";
        }
        return "{\"looks\": " + std::to_string(looks_.load()) + ", \"missed\": " + std::to_string(missed_.load()) + ", \"rows\": [" + rows + "]}";
    }

private:
    struct Row {
        std::atomic<std::uint64_t> times = 0, tickets = 0, ms = 0, tap_ms = 0, hold_ms = 0, refused_ms = 0;
    };
    struct Last {
        std::uint64_t at = 0;
        unsigned ticket = 0;
    };
    std::array<Row, decima::kInputFunctions.size()> rows_;
    std::array<Last, decima::kInputFunctions.size()> last_{};
    std::atomic<std::uint64_t> looks_ = 0, missed_ = 0;
    std::uint64_t looked_ = 0;
    bool collects_ = false;
};

}  // namespace ds2
