#include "decima/menu.h"
#include "decima/splash.h"

#include <array>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

int main() {
    const auto check = [](bool ok, const char* why) {
        if (ok) return;
        std::fprintf(stderr, "menu: %s\n", why);
        std::exit(1);
    };
    // The confirmation stores one and the game loop compares the same byte with zero.
    std::array<std::uint8_t, 96> sites{};
    const auto place = [&](unsigned at, std::int32_t offset) {
        std::memcpy(sites.data() + at, &offset, sizeof offset);
    };
    place(14, 80 - 19);
    place(34, 80 - 39);
    const decima::ExitNotice normal(sites.data(), sites.data() + 32);
    const decima::ExitNotice missing(nullptr, sites.data() + 32);
    check(!normal.Posted(), "the menu may keep running before confirmation");
    sites[80] = 1;
    const decima::ExitNotice stale(sites.data(), sites.data() + 32);
    check(normal.Posted() && !missing.Posted() && !stale.Posted() && sites[80] == 1, "only a new, confirmed application exit");
    sites[80] = 2;
    check(!normal.Posted(), "unknown exit flag");
    sites[80] = 0;
    place(34, 81 - 39);
    const decima::ExitNotice disagree(sites.data(), sites.data() + 32);
    const decima::ExitNotice invalid(reinterpret_cast<const void*>(UINTPTR_MAX - 2), sites.data() + 32);
    sites[80] = sites[81] = 1;
    check(!disagree.Posted() && !invalid.Posted(), "independent locations can never stop the session");
    using decima::MenuTransitions;
    MenuTransitions page{};
    page.mode = 1;
    const auto list = [&](std::initializer_list<std::uint8_t> pages) {
        page.count = 0;
        for (const auto id : pages) page.stack[page.count++].id = id;
        return page.DirectionalList();
    };
    check(!list({37}) && !list({37, 39}), "the main menu and New Game confirmation keep the native stick");
    check(list({37, 33}) && list({19}) && list({2, 16, 28, 19}) &&
          list({2, 16, 28, 19, 18}) && list({2, 16, 28, 19, 33}), "known lists take directions");
    check(!list({2, 16, 28}) && page.TerminalMap(), "the map must keep analog pan");
    check(list({4}) && !page.TerminalMap(), "the delivery counter takes directions without a hand at the ear");
    check(list({23}) && !page.TerminalMap(), "final preparations take directions with both hands down");
    // Run S082: counter03 is a list with a preview, counter04 is a map with a cursor.
    check(list({2, 6}) && !page.TerminalMap(), "order selection takes directions even with a map beside the list");
    check(!list({2, 6, 8}) && !page.TerminalMap() && !list({23, 8}), "route planning pans without the ring menu");
    check(list({10}) && list({4, 10}) && list({4, 5}) && list({2, 4}) && list({2, 23}) && list({23, 5}),
          "the counter, cargo and preparations keep directions in their submenus");
    for (const std::uint8_t entry : std::array<std::uint8_t, 9>{19, 26, 25, 52, 32, 41, 5, 29, 6})
        check(list({2, 16, 28, entry}) && list({2, 16, 28, entry, 27, 33}), "every ring entry and its children");
    check(list({2, 16, 28, 6, 8, 5}) && !list({2, 16, 28, 6, 8}),
          "a list above a route map takes its directions back");
    check(list({2, 16, 28, 5}), "the confirmed cargo management list takes directions");
    check(list({5}) && list({5, 18}) && !list({16, 5}), "also where a held Y opened it from the world (issue 55)");
    check(list({17}) && list({17, 18}) && list({19, 18}),
          "the game-over menu and verified save lists accept directions away from the terminal");
    check(!list({18}) && !list({17, 19}) && !list({17, 33}) && !list({19, 33}) && !list({37, 18}) &&
          !list({17, 18, 5}) && !list({9, 6}) && !list({9, 10}), "no fallback by last page alone");
    page.opening = 1;
    check(!list({4}) && !list({23}) && !list({17}) && !list({17, 18}) && !list({19, 18}), "navigation waits for the new page to settle");
    page.opening = 0;
    check(!list({}) && !list({12}) && !list({2}) && !list({2, 16}) && !list({9, 16, 28, 5}) &&
          !list({9, 16, 28, 19}) && !list({8, 33}), "loading and unknown stacks keep the original stick");
    page.closing = 1;
    check(!list({4}) && !list({23}) && !list({37}) && !list({2, 16, 28, 5}), "a closing page cannot take the stick");
    page.closing = 0;
    page.queued = 1;
    check(!list({2, 6}) && !list({10}) && !list({2, 16, 28, 25, 27}), "queued pages cannot navigate");
    page.queued = 0;
    page.mode = 0;
    check(!list({4}) && !list({23}) && !list({19}) && !list({17}) && !list({17, 18}) && !list({19, 18}) && !list({2, 6}),
          "a stale stack outside menu mode cannot take the stick");
    using decima::GameStates;
    check(GameStates{}.Playing() && GameStates{1ull << 33, 1ull << 4}.Playing(), "night and the like do not take the picture away");
    for (const int state : {6, 19, 20, 24}) check(!GameStates{1ull << state, 0}.Playing(), "a cutscene, a movie and a loading screen do");
    check(!GameStates{0, 1ull << 13}.Playing(), "so does the photo mode, in the second word");
    check(GameStates{0, 1ull << 13}.PhotoMode() && !GameStates{1ull << 13, ~(1ull << 13)}.PhotoMode(), "which is one bit of it, and no other");
    check(!decima::ReadGameStates(), "outside the game there are no states");
    // The words that session S026 logged: 45 s of first person in the ship (23:26:43 to 23:27:29), what came before
    // it and the first moment outside after it, and the others of that session in the world.
    check(!GameStates{0x4200000008, 0}.Playing(), "the ship stays on the flat screen while the body gets up and walks");
    check(GameStates{0x4200000008, 0}.Playing(true), "and the player looks around at each of its places, once they are let through");
    for (const int state : {6, 19, 20, 24, 51})
        check(!GameStates{0x4200000008 | 1ull << state, 0}.Playing(true), "but not in a scene that plays there");
    check(!GameStates{0x4200000008, 1ull << 13}.Playing(true), "nor in its photo mode");
    check(GameStates{0x4200000008, 0}.InRoom() && !GameStates{0xA00000000ull, 0}.InRoom(), "the room is known by its own state");
    check(!GameStates{1ull << 3, 0}.Playing(), "by the state that the room raises when it starts and drops when it ends");
    check(GameStates{1ull << 38, 0}.Playing(), "and not by the one that a script sets, which could be up elsewhere");
    for (const std::uint64_t outside : {0xA00000000ull, 0x800000000ull, 0x1000000800000000ull, 0x1800000A00000000ull})
        check(GameStates{outside, 0}.Playing(), "and outside the first person comes back");
    // Three deaths of the headset sessions, word by word. In S016 the first person came back at the fourth, over the
    // game's black screen, and the player never returned to the body.
    for (const std::uint64_t death : {0x1800020000000000ull, 0x1800000000000440ull, 0x400020200000440ull, 0x400ull, 0x200020200044400ull})
        check(!GameStates{death, 0}.Playing(), "a dead player and the whole way back to the body belong to the game");
    check(!GameStates{0x1800040000000000ull, 0}.Playing() && !GameStates{1ull << 15, 0}.Playing(), "so do a faint (S083) and what follows it, which waits the same way");
    check(GameStates{0x1800000000000000ull, 0}.Playing(), "the fight that he died in does not, alone");
    constexpr std::uint64_t kBack = 1ull << 10;
    check(GameStates{kBack, 0}.OnTheWayBack() && GameStates{kBack | 1ull << 33, 0}.OnTheWayBack(), "out of his body he looks around by himself");
    for (const int state : {6, 15, 20, 41, 42}) check(!GameStates{kBack | 1ull << state, 0}.OnTheWayBack(), "but not in a scene of it, nor while he is still down");
    check(GameStates{1ull << 15 | 1ull << 42, 0}.Faints() && !GameStates{1ull << 42, 0}.Faints(), "the dark of a faint begins once the fade is over");
    check(!GameStates{1ull << 15 | 1ull << 6, 0}.Faints(), "and a scene in it has the picture");
    check(!GameStates{kBack, 1ull << 13}.OnTheWayBack() && !GameStates{}.OnTheWayBack(), "nor in the photo mode, nor in his body");
    decima::LetRoom(true);
    const auto room = decima::ReadInRoom(nullptr, nullptr);
    check(!room.there && !room.free, "another program has no such room, also when it is let through");
    for (const int state : {6, 20}) {
        const GameStates scene{1ull << state | 1ull << 33, 0};
        check(scene.Acts() && scene.OnlyActs(), "a scene that the game draws as it goes");
        for (const int other : {3, 10, 12, 13, 14, 19, 24, 41}) check(!GameStates{scene.low | 1ull << other, 0}.OnlyActs(), "but not with a film, a loading screen, the player's room or a death over it");
        check(!GameStates{scene.low, 1ull << (74 - 64)}.OnlyActs() && !GameStates{scene.low, 1ull << 13}.OnlyActs(), "nor with a terminal or the photo mode");
    }
    check(!GameStates{}.OnlyActs() && !GameStates{1ull << 19, 0}.OnlyActs() && !GameStates{1ull << 22, 0}.OnlyActs(), "nor a film alone, nor a state in which he goes on playing");
    using decima::SceneFront;
    const GameStates film{0x800C0, 2};
    check(film.Front(true) == SceneFront::Film && GameStates{1ull << 19, 0}.Front(true) == SceneFront::Film,
          "a film can stand alone or have a real-time scene underneath");
    check(film.Front(false) == SceneFront::Covered && film.Front(std::nullopt) == SceneFront::Unknown,
          "a film alone cannot identify the foreground while a menu is open or unknown");
    for (int bit : {10, 12, 13, 14, 24, 30, 41})
        check(GameStates{film.low | 1ull << bit, 2}.Front(true) == SceneFront::Covered, "no film assumption across loading or pause");
    check(GameStates{0xC0, 2}.Front(true) == SceneFront::Live && GameStates{0xC8, 2}.Front(true) == SceneFront::Room,
          "a real-time scene and a room still use their normal input rules");
    check(decima::ReadSceneFront(nullptr, nullptr, film) == SceneFront::Unknown, "and in another build nothing is known of it");
    check(!decima::ExplorationMenuClear(nullptr, nullptr) && !decima::ChoosesTheWayBack(nullptr, nullptr), "another build is not known");
}
