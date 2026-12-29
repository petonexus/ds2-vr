// One throw of a piece of cargo, from the hand that opens in a swing until the piece has struck somebody or come down, told in one
// line for the log. The game follows such a piece itself and looks for somebody at every step of its flight.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

namespace core {

class ThrownCargo {
public:
    static constexpr std::uint64_t kGoesMs = 500;    // from the open hand until the game lets the piece go
    static constexpr std::uint64_t kFliesMs = 6000;  // a longer flight is told as far as it went
    static constexpr std::uint64_t kUnseenMs = 1000; // without a step of the physics somebody has it, or it is gone
    static constexpr std::uint64_t kRestsMs = 300;   // one that strikes nobody lies when it has not moved for as long
    enum class Kind { Strikes, Off, Unknown };       // whether the game was asked to let it strike, and why not

    // The piece at one step of the game's physics.
    struct Sight {
        std::array<double, 3> at{};
        bool strikes = false, hit = false;  // the game still looks for somebody, and it has found him
        std::optional<float> gap{};         // to the nearest enemy, where the game says there is one
    };

    // Each returns a line when a throw is over by it.
    std::optional<std::string> Open(std::uint64_t now, std::size_t side, float speed) {
        auto line = End("another throw came");
        *this = {};
        opened_ = now, side_ = side, speed_ = speed;
        return line;
    }
    void Gone(std::uint64_t now, std::uint64_t id, Kind kind) {
        if (!opened_) return;
        gone_ = now, id_ = id, kind_ = kind;
    }
    std::optional<std::string> See(std::uint64_t now, const Sight& sight) {
        if (!gone_) return {};
        if (!from_) from_ = moved_at_ = sight.at, moved_ = now;
        last_ = sight.at, seen_ = now;
        if (sight.gap && (!gap_ || *sight.gap < *gap_)) gap_ = sight.gap;
        if (Far(sight.at, *moved_at_) > .02) moved_at_ = sight.at, moved_ = now;
        const bool struck = strikes_;
        strikes_ |= sight.strikes;
        if (sight.hit && strikes_) return End("struck somebody");
        if (struck && !sight.strikes) return End("struck nobody and came down");
        if (!strikes_ && now - moved_ >= kRestsMs) return End("came down");
        return {};
    }
    std::optional<std::string> Over(std::uint64_t now) {
        if (opened_ && !gone_ && now - opened_ > kGoesMs) return End("the game kept the piece");
        // The physics may have seen it later than the moment of this call.
        if (const auto last = std::max(seen_, gone_); gone_ && now > last && now - last > kUnseenMs) return End("somebody took it in flight");
        if (gone_ && now > gone_ && now - gone_ > kFliesMs) return End("lost from sight");
        return {};
    }
    std::optional<std::uint64_t> flies() const { return gone_ ? std::optional(id_) : std::nullopt; }

private:
    static double Far(const std::array<double, 3>& a, const std::array<double, 3>& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
    std::optional<std::string> End(const char* how) {
        if (!opened_) return {};
        char text[256];
        int size = std::snprintf(text, sizeof text, "throw: the %s hand threw a piece at %.1f m/s: %s", side_ ? "right" : "left", speed_, how);
        const auto add = [&](const char* format, auto... values) {
            if (size > 0 && size < static_cast<int>(sizeof text)) size += std::snprintf(text + size, sizeof text - size, format, values...);
        };
        if (from_) add(", after %llu ms and %.1f m", static_cast<unsigned long long>(seen_ - gone_), Far(last_, *from_));
        if (gap_) add(", at its nearest %.1f m from an enemy", *gap_);
        if (gone_ && !strikes_)
            add("%s", kind_ == Kind::Off ? "; it could strike nobody, by the switch"
                    : kind_ == Kind::Unknown ? "; it could strike nobody, the game's blow is not as this build has it"
                                             : "; the game did not take it for a blow");
        *this = {};
        return std::string(text);
    }

    std::uint64_t opened_ = 0, gone_ = 0, seen_ = 0, moved_ = 0, id_ = 0;
    std::size_t side_ = 0;
    float speed_ = 0;
    Kind kind_ = Kind::Unknown;
    bool strikes_ = false;
    std::optional<std::array<double, 3>> from_, moved_at_;
    std::array<double, 3> last_{};
    std::optional<float> gap_;
};

}  // namespace core
