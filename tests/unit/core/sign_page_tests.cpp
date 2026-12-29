// The game's signs on the wheel (#184): eight to a page, the last used first, and the calls for help on a view of their own.
#include "core/sign_page.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <vector>

namespace {

using namespace core;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "sign page: %s\n", why);
    std::exit(1);
}

SignList Game() {
    SignList signs;
    const auto add = [&](std::uint8_t type, SignGroup group, SignRefusal refusal = SignRefusal::None) {
        signs.rows[signs.count++] = {type, group, refusal, {}};
    };
    for (std::uint8_t i = 0; i < 11; ++i) add(i, SignGroup::Symbols);
    for (std::uint8_t i = 28; i < 32; ++i) add(i, SignGroup::Help);
    for (std::uint8_t i = 41; i < 44; ++i) add(i, SignGroup::Fun, i == 42 ? SignRefusal::TooClose : SignRefusal::None);
    return signs;
}

std::vector<unsigned> Types(const GearList& page) {
    std::vector<unsigned> types;
    for (unsigned i = 0; i < page.count; ++i) types.push_back(*SignOfSlot(page.rows[i].slot));
    return types;
}

}  // namespace

int main() {
    for (unsigned type = 0; type <= Sign::kLast; ++type) {
        const auto slot = SlotOfSign(static_cast<std::uint8_t>(type));
        Check(slot && slot < kCanteenSlot && SignOfSlot(slot) == type && ActionOf(slot) == WheelAction::None, "a slot of its own, and no other's");
    }
    Check(!SignOfSlot(0) && !SignOfSlot(kCanteenSlot) && !SignOfSlot(SlotOf(WheelAction::Sign)), "no other slot is a sign");

    LatestSigns latest;
    for (const std::uint8_t type : std::vector<std::uint8_t>{3, 43, 9, 3, 29}) latest.Used(type);
    Check(std::ranges::equal(latest.all(), std::vector<std::uint8_t>{29, 3, 9, 43}), "the newest comes first, and each is there once");
    const auto signs = Game();
    const auto first = ListSigns(signs, latest, SignGroup::Latest, 0);
    Check(first.tab == GearTab::Signs && first.count == GearList::kMax && first.more, "eight on the first page, and more behind it");
    Check(Types(first) == std::vector<unsigned>{3, 9, 43, 0, 1, 2, 4, 5}, "the last used, then the others as the game has them");
    const auto second = ListSigns(signs, latest, SignGroup::Latest, 1);
    Check(second.count == 6 && !second.more && second.page == 1, "the rest on the second page");
    std::set<unsigned> all;
    for (const auto& page : {first, second}) for (const auto type : Types(page)) all.insert(type);
    Check(all.size() == 14 && !all.contains(28) && !all.contains(29), "each once, and never a call for help, not even one that he used last");
    Check(!ListSigns(signs, latest, SignGroup::Latest, 2).count, "no third page");

    std::vector<SignGroup> views;
    auto view = SignGroup::Latest;
    do views.push_back(view), view = ListSigns(signs, latest, view, 0).next_group;
    while (view != SignGroup::Latest && views.size() < 10);
    Check(views == std::vector{SignGroup::Latest, SignGroup::Symbols, SignGroup::Fun, SignGroup::Help}, "A skips a kind that has none, the calls for help come last");
    const auto help = ListSigns(signs, latest, SignGroup::Help, 0);
    Check(Types(help) == std::vector<unsigned>{28, 29, 30, 31}, "they are all there");
    const auto fun = ListSigns(signs, latest, SignGroup::Fun, 0);
    Check(!fun.rows[0].empty && fun.rows[1].empty && fun.rows[1].refusal == SignRefusal::TooClose, "a refused one cannot be chosen, and says why");
    Check(fun.rows[0].kind == Gear::Sign && !fun.rows[0].equipped && !fun.rows[0].takes, "it is no item");

    for (unsigned i = 0; i < 200; ++i) latest.Used(static_cast<std::uint8_t>(i % 90));
    Check(latest.all().size() == LatestSigns::kMost && latest.all()[0] == 199 % 90, "it forgets the oldest");
    latest.Used(200);
    Check(latest.all()[0] == 199 % 90, "and takes no number that the game does not have");
    Check(ListSigns({}, latest, SignGroup::Latest, 0).tab.has_value() && !ListSigns({}, latest, SignGroup::Latest, 0).count, "without a sign the view is there and empty");
    std::puts("sign_page: ok");
}
