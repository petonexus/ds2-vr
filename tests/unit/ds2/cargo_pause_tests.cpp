#include "ds2/arm_sample_trial.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "cargo pause: %s\n", what);
    std::exit(1);
}

}  // namespace

int main() {
    const std::string head = "1 1010 0 0 0 0 0 0 1 ";
    const std::string hand = "0 0 0 0 0 0 1 0 0 0 ";
    const std::string packet = head + hand + hand;
    const auto left = ds2::ParseArmPacket(packet + "pause 1 swing lost 1000 0 0 2");
    Check(left && left->paused == 1 && left->grips[0] && left->grips[1] && left->swings[1],
          "the other hand may still perform a real release");
    for (const char* invalid : {"pause", "pause -1", "pause 0", "pause 4", "pause 1 0", "pause 1 pause 2",
                                "pause 3 swing lost 1000 0 0 2", "pause 1 swing 1000 0 0 2 lost"})
        Check(!ds2::ParseArmPacket(packet + invalid), "reject a bad pause or a swing from an unavailable hand");
    Check(!ds2::ParseArmPacket(head + hand + "lost pause 2"), "a lost pose already means the hand is unavailable");
    Check(ds2::ParseArmPacket(packet)->paused == 0, "legacy packets stay active");
    const auto unseen = ds2::ParseArmPacket(head + hand + "lost swing lost 1000 0 0 2");
    Check(unseen && !unseen->grips[1] && unseen->swings[1] && !ds2::ParseArmPacket(head + "lost " + hand + "swing 1000 0 0 2 lost"),
          "a grenade can leave the right hand just out of sight, and nothing leaves the left one");
}
