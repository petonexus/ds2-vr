// Two threads in one piece of work: one at a time, and nobody waits for ever.
#include "core/turns.h"

#include <cstdio>
#include <cstdlib>

namespace {

using namespace std::chrono_literals;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "turns: %s\n", why);
    std::exit(1);
}

// The game's fog pass in small: it leaves its numbers in one place and uses them a moment later.
void OneAtATime() {
    std::atomic_flag busy;
    std::atomic<int> numbers = 0, inside = 0, met = 0, wrong = 0, waited = 0;
    const auto fill = [&](int eye) {
        for (int i = 0; i < 400; ++i) {
            const core::Turn turn(busy, 10s);
            waited += turn.waited();
            if (inside.fetch_add(1)) ++met;
            numbers = eye;
            for (int n = 0; n < 20; ++n) std::this_thread::yield();
            if (numbers != eye) ++wrong;
            inside.fetch_sub(1);
        }
    };
    // On a busy PC one thread can be through before the other has begun, so they try until they have met.
    for (int round = 0; round < 200 && !waited; ++round) {
        std::thread right(fill, 1), left(fill, 2);
        right.join();
        left.join();
    }
    Check(!met && !wrong, "each eye uses the numbers it left there");
    Check(waited > 0, "and the two did meet in this test");
}

void Alone() {
    std::atomic_flag busy;
    for (int i = 0; i < 2; ++i) {
        const core::Turn turn(busy, 10s);
        Check(turn.mine() && !turn.waited(), "a turn that ended is free for the next");
    }
}

void NeverGivenBack() {
    std::atomic_flag busy;
    busy.test_and_set();  // a call that faulted
    {
        const core::Turn turn(busy, 1ms);
        Check(turn.waited() && !turn.mine(), "the wait ends");
    }
    Check(busy.test(), "and a turn that was not given is not given back");
}

}  // namespace

int main() {
    OneAtATime();
    Alone();
    NeverGivenBack();
}
