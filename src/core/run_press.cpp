#include "core/run_press.h"

namespace core {

RunPress::Out RunPress::Begin(Doing what, std::uint64_t now) {
    doing_ = what;
    since_ = now;
    return {.press = what != Doing::Resting, .still = what == Doing::Resting};
}

RunPress::Out RunPress::Let(std::uint64_t now, std::uint64_t wait) {
    doing_ = Doing::Nothing;
    next_ = now + wait;
    return {};
}

RunPress::Out RunPress::Follow(std::uint64_t now, bool arms, bool pushed, bool click, const std::optional<RunWord>& game) {
    if (now < last_) *this = {};
    last_ = now;
    if (click && !clicked_) {
        theirs_ = true;
        ours_ = false;
        let_go_.reset();
        Let(now, kAnswerMs);
    }
    clicked_ = click;
    if (!arms && !click) theirs_ = false;
    if (!game) return doing_ == Doing::Nothing ? Out{} : Let(now, kAnswerMs);

    const bool wanted = arms && pushed && !theirs_, running = game->running;
    if (running != running_) next_ = now;  // it has answered
    running_ = running;
    const auto passed = now - since_;
    switch (doing_) {
    case Doing::Beginning:
        if (holds_ ? wanted : passed < kLeastMs || (wanted && !running && passed < kMostMs)) return {.press = true};
        if (running && !holds_) let_go_ = now;
        return Let(now, running || holds_ ? kAnswerMs : kAgainMs);
    case Doing::Ending:
        if (passed < kLeastMs || (running && passed < kMostMs)) return {.press = true};
        return Let(now, running ? kAnswerMs : 0);
    case Doing::Resting:
        if (running && passed < kStillMs) return {.still = true};
        return Let(now, running ? kAnswerMs : 0);
    case Doing::Nothing: break;
    }

    if (let_go_ && now - *let_go_ >= kDropMs) let_go_.reset(), drops_ = 0;
    if (let_go_ && wanted && !running) {
        let_go_.reset();
        holds_ = ++drops_ >= kDrops;
    }
    if (wanted) {
        ends_ = 0;
        if (running || now < next_) return {};
        ours_ = true;
        return Begin(Doing::Beginning, now);
    }
    if (!running) {
        ends_ = 0;
        ours_ = ours_ && now < next_;  // the run may still be on its way
        return {};
    }
    // Without the button a run of the second kind ends by itself, and with the stick at rest every run does.
    if (!ours_ || !pushed || ((ends_ || holds_) && now < next_)) return {};
    if (++ends_ > kEnds) {
        ours_ = false;
        return {};
    }
    holds_ = false;  // it goes on without the button
    drops_ = 0;
    return Begin(game->boosts || ends_ == kEnds ? Doing::Resting : Doing::Ending, now);
}

}  // namespace core
