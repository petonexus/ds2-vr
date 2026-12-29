// Whether other programs keep the card busy: the rule, the reading behind it, and a trial's stand-ins.
#include "ds2/card_crowd.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using namespace ds2;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "card crowd: %s\n", why);
    std::exit(1);
}

void TheRule() {
    CrowdRule rule;
    for (int i = 0; i < 100; ++i) Check(!rule.See(.24f, true), "the most that others drew in 24 minutes of his test is no crowd");
    Check(!rule.See(.67f, true) && !rule.See(.67f, true) && !rule.See(.1f, true), "nor are two seconds of it");
    Check(!rule.See(.48f, true) && !rule.See(.48f, true) && rule.See(.48f, true), "three in a row are, at the least of his slow seconds");
    Check(rule.See({}, true) && rule.See(.35f, true) && rule.See(.35f, true) && rule.See(.35f, true), "it goes on while nobody knows, and until it is well below");
    Check(rule.See(.1f, true) && rule.See(.5f, true) && rule.See(.1f, true) && !rule.See(.1f, true), "two calm seconds in a row end it");
    for (int i = 0; i < 100; ++i) Check(!rule.See(.9f, false), "without pairs the card may be anybody's");
    for (int i = 0; i < 3; ++i) rule.See(.9f, true);
    Check(rule.See(.9f, false) && !rule.See(.9f, false), "and a crowd ends with the pairs");
}

void TheReader() {
    std::array<std::optional<std::int64_t>, 3> ran{1000, 500, 0};  // 100 ns
    double at = 10;
    CardPartsReader reader({[&] { return ran[0]; }, [&] { return ran[1]; }, [&] { return ran[2]; }}, [&] { return at; });
    Check(!reader.Read(), "one look has no part of a time");
    ran = {ran[0].value() + 8'900'000, ran[1].value() + 2'200'000, ran[2].value() + 3'000'000}, at += 1;
    const auto parts = reader.Read();
    Check(parts && std::abs(parts->all - .89f) < .001f && std::abs(parts->game - .22f) < .001f && std::abs(parts->paging - .3f) < .001f && std::abs(parts->others() - .67f) < .001f, "the parts of a second");
    Check(CardParts{.2f, .3f, 0}.others() == 0, "never less than none");
    ran[1].reset(), at += 1;
    Check(!reader.Read(), "a reading that failed is no zero");
    ran[1] = 9'000'000, at += 1;
    Check(!reader.Read(), "nor is the one after it, which has none before it");
    at += 1;
    Check(reader.Read().has_value(), "then it goes on");
    at += 5;
    Check(!reader.Read(), "after a stop of 5 s nothing is said of the last second");
}

std::atomic<double> g_grant = 0, g_others = 0;
void StandIns() {
    Check(GrantOf(14000) == 14000 && OthersOf(.1f) == .1f, "without a host the card is as it is");
    live::Host host{};
    host.value = [](const char* name, double initial) -> const std::atomic<double>* {
        Check(initial == 0, "an opening begins without a stand-in");
        return !std::strcmp(name, "card.grant") ? &g_grant : !std::strcmp(name, "card.others") ? &g_others : nullptr;
    };
    HearCard(&host);
    Check(GrantOf(14000) == 14000 && OthersOf(.1f) == .1f, "0 is what is so");
    g_grant = 11000, g_others = 67;
    Check(GrantOf(14000) == 11000 && GrantOf(9000) == 9000, "a smaller card, never a larger one");
    Check(std::abs(OthersOf(.1f) - .67f) < .001f, "and others that draw");
    HearCard(nullptr);
    Check(GrantOf(14000) == 14000 && OthersOf(.1f) == .1f, "they go with the mod");
}

}  // namespace

int main() {
    TheRule();
    TheReader();
    StandIns();
    std::puts("card crowd: ok");
}
