// The bench's list of running particle effects: quiet until asked, one effect out at a time, all back at the end.
#include "ds2/effect_list.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "effect list: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    const ds2::EffectId rain{0xAC, 0x40, 0xF7}, birds{0x01, 0x02};
    const auto name = ds2::EffectName(rain);
    Check(name == "ac40f700000000000000000000000000" && ds2::EffectOf(name) == rain, "a name says which effect it is, both ways");
    Check(!ds2::EffectOf("ac40") && !ds2::EffectOf("zz40f700000000000000000000000000"), "half a name and no number are refused");
    ds2::EffectList list;
    Check(!list.Listening(), "nobody listens until the bench asks");
    list.Command("start", 0);
    Check(list.Listening() && list.Runs(rain, 10) && list.Runs(birds, 20) && list.Runs(birds, 30), "listening takes nothing out");
    Check(list.Command("", 50).find("[[\"0102" + std::string(28, '0') + "\", 2, 20], [\"" + name + "\", 1, 40]]") != std::string::npos,
          "the most asked one first, with how often and how long ago");
    list.Command("off " + name, 0);
    Check(!list.Runs(rain, 60) && list.Runs(birds, 60), "one effect goes and the others stay");
    list.Command("on", 0);
    Check(list.Runs(rain, 70), "and comes back");
    list.Command("off all", 0);
    Check(!list.Runs(rain, 80) && !list.Runs(birds, 80), "all can go at once");
    Check(list.Command("off everything", 0).find("false") != std::string::npos && list.Command("of", 0).find("false") != std::string::npos,
          "a word it does not know changes nothing and is said");
    list.Command("stop", 0);
    Check(!list.Listening() && list.Runs(rain, 90), "the end gives everything back");
    std::puts("effect list: all passed");
}
