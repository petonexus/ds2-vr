// When the mod goes on making frames of its own after an error, and when it gives them up (ds2/own_trial.h).
#include "ds2/own_trial.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: own trial: %s\n", why);
    std::exit(1);
}

// One session after the other, on one clock: it shows pictures for `menu` and then `world` milliseconds, and an error ends it.
struct Player {
    ds2::OwnFramesTrial trial;
    std::uint64_t now = 1'000'000;
    bool Session(std::uint64_t menu, std::uint64_t world) {
        trial.Open();
        now += 3000;
        for (const auto end = now + menu; now < end; now += 11) trial.Shown(false, now);
        for (const auto end = now + world; now < end; now += 11) trial.Shown(now % 3 != 0, now);
        return trial.Again(now);
    }
};

}  // namespace

int main() {
    Player his;
    Check(his.Session(2000, 600'000), "an error of the headset after ten minutes does not take the frames away");
    Check(his.Session(0, 7000) && his.Session(0, 7000) && his.Session(0, 7000), "nor do several, each after some seconds of pictures");
    Check(his.Session(600'000, 0), "nor one in a long menu, where no picture is made");
    Check(his.Session(0, 1000), "one error soon after the start is tried again");
    Check(!his.Session(0, 1000), "the second in a row gives them up");

    Player never;
    Check(never.Session(0, 0) && !never.Session(0, 0), "also when no picture ever came");
    Player after_menu;
    Check(after_menu.Session(60'000, 200) && !after_menu.Session(60'000, 200), "a menu does not prove them: the world's first pictures fail twice");
    Player mended;
    Check(mended.Session(0, 1000) && mended.Session(0, 6000) && mended.Session(0, 1000), "seconds that work begin the count anew");
    Player resized;
    Check(resized.Session(0, 1000), "an early error");
    resized.trial.Open();  // another size of the picture: an opening without an error
    resized.trial.Shown(true, resized.now);
    Check(!resized.trial.Again(resized.now + 100), "an opening for another size neither counts nor forgives");
    return 0;
}
