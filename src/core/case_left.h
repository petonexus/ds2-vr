// The remaining life of the case, above the left watch for as long as the right hand holds the spray.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>

namespace core {

// What the can points at now: the case in his other hand, or with `load` the most worn one of all that he has on him.
struct SeenCase {
    std::uint64_t id = 0;  // the game's own for the piece, of a load its LoadWear::id
    std::optional<std::uint8_t> percent;
    bool load = false;
};

struct CaseLeft {
    std::uint8_t percent = 0;
    bool rises = false;  // it went up a moment ago
    bool load = false;
    bool unknown = false;  // a dash while the game has no readable case, distinct from 0%
    bool operator==(const CaseLeft&) const = default;
};

// The most worn case of a load. The number may also go up because that case is no longer on him, and that mends nothing: then the load
// counts as another one. While that case is there, another may well take its place, for the can mends them all.
class LoadWear {
public:
    struct Case {
        std::uint64_t id = 0;
        std::uint8_t percent = 0;
    };
    void Read(std::span<const Case> cases) {
        if (worst_ && std::ranges::find(cases, *worst_, &Case::id) == cases.end()) ++id_;
        const auto worst = std::ranges::min_element(cases, {}, &Case::percent);
        worst_.reset();
        percent_.reset();
        if (worst != cases.end()) worst_ = worst->id, percent_ = worst->percent;
    }
    void Forget() { Read({}); }
    std::uint64_t id() const { return id_; }
    std::optional<std::uint8_t> percent() const { return percent_; }

private:
    std::uint64_t id_ = 0;
    std::optional<std::uint64_t> worst_;
    std::optional<std::uint8_t> percent_;
};

class CaseWatch {
public:
    static constexpr std::uint64_t kStaysMs = 1500;  // the last number, once the can points elsewhere or the hand is lost
    static constexpr std::uint64_t kRisesMs = 1500;  // whole percents, read four times a second

    // A lost reading can keep the last value briefly. Putting away the can ends the display on that very frame.
    std::optional<CaseLeft> WithSpray(std::uint64_t now, bool held, const std::optional<SeenCase>& seen) {
        if (!held) {
            *this = {};
            return {};
        }
        return Follow(now, seen).value_or(CaseLeft{0, false, true, true});
    }

    // Once per frame.
    std::optional<CaseLeft> Follow(std::uint64_t now, const std::optional<SeenCase>& seen) {
        if (now < at_ || now - at_ > kStaysMs) *this = {};
        if (seen && seen->percent) {
            const bool same = last_ && last_->id == seen->id && last_->load == seen->load;
            if (!same || *seen->percent < *last_->percent) rose_.reset();
            else if (*seen->percent > *last_->percent) rose_ = now;
            last_ = seen;
            at_ = now;
        }
        if (!last_) return {};
        return CaseLeft{*last_->percent, rose_ && now - *rose_ <= kRisesMs, last_->load};
    }

private:
    std::optional<SeenCase> last_;  // always with a number
    std::optional<std::uint64_t> rose_;
    std::uint64_t at_ = 0;
};

}  // namespace core
