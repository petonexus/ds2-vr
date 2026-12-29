// One piece of cargo that the player has just let go of, caught in the air by a hand that closes on it (issue 141). Only that piece, and
// only for two seconds, so a wrong guess can take nothing else. Everything here is in the space of the palms: metres, z up.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "core/throw_motion.h"

namespace core {

// A toss up is meant to come down into the hand again, so it keeps the hand's own speed. Any other throw has its factor, as before.
inline Vec3 TossFlight(Vec3 hand) {
    constexpr float kSteep = .85f;  // of the speed goes up: within 32 degrees of straight up
    return hand.z > 0 && hand.z >= kSteep * Length(hand) ? hand : CargoFlight::Of(hand);
}

class AirCatch {
public:
    static constexpr std::uint64_t kWindowMs = 2000;
    static constexpr float kReach = .15f;   // from the palm or the glove to the box. Wider would pull it into a hand that is not there.
    static constexpr float kAround = .7f;   // from the palm to its middle: a hand about to close there is meant for it
    static constexpr float kFlies = .5f;    // metres a second. A box at rest is taken as ever.
    static constexpr float kComes = .3f;    // and how fast it comes to a hand that may catch it
    static constexpr std::uint64_t kApexMs = 200;  // at the top of its way it hardly moves

    // The piece has left a hand. It replaces the one before.
    void LetGo(std::uint64_t now) {
        *this = {};
        left_ = now;
    }
    void Forget() { *this = {}; }
    bool Open(std::uint64_t now) const { return left_ && now >= *left_ && now - *left_ <= kWindowMs; }

    // One look at it in the air: its middle, and the palms that are seen. Several looks in one tick of the clock count once.
    void See(std::uint64_t now, Vec3 middle, const std::array<std::optional<Vec3>, 2>& palms) {
        // The clock counts in steps of 16 ms, so a speed is measured over three of them or more.
        constexpr std::uint64_t kBaseMs = 45, kLongestMs = 150;
        if (!Open(now) || (count_ && now <= looks_[last_].at)) return;
        Look look{now, middle, {}};
        for (std::size_t side = 0; side < palms.size(); ++side)
            if (palms[side]) look.away[side] = Length(middle - *palms[side]);
        speed_ = 0;
        for (std::size_t back = 0; back < count_; ++back) {
            const auto& before = looks_[(last_ + looks_.size() - back) % looks_.size()];
            if (now - before.at < kBaseMs) continue;
            if (now - before.at > kLongestMs) break;
            const float seconds = static_cast<float>(now - before.at) / 1000;
            speed_ = Length(middle - before.middle) / seconds;
            if (speed_ >= kFlies) {
                flew_ = now;
                for (std::size_t side = 0; side < palms.size(); ++side)
                    if (before.away[side] && look.away[side] && (*before.away[side] - *look.away[side]) / seconds >= kComes) comes_[side] = true;
            }
            break;
        }
        last_ = count_ ? (last_ + 1) % looks_.size() : 0;
        count_ = std::min(count_ + 1, looks_.size());
        looks_[last_] = look;
    }

    // It is in the air, by the last look.
    bool Flies(std::uint64_t now) const { return Open(now) && flew_ && now >= *flew_ && now - *flew_ <= kApexMs; }
    // It flies about this hand, which may be about to close on it and on nothing else.
    bool Around(std::size_t side, std::uint64_t now) const {
        return Flies(now) && looks_[last_].away[side] && *looks_[last_].away[side] <= kAround;
    }
    // A closing hand has it, `gap` metres from the box. It must have come to that hand: one that has just thrown it does not take it back.
    bool Meets(std::size_t side, float gap) const { return comes_[side] && speed_ >= kFlies && gap <= kReach; }
    bool comes(std::size_t side) const { return comes_[side]; }

private:
    struct Look {
        std::uint64_t at = 0;
        Vec3 middle{};
        std::array<std::optional<float>, 2> away{};  // of its middle from the palm
    };
    std::optional<std::uint64_t> left_, flew_;
    std::array<Look, 8> looks_{};
    std::size_t last_ = 0, count_ = 0;
    std::array<bool, 2> comes_{};
    float speed_ = 0;
};

}  // namespace core
