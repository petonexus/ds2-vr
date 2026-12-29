// Finds the share of its size at which the game draws the eye of a pair with one eye (core::PairShare, ds2/one_eye.h), on a thread that no
// frame waits for. A pair with both costs far more and keeps the player's share. A fast look around goes from the one kind to the other and
// back, so the seconds in which both are drawn do not pass for the rule.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "core/pair_share.h"
#include "ds2/card_clock.h"

namespace ds2 {

class ShareWatch {
public:
    // The pairs at one moment. `last` is from the camera before to the newest one, `turn` the time that a pair has, both in seconds.
    struct Pairs {
        bool drawn = false;  // the game draws pairs now, and nothing holds them up on purpose
        double last = 0, turn = 0;
        std::uint64_t number = 0;  // of the newest one
        bool alone = false;  // the game draws one eye of it
    };
    struct Ports {
        CardWork work;
        std::function<Pairs()> pairs;
        std::function<bool()> free;             // nobody holds the share at one value
        std::function<float()> least;           // what the player chose: it starts there and never goes below
        std::function<float()> most;            // what the form of the picture can use. As much as the least: nothing to find
        std::function<bool(float share)> give;  // false: somebody did just now
        std::function<double()> now;            // seconds
        std::function<void(const std::string&)> log;
        std::function<bool()> leaps = {};       // whether it goes up in one go. Without this: step by step
    };

    ~ShareWatch() { Stop(); }
    void Start(Ports ports);
    void Stop();
    // One look, as the thread takes them. For a test, without Start.
    void Look(const Ports& ports);
    std::string Json() const;
    float busy() const { return busy_; }  // the part of the last second in which the card worked, whatever is drawn. Below 0: not known

private:
    struct Change {
        std::uint64_t pair = 0;
        float share = 0, work = 0;
    };
    static constexpr std::size_t kChanges = 32;

    void Give(const Ports& ports, std::uint64_t pair, float work);

    void Meter(const Ports& ports, double now);

    std::optional<std::int64_t> metered_;
    double metered_at_ = -1e9;
    std::atomic<float> busy_ = -1;
    core::PairShare rule_;
    double away_ = 0;   // seconds that did not pass for it
    bool held_ = true;  // a choice held at the look before
    bool alone_ = false;                // the kind at the look before,
    double looked_ = 0, turned_ = -1e9; // when pairs were last seen, and when the kind changed
    std::optional<std::int64_t> worked_;  // the card's count when it last moved,
    double moved_ = 0;                    // and when that was
    bool waited_ = false;                 // a pair came late since then
    bool fresh_ = true;                   // the first count of a row: what comes next may be work from before it

    std::atomic<float> share_ = 0, work_ = 0;  // share 0: nobody looks after it
    float found_ = 0;  // the last one given, which stays while he chooses for himself or looks at another form
    std::atomic<std::uint64_t> ups_ = 0, downs_ = 0, late_ = 0, looks_ = 0, blind_ = 0;
    mutable std::mutex lock_;  // of the two below
    std::array<Change, kChanges> changes_{};
    std::uint64_t count_ = 0;
    std::jthread thread_;
};

}  // namespace ds2
