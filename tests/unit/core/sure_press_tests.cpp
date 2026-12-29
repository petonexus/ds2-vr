#include "core/sure_press.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

int main() {
    const auto check = [](bool ok, const char* why) {
        if (ok) return;
        std::fprintf(stderr, "sure press: %s\n", why);
        std::exit(1);
    };
    // Counts the presses that the game sees in four seconds, when it answers the one numbered `taken`.
    const auto presses = [](int taken) {
        core::SurePress button;
        int count = 0;
        bool before = false, open = false;
        for (std::uint64_t now = 1000; now < 5000; now += 10) {
            const bool seen = button.Follow(now < 1250, open ? "[2, 16]" : "[]", now);
            if (seen && !before && ++count == taken) open = true;
            before = seen;
        }
        return count;
    };
    check(presses(1) == 1, "a press that opens the menu is not repeated");
    check(presses(2) == 2 && presses(3) == 3, "one that the game missed is");
    check(presses(0) == 3, "a button that does nothing here is let go");

    core::SurePress button;
    button.Follow(true, "[]", 1000);
    check(button.Follow(true, "[]", 3000), "a held button is one press, however long");
    button.Follow(false, "[2]", 3010);
    check(!button.Follow(false, "[]", 3020) && !button.Follow(false, "[]", 4500), "what changed once and back has had its effect");

    // One that opens a menu over the world waits for the game's own opening, which took him up to 1.52 s, and is repeated once.
    const auto opening = [](std::uint64_t opens_after, bool ever = true) {
        core::SurePress start;
        std::vector<std::uint64_t> downs;
        bool before = false;
        for (std::uint64_t now = 1000; now < 9000; now += 10) {
            const bool open = ever && !downs.empty() && now >= downs.front() + opens_after;
            const bool down = start.Follow(now < 1250, open ? "[2, 16, 28]" : "[]", now, true);
            if (down && !before) downs.push_back(now);
            before = down;
        }
        return downs;
    };
    check(opening(1521).size() == 1 && opening(1328).size() == 1 && opening(70).size() == 1, "no press falls into an opening as long as his");
    check(opening(0, false) == std::vector<std::uint64_t>{1000, 1000 + core::SurePress::kOpeningMs}, "one that opened nothing is made once more");

    // The menu button, down in the given spans of time, in frames of 10 ms.
    using Kind = core::HeldPress::Kind;
    using Spans = std::vector<std::pair<std::uint64_t, std::uint64_t>>;
    const auto held = [](const Spans& spans, std::uint64_t now) {
        for (const auto& [from, to] : spans) if (now >= from && now < to) return true;
        return false;
    };
    const auto kinds = [&](const Spans& spans) {
        core::HeldPress menu;
        std::vector<std::pair<Kind, std::uint64_t>> all;
        for (std::uint64_t now = 1000; now < 9000; now += 10)
            if (const auto kind = menu.Follow(held(spans, now), now); kind != Kind::None) all.push_back({kind, now});
        return all;
    };
    using Kinds = std::vector<std::pair<Kind, std::uint64_t>>;
    check(kinds({{1000, 1300}}) == Kinds{{Kind::Short, 1300}}, "a short press is told when it ends");
    check(kinds({{1000, 1990}}) == Kinds{{Kind::Short, 1990}}, "even one a hair short of the hold");
    check(kinds({{1000, 4000}}) == Kinds{{Kind::Long, 2000}} && kinds({{1000, 2010}}) == Kinds{{Kind::Long, 2000}}, "a held one once, at its second");
    check(kinds({{1000, 2500}, {3000, 3100}, {4000, 5500}}) == Kinds{{Kind::Long, 2000}, {Kind::Short, 3100}, {Kind::Long, 5000}}, "each press is its own");
    core::HeldPress hitch;
    hitch.Follow(true, 1000);
    check(hitch.Follow(false, 3000) == Kind::Long && hitch.Follow(false, 3010) == Kind::None, "a hold that ends in the frame that was late is a hold, once");
    hitch.Follow(true, 4000);
    check(hitch.Follow(true, 6000) == Kind::Long && hitch.Follow(true, 6010) == Kind::None, "and so is one held through it");

    // The whole button as a player has it: what the game sees of it, and what the panel does, with a menu that the game opens or
    // closes `takes` ms after the press numbered `taken` (never, for 0).
    struct Player {
        bool world = true, can_open = true, menu = false, panel = false;
        int taken = 1;
        std::uint64_t takes = 1410;
        std::vector<std::uint64_t> touches;  // of the finger on the watch
        std::vector<std::uint64_t> starts, panels;
        std::uint64_t longest = 0;
        bool room = false;
    };
    const auto play = [&](Player p, const Spans& spans, std::uint64_t end = 12000) {
        core::MenuPress button;
        bool before = false;
        std::uint64_t changes = 0, down = 0;
        for (std::uint64_t now = 1000; now < end; now += 10) {
            if (changes && now >= changes) p.menu = !p.menu, changes = 0;
            bool touched = false;
            for (const auto at : p.touches) touched |= at == now;
            const auto out = button.Follow(held(spans, now), touched, p.menu ? "[2, 16, 28]" : "[]", now,
                                           {.world = p.world && !p.menu, .room = p.room && !p.menu, .can_open = p.can_open, .open = p.panel});
            if (out.panel) p.panels.push_back(now), p.panel = !p.panel;
            if (out.game_down && !before) {
                p.starts.push_back(now);
                if (static_cast<int>(p.starts.size()) == p.taken) changes = now + p.takes;
            }
            before = out.game_down;
            down = before ? down + 10 : 0;
            p.longest = std::max(p.longest, down);
        }
        return p;
    };
    using Times = std::vector<std::uint64_t>;
    auto seen = play({}, {{1000, 1150}});
    check(seen.panels == Times{1150} && seen.panel && seen.starts.empty(), "in the world a short press opens the panel, and the game sees nothing of it");
    seen = play({}, {{1000, 1950}});  // his own at 06:23, 14:16, 16:00 and 22:06, meant for the panel, opened the game's menu
    check(seen.panels == Times{1950} && seen.starts.empty(), "and so does a hold that he lets go too soon");
    seen = play({}, {{1000, 2300}});
    check(seen.panels.empty() && seen.starts == Times{2000} && seen.menu && seen.longest == core::MenuPress::kTapMs, "a held one is the game's menu, as one press at its second");
    seen = play({.taken = 2}, {{1000, 2300}});
    check(seen.starts == Times{2000, 2000 + core::SurePress::kOpeningMs} && seen.menu, "which is made again when the game missed it");

    // The finger on the watch: only ever the game's menu.
    seen = play({.touches = {1500}}, {});
    check(seen.starts == Times{1500} && seen.menu && seen.panels.empty(), "a finger on the watch is one press for the game's menu");
    seen = play({.taken = 2, .touches = {1500}}, {});
    check(seen.starts.size() == 2 && seen.menu, "and is made again when the game missed it");
    seen = play({.panel = true, .touches = {1500}}, {});
    check(seen.starts.empty() && seen.panel, "with the panel open it does nothing");

    // On the game's own screens a short press closes them, as he did after each of his menus (0.09 to 0.16 s), and a held one opens the panel.
    seen = play({.world = false, .menu = true, .takes = 100}, {{1000, 1130}});
    check(seen.starts == Times{1130} && !seen.menu && seen.panels.empty(), "in a menu a short press is the game's, and closes it");
    seen = play({.world = false, .menu = true, .taken = 3, .takes = 100}, {{1000, 1130}});
    check(seen.starts == Times{1130, 2030, 2930} && !seen.menu, "with the repeats of a menu that moves");
    seen = play({.world = false}, {{1000, 2300}});
    check(seen.panels == Times{2000} && seen.starts.empty(), "a held one opens the panel there");
    seen = play({.takes = 1200}, {{1000, 9000}});
    check(seen.starts == Times{2000} && seen.menu && seen.panels.empty(), "a hold that goes on into the menu it opened does nothing more");

    // At a place of his room too, where the game's menu is the terminal and first person goes on.
    seen = play({.room = true}, {{1000, 1150}});
    check(seen.starts == Times{1150} && seen.menu && seen.panels.empty() && seen.longest == core::MenuPress::kTapMs, "in the room a short press is the game's");
    seen = play({.taken = 2, .room = true}, {{1000, 1150}});
    check(seen.starts == Times{1150, 1150 + core::SurePress::kOpeningMs} && seen.menu, "made once more when the game missed it, and not into the opening");
    seen = play({.room = true}, {{1000, 2300}});
    check(seen.panels == Times{2000} && seen.panel && seen.starts.empty(), "a held one opens the panel, and the game sees nothing of it");
    seen = play({.panel = true, .room = true}, {{1000, 1150}});
    check(seen.panels == Times{1150} && !seen.panel && seen.starts.empty(), "and a short one closes it and opens no terminal");
    seen = play({.touches = {1500}, .room = true}, {});
    check(seen.starts == Times{1500} && seen.menu && seen.panels.empty(), "a finger on the watch is the game's there as well");

    // With no head to stand the panel before, both presses are the game's.
    for (const bool world : {true, false}) {
        seen = play({.world = world, .can_open = false, .takes = world ? 1410u : 100u}, {{1000, 1300}});
        check(seen.starts == Times{1300} && seen.panels.empty(), "with no head a short press is the game's");
        seen = play({.world = world, .can_open = false, .takes = world ? 1410u : 100u}, {{1000, 3000}});
        check(seen.starts == Times{2000} && seen.panels.empty(), "and so is a held one");
    }
    seen = play({.world = false, .can_open = false, .taken = 0}, {{1000, 1130}});
    check(seen.starts.size() == 3, "a head that is lost over a menu takes no repeat away");

    // A scene from `from` to `to`, in the world but for that, with a head all the while. Its pause shows nowhere in `seen`.
    const auto scene = [&](std::uint64_t from, std::uint64_t to, const Spans& spans, bool world_after = true, std::uint64_t touch = 0) {
        core::MenuPress button;
        std::pair<Times, Times> made;  // for the game and for the panel
        bool before = false;
        for (std::uint64_t now = 1000; now < 8000; now += 10) {
            const bool in_scene = now >= from && now < to;
            const auto out = button.Follow(held(spans, now), now == touch, "[]", now, {.world = !in_scene && (now < from || world_after), .scene = in_scene});
            if (out.game_down && !before) made.first.push_back(now);
            if (out.panel) made.second.push_back(now);
            before = out.game_down;
        }
        return made;
    };
    check(scene(0, 9000, {{1000, 1130}}) == std::pair(Times{1130}, Times{}), "in a scene a short press is the game's, made once, for a repeat could end the pause");
    check(scene(0, 9000, {{1000, 3000}}) == std::pair(Times{2000}, Times{}), "and so is a held one");
    // R41-01 of the review of 26 December 2026: the scene ends under the finger.
    for (const bool world : {true, false})
        check(scene(0, 1800, {{1000, 2300}}, world) == std::pair(Times{2000}, Times{}), "a hold that began in a scene is the game's after it, too, and made once");
    check(scene(0, 9000, {}, true, 1500) == std::pair(Times{1500}, Times{}), "a finger on the watch counts once in a scene as well");
    check(scene(0, 1800, {{1000, 1100}}, true, 3000) == std::pair(Times{1100, 3000, 3000 + core::SurePress::kOpeningMs}, Times{}), "and after one it has its repeat again");
    check(scene(1050, 9000, {{1000, 1150}}) == std::pair(Times{1150}, Times{}), "nor does a short press open the panel over a scene that begins under it");
    const auto after = scene(0, 1800, {{1000, 1100}, {3000, 3100}});
    check(after.first == Times{1100} && after.second == Times{3100}, "and the next press in the world is the panel's again");

    // R41-57 of the review of 26 December 2026: the headset loses the button while it is held, and gives it as one that is up.
    const auto losing = [&](const Spans& spans, const Spans& lost, bool scene, std::uint64_t touch = 0) {
        core::MenuPress button;
        std::pair<Times, Times> made;  // for the game and for the panel
        bool before = false;
        for (std::uint64_t now = 1000; now < 6000; now += 10) {
            const bool gone = held(lost, now);
            const auto out = button.Follow(held(spans, now) && !gone, now == touch, scene ? "[]" : now < 2500 ? "[]" : "[2]", now, {.world = !scene, .scene = scene, .lost = gone});
            if (out.game_down && !before) made.first.push_back(now);
            if (out.panel) made.second.push_back(now);
            before = out.game_down;
        }
        return made;
    };
    check(losing({{1000, 2300}}, {{1500, 1510}}, false) == std::pair(Times{2000}, Times{}), "a hold goes on over a frame without the button, and is no short press");
    check(losing({{1000, 1200}}, {{1100, 1110}}, true) == std::pair(Times{1200}, Times{}), "and a short press in a scene is still one");
    check(losing({{1000, 1200}}, {{1190, 1250}}, true) == std::pair(Times{1250}, Times{}), "one let go in such a gap ends with it");
    check(losing({{1000, 2300}}, {{1970, 2050}}, false) == std::pair(Times{2050}, Times{}), "a hold is not decided while nothing is known of it");
    check(losing({{1000, 2300}}, {{1970, 2110}}, false) == std::pair(Times{}, Times{}), "and one that is lost over its second is nobody's");
    // Frames that come late: one without the button, and the next long after it.
    for (const bool back : {true, false}) {
        for (const std::uint64_t gap : {90u, 100u, 150u}) {
            core::MenuPress late;
            bool any = late.Follow(true, false, "[]", 1000, {.scene = true}).game_down;
            any |= late.Follow(false, false, "[]", 1500, {.scene = true, .lost = true}).game_down;
            any |= late.Follow(back, false, "[]", 1500 + gap, {.scene = true}).game_down;
            check(any == (!back && gap < core::KnownButton::kLostMs), "a gap counts by its time, and not by its frames");
            any = late.Follow(false, false, "[]", 1660, {.scene = true}).game_down;
            check(any == (gap < core::KnownButton::kLostMs), "and the press that went on over it ends as ever");
        }
    }
    check(losing({{1000, 5000}}, {{1500, 1900}}, false) == std::pair(Times{}, Times{}), "one that is lost for longer is nobody's, nor is the rest of it when it comes back");
    check(losing({{1000, 1700}, {3000, 3100}}, {{1500, 1900}}, true) == std::pair(Times{3100}, Times{}), "but the next press counts");
    check(losing({{1000, 1700}}, {{1500, 6000}}, true, 3000) == std::pair(Times{3000}, Times{}), "and so does a finger on the watch meanwhile");

    // The open panel: any press closes it, and the game sees nothing of it, for seconds after.
    for (const std::uint64_t ms : {100u, 1300u}) {
        seen = play({.panel = true}, {{1000, 1000 + ms}});
        check(seen.panels.size() == 1 && !seen.panel && seen.starts.empty(), "a press closes the panel and is not the game's");
    }
    seen = play({}, {{1000, 1100}, {4000, 4100}, {6000, 6100}});
    check(seen.panels == Times{1100, 4100, 6100} && seen.panel && seen.starts.empty(), "one press after another opens it, closes it and opens it");

    // A press or a touch while the game still opens its menu, 1.3 to 1.5 s in his headset, is nobody's. In run S075 the
    // panel opened over that menu.
    seen = play({}, {{1000, 2300}, {2900, 3050}});
    check(seen.starts == Times{2000} && seen.menu && seen.panels.empty(), "a press that comes before the menu does not open the panel over it");
    seen = play({.takes = 700}, {{1000, 2300}, {2600, 4200}});
    check(seen.starts == Times{2000} && seen.menu && seen.panels.empty(), "nor does one that lasts into it");
    seen = play({.touches = {1500, 1900}}, {});
    check(seen.starts == Times{1500} && seen.menu, "and a second touch does not close it");
    seen = play({.taken = 2}, {{1000, 2300}, {2900, 3050}});
    check(seen.starts.size() == 2 && seen.menu, "the game still gets the repeat of a press that it missed");
    seen = play({.taken = 0}, {{1000, 2100}, {4600, 4700}});
    check(seen.starts.size() == 2 && seen.panels == Times{4700}, "and once that had its time, a press is the panel's again");
    seen = play({.takes = 700}, {{1000, 2300}, {3000, 3100}});
    check(seen.starts.size() > 1 && seen.starts[1] == 3100 && seen.panels.empty(), "in the menu that is there it is the game's");

    core::MenuPress mid;
    mid.Follow(false, true, "[]", 1000, {.world = true});
    check(mid.Follow(false, false, "[]", 1010, {.world = true}).game_down && mid.given_at() == 1010, "the press is down for the game");
    check(!mid.Follow(false, false, "[]", 1020, {.world = true, .open = true}).game_down && mid.given_at() == 1010, "and not once the panel is open");
}
