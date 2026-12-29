// The two motors of a gamepad, felt through the two controllers of a headset.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace core {

// Each from 0 to 1. XInput calls them the slow and the fast motor, but the game plays its vibration for the left and for
// the right side of the player on them: one foot shakes one, the other foot the other.
struct Motors {
    float left = 0, right = 0;
    bool operator==(const Motors&) const = default;
};

inline Motors Stronger(Motors a, Motors b) { return {std::max(a.left, b.left), std::max(a.right, b.right)}; }

// How strong a controller vibrates for a motor. A step asks for a thousandth of the motor, a menu that opens for a tenth and
// a crash for a quarter. The curve brings the faint ones up to where a hand feels them and keeps their order.
inline constexpr float kFeltCurve = 0.4f;
inline float Felt(float motor) {
    constexpr float kLeast = 0.02f;
    if (!(motor > 0)) return 0;
    const float amplitude = std::pow(std::min(motor, 1.0f), kFeltCurve);
    return amplitude < kLeast ? 0 : amplitude;
}

// The motor that a hand feels this strong, for a vibration of the mod's own beside the game's.
inline float MotorFor(float felt) { return felt > 0 ? std::pow(std::min(felt, 1.0f), 1 / kFeltCurve) : 0; }

// Keeps one hand vibrating for as long as somebody asks. Each pulse is short and is renewed before it ends, so whatever
// ends the asking, a fault included, ends the vibration too.
class VibrationKeeper {
public:
    static constexpr std::uint64_t kPulseMs = 100, kRenewMs = 50;
    enum class Step { None, Pulse, Stop };

    Step Next(std::uint64_t now, float wanted) {
        if (wanted <= 0) {
            const bool was = given_ > 0;
            given_ = 0;
            return was ? Step::Stop : Step::None;
        }
        constexpr float kChange = 0.05f;
        if (given_ > 0 && std::abs(wanted - given_) < kChange && now - at_ < kRenewMs) return Step::None;
        given_ = wanted;
        at_ = now;
        return Step::Pulse;
    }

private:
    float given_ = 0;
    std::uint64_t at_ = 0;
};

// What a tick is about, the least pressing first: news, a danger ahead, what the hand is doing, a blow or a fall. Of two for one
// hand the more pressing is felt, however strong the other is. Strength decides only between two of the same rank.
enum class TickRank : std::uint8_t { Message, Danger, Action, Blow };

// A short tick of the mod's own, that tells the player something without a look.
struct Tick {
    float amplitude = 0;  // as a controller takes it, 0 to 1
    std::uint64_t ms = 0;
    std::uint64_t again_ms = 0;  // time from the first onset to a second tap, or none
    float second_amplitude = 0;  // leave both zero to repeat the first tap
    std::uint64_t second_ms = 0;
    TickRank rank = TickRank::Action;
    unsigned taps = 2;  // with `again_ms`: how many in all, that far apart
    bool Any() const { return amplitude > 0 && ms > 0; }
    bool operator==(const Tick&) const = default;
};

// Of two ticks for one hand in the same frame, the one that is felt.
inline Tick StrongerTick(Tick a, Tick b) {
    if (!a.Any() || !b.Any()) return a.Any() ? a : b;
    if (a.rank != b.rank) return b.rank > a.rank ? b : a;
    return b.amplitude > a.amplitude ? b : a;
}

// What a hand does with a piece of cargo: firm when it takes one, softer when it puts one down, twice when it stows one
// on the back. The headset is where these are judged.
inline constexpr Tick kTaken{0.6f, 30}, kPutDown{0.3f, 25}, kStowed{0.45f, 25, 90};
inline constexpr Tick kStowBlocked{0.4f, 85}, kWouldStay{0.5f, 60};  // a piece held against the body: it stays there

// One hand: what the game asks, kept up in pulses, and the mod's ticks over it. A tick is never weaker than what the game
// asks at that moment, the game's pulses do not cut it short, and they come back the moment it is over. A tick of a lower rank
// than the one that is felt waits for its end, or is dropped: news that comes late says nothing any more.
class HandHaptics {
public:
    static constexpr std::uint64_t kWaitsMs = 400;
    static constexpr std::uint64_t kApartMs = 60;  // of quiet, or the one that waited would only make the other longer

