// Which calls of the game for a bullet's line are shots.
#include "ds2/round_count.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "round count: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    ds2::RoundCount plain;
    for (std::uint64_t at = 1000; at < 1100; at += 11)
        Check(plain.Fired(false, false, at) && plain.Fired(false, true, at), "each call of a gun without a scope is a shot, as it always was");

    ds2::RoundCount scope;
    for (std::uint64_t at = 1000; at < 3000; at += 16) Check(!scope.Fired(true, false, at), "a question in the scope is none");
    Check(scope.Fired(true, true, 3000), "the round that leaves is one");
    Check(!scope.Fired(true, true, 3000) && !scope.Fired(true, true, 3016), "and the questions beside it are the same one");
    Check(scope.Fired(true, true, 3600), "the next round is another");

    ds2::RoundsLeft left;
    Check(!left.Empty(7, {}, 40), "a magazine that nobody has read yet is not called empty");
    Check(!left.Empty(7, 2, 40) && !left.Empty(7, {}, 40) && !left.Empty(7, {}, 41), "two rounds, and one shot since");
    Check(left.Empty(7, {}, 42), "the second shot empties it, although it cannot be read");
    Check(!left.Empty(9, {}, 42), "another gun is another magazine");
    Check(left.Empty(7, 0, 42) && !left.Empty(7, 6, 42) && !left.Empty(7, {}, 47) && left.Empty(7, {}, 48), "what is read counts most");
}
