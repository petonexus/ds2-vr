#include "ds2/share_watch.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <optional>
#include <utility>

#include "core/json.h"

namespace ds2 {
namespace {

constexpr auto kEach = std::chrono::milliseconds(33);  // about a pair
constexpr double kStill = .4;                          // seconds without any work done: the card rests. Pieces of .2 have been seen
constexpr double kTurning = .2;                        // seconds until the pairs shown and the card's work are all of the new kind

// It took one refresh of the headset more than its own three.
bool Late(const ShareWatch::Pairs& pairs) { return pairs.turn > 0 && pairs.last > 1.3 * pairs.turn; }

}  // namespace

void ShareWatch::Start(Ports ports) {
    Stop();
    ups_ = downs_ = late_ = looks_ = blind_ = 0;
    thread_ = std::jthread([this, ports = std::move(ports)](std::stop_token stop) {
        std::mutex lock;
        std::condition_variable_any asleep;
        try {  // this thread is outside the host's guard: the game goes on at the share it has
            while (!stop.stop_requested()) {
                Look(ports);
                std::unique_lock wait(lock);
                asleep.wait_for(wait, stop, kEach, [] { return false; });
            }
        } catch (...) {
        }
    });
}

void ShareWatch::Stop() {
    thread_ = {};  // asks it to stop and joins it
    held_ = true;
    share_ = 0;
}

void ShareWatch::Meter(const Ports& ports, double now) {
    const double since = now - metered_at_;
    if (since < 1) return;
    const auto work = ports.work();
    busy_ = work && metered_ && *work >= *metered_ && since < 3 ? static_cast<float>(std::min(1., static_cast<double>(*work - *metered_) * 1e-7 / since)) : -1.f;
    metered_ = work;
    metered_at_ = now;
}

void ShareWatch::Look(const Ports& ports) {
    const double now = ports.now();
    Meter(ports, now);
    if (!ports.free()) {
        held_ = true;
        share_ = 0;
        return;
    }
    const auto pairs = ports.pairs();
    const bool began = std::exchange(held_, false);
    // Whole the first time, then as it was last: from the least it took 40 seconds and eight changes of size (MEASURED, 25 December).
    if (began) rule_.Begin(ports.most(), ports.least(), found_ > 0 ? found_ : 1.f), away_ = 0, worked_.reset(), turned_ = -1e9, alone_ = pairs.alone;
    rule_.Leaps(ports.leaps && ports.leaps());
    const float limited = rule_.share();
    rule_.Limit(ports.most(), ports.least());
    if (began || rule_.share() != limited) Give(ports, pairs.number, 0);
    if (pairs.drawn) {
        const double step = now - std::exchange(looked_, now);
        if (std::exchange(alone_, pairs.alone) != pairs.alone) turned_ = now, worked_.reset(), waited_ = false;
        if (!pairs.alone || now - turned_ < kTurning) {
            if (step < core::PairShare::kGap) away_ += step;
            return;
        }
    }
    const auto work = pairs.drawn ? ports.work() : std::nullopt;
    if (pairs.drawn && !work) ++blind_;
    const double since = now - moved_;
    // Windows counts a piece of work when it is done, so the count stands still during a long one and then goes on by all of it.
    if (work && worked_ && *work == *worked_ && since < kStill) {
        waited_ |= Late(pairs);
        return;
    }
    const auto before = std::exchange(worked_, work);
    const bool late = std::exchange(waited_, false) || Late(pairs);
    moved_ = now;
    if (!work || !before) fresh_ = true;
    else if (std::exchange(fresh_, false)) return;
    if (!work || !before || !(since > 0) || *work < *before) return;
    ++looks_;
    const auto part = static_cast<float>(static_cast<double>(*work - *before) * 1e-7 / since);
    late_ += late;
    work_ = part;
    const float had = rule_.share(), share = rule_.See(now - away_, part, late);
    if (share == had) return;
    ++(share > had ? ups_ : downs_);
    Give(ports, pairs.number, part);
}

void ShareWatch::Give(const Ports& ports, std::uint64_t pair, float work) {
    const float share = rule_.share();
    if (!ports.give(share)) return;
    share_ = found_ = share;
    if (ports.log) {
        char line[128];
        std::snprintf(line, sizeof line, "VR: one eye alone gets %.0f %% of a whole eye's pixels, the card works %.0f %% of the time", share * share * 100, work * 100);
        ports.log(line);
    }
    const std::lock_guard lock(lock_);
    changes_[count_++ % kChanges] = {pair, share, work};
}

std::string ShareWatch::Json() const {
    std::string rows = "[";
    {
        const std::lock_guard lock(lock_);
        for (auto i = count_ - std::min<std::uint64_t>(count_, kChanges); i < count_; ++i) {
            const auto& change = changes_[i % kChanges];
            if (rows.size() > 1) rows += ",";
            rows += core::Json().Add("pair", change.pair).Add("percent", change.share * 100)
                        .Add("card_percent", change.work * 100).Text();
        }
    }
    return core::Json().Add("found", share_ > 0).Add("percent", share_.load() * 100)
        .Add("card_percent", work_.load() * 100).Add("ups", ups_.load()).Add("downs", downs_.load())
        .Add("late", late_.load()).Add("looks", looks_.load()).Add("blind", blind_.load()).Raw("changes", rows + "]").Text();
}

}  // namespace ds2