    struct Step {
        enum class Kind { None, Pulse, Stop } kind = Kind::None;
        float amplitude = 0;
        std::uint64_t ms = 0;
        bool operator==(const Step&) const = default;
    };

    Step Next(std::uint64_t now, float wanted, Tick tick = {}) {
        using Kind = Step::Kind;
        const bool busy = again_ || now < ticking_until_ + kApartMs;
        if (now >= waits_until_) waiting_.reset();
        if (tick.Any() && busy && tick.rank < rank_) {
            if (!waiting_ || StrongerTick(*waiting_, tick) != *waiting_) {
                waiting_ = tick;
                waits_until_ = now + kWaitsMs;
            }
            tick = {};
        }
        if (!busy && waiting_ && !(tick.Any() && tick.rank > waiting_->rank))
            tick = StrongerTick(*std::exchange(waiting_, std::nullopt), tick);
        if (!tick.Any() && again_ && now >= again_at_) tick = *std::exchange(again_, std::nullopt);
        if (tick.Any()) {
            ticking_until_ = now + tick.ms;
            game_ = {};  // the tick took the place of the game's pulse
            if (again_ && again_->rank < tick.rank) again_.reset();  // it would read as a second tap of this one
            rank_ = tick.rank;
            if (tick.again_ms) {
                again_ = tick.second_amplitude > 0 && tick.second_ms ? Tick{tick.second_amplitude, tick.second_ms}
                                                                     : Tick{tick.amplitude, tick.ms};
                again_->rank = tick.rank;
                if (tick.taps > 2) {
                    again_->again_ms = tick.again_ms;
                    again_->taps = tick.taps - 1;
                }
                again_at_ = now + tick.again_ms;
            }
            return {Kind::Pulse, std::max(tick.amplitude, wanted), tick.ms};
        }
        if (now < ticking_until_) return {};
        switch (game_.Next(now, wanted)) {
        case VibrationKeeper::Step::Pulse: return {Kind::Pulse, wanted, VibrationKeeper::kPulseMs};
        case VibrationKeeper::Step::Stop: return {Kind::Stop};
        case VibrationKeeper::Step::None: break;
        }
        return {};
    }

    // Whether the hand may still be vibrating, which is then forgotten: for the end of a session.
    bool Silence(std::uint64_t now) {
        const bool busy = now < ticking_until_ || game_.Next(now, 0) == VibrationKeeper::Step::Stop;
        ticking_until_ = 0;
        game_ = {};
        again_.reset();
        waiting_.reset();
        return busy;
    }

private:
    VibrationKeeper game_;
    std::uint64_t ticking_until_ = 0;
    std::optional<Tick> again_;  // the second of a double tick, due at `again_at_`
    std::uint64_t again_at_ = 0;
    TickRank rank_ = TickRank::Message;  // of the last tick that was felt
    std::optional<Tick> waiting_;        // one of a lower rank, that is dropped at `waits_until_`
    std::uint64_t waits_until_ = 0;
};

// With the keyboard or the mouse as the device a player used last, the game sends its gamepad no vibration, so one touch of
// the mouse would leave both hands still. The game can lock a player to the gamepad. Once per frame of the game, for the
// player it updates, this says when to lock and when to let go. It lets go only of a lock it took.
class GamepadHold {
public:
    struct Step {
        int player;
        bool gamepad;  // lock to the gamepad, or let the player choose again
        bool operator==(const Step&) const = default;
    };

    std::optional<Step> Next(bool wanted, int player) {
        if (held_ && (!wanted || *held_ != player)) return Step{*std::exchange(held_, std::nullopt), false};
        if (!wanted || held_) return {};
        held_ = player;
        return Step{player, true};
    }

    // The player still locked, forgotten here: for when the game cannot be asked to let go.
    std::optional<int> Forget() { return std::exchange(held_, std::nullopt); }

private:
    std::optional<int> held_;
};

}  // namespace core
