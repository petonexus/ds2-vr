// How long the headset's frame may take the game's word on the board's turbo, and how often it went on.
#include "ds2/board_turbo.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "turbo word: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    using namespace ds2;
    Check(!BoardTurbo(100), "nothing noted yet");
    constexpr std::uint64_t kAt = 5000;
    g_board_turbo = kAt << 2 | 3;
    for (const auto now : {kAt - 16, kAt, kAt + 200})
        Check(BoardTurbo(now) == core::BoostWord{true, true}, "a word of a moment ago, or of the game's thread while the frame was under way");
    std::atomic<double> knees = 1;
    Check(!KneeTurbo(kAt), "his knees hear nothing before the mod has started");
    g_knees = &knees;
    Check(KneeTurbo(kAt).has_value(), "then they do");
    knees = 0;
    Check(!KneeTurbo(kAt) && BoardTurbo(kAt), "and board.turbo 0 leaves the turbo to the stick");
    Check(!BoardTurbo(kAt + 201) && !BoardTurbo(kAt - 201), "an old one says nothing");
    NoteBoardTurbo(nullptr, nullptr, kAt + 16);
    Check(!BoardTurbo(kAt + 16) && !BoardTurbo(20), "nor does a reading that failed");
    Check((g_board_turbo & 1) && !g_turbos, "and the turbo that goes on over it is the same one");
    std::puts("turbo word: ok");
}
