// Which of the game's notices the left wrist calls for, on a stand-in for the game's own list.
#include "core/notice_pulse.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "notice pulse: %s\n", what);
    std::exit(1);
}

constexpr core::Notice kMail{true, 0, 0, 0, 1, 0}, kPlain{true, 0, 0, 0, 0, 12}, kLike{true, 0, 0, 4, 1, 3};
constexpr core::Notice kQuake{true, 0, 0, 2, 0, 4}, kFlood{true, 0, 0, 2, 0, 5}, kFloodEnds{true, 0, 0, 0, 0, 6};

// As the game keeps its list: a line goes before those that are due later, and each of these moves up by one.
struct Game {
    core::NoticeList list;
    std::uint64_t now = 1000;
    core::NoticePulse pulse;

    explicit Game(std::uint32_t old = 0) {
        list.now = 100;
        for (std::uint32_t i = 0; i < old; ++i) Add(kMail);
        Check(!Look().Any(), "what stood in the list before the first look is old");
    }
    void Add(core::Notice line, float delay = 0) {
        line.due = list.now + delay;
        auto at = list.total;
        for (; at; --at) {
            const auto& before = list.lines[(at - 1) % list.kLines];
            if (!before.shows || before.due <= line.due || list.total - at >= list.kLines - 1) break;
            list.lines[at % list.kLines] = before;
            list.lines[at % list.kLines].order = at;
        }
        line.order = at;
        list.lines[at % list.kLines] = line;
        ++list.total;
    }
    void Pass(float seconds) {
        list.now += seconds;
        now += static_cast<std::uint64_t>(seconds * 1000);
    }
    core::Tick Look() { return pulse.Look(list, now); }
    core::Tick After(float seconds) {
        for (; seconds > 1; seconds -= 1) {
            Pass(1);
            Check(!Look().Any(), "nothing came meanwhile");
        }
        Pass(seconds);
        return Look();
    }
};

void TestKinds() {
    using enum core::NoticeKind;
    Check(core::KindOf(kMail) == Message && core::KindOf(kQuake) == Danger && core::KindOf(kFlood) == Danger, "what calls the player");
    Check(core::KindOf(kPlain) == Silent && core::KindOf(kLike) == Silent && core::KindOf(kFloodEnds) == Silent, "and what does not");
    Check(core::KindOf({true, 0, 0, 0, 0, 0}) == Silent, "a line that names no kind at all is not a mail");
    Check(!core::kNewsTick.again_ms && core::kNewsTick.rank == core::TickRank::Message && core::kDangerTick.taps == 3 &&
              core::kDangerTick.rank == core::TickRank::Danger && core::kDangerTick.amplitude > 2 * core::kNewsTick.amplitude,
          "one light tick, and three strong ones");
}

void TestOnce() {
    Game game(3);
    game.Add(kMail);
    Check(game.Look() == core::kNewsTick, "a message is felt");
    Check(!game.After(10).Any(), "once");
    game.Add(kPlain);
    game.Add(kLike);
    Check(!game.Look().Any(), "likes and small lines stay silent");
    game.Add(kQuake);
    Check(game.Look() == core::kDangerTick && !game.After(10).Any(), "an earthquake is felt, once too");
    game.Add(kMail);
    game.Add(kFlood);
    game.Add(kMail);
    Check(game.Look() == core::kDangerTick, "of several at once the danger is the one that is felt");
    Check(game.pulse.tally().lines == 7 && game.pulse.tally().news == 1 && game.pulse.tally().dangers == 2, "and all of them are counted");
}

void TestDue() {
    Game game(2);
    game.Add(kMail, 5);
    Check(!game.Look().Any(), "a message that is not due yet is not felt");
    game.Add(kPlain);  // goes before it, so the message has another number and place now
    Check(!game.Look().Any(), "nor is it felt when another line moves it");
    Check(game.After(5) == core::kNewsTick && !game.After(10).Any(), "it is felt when it is due, and not again");
    Check(game.pulse.tally().lines == 2, "the line that moved counts once");

    game.Add(kPlain);
    auto& line = game.list.lines[(game.list.total - 1) % game.list.kLines];
    line = {false, line.order, line.due, 0, 1, 0};
    Check(!game.Look().Any(), "a message that the game holds back in a scene waits with it");
    game.Pass(1);
    line.shows = true;
    Check(game.Look() == core::kNewsTick, "and comes when the scene is over");
}

void TestNewStart() {
    Game game(5);
    game.list = {};
    game.list.now = 7;
    game.Add(kMail);
    Check(!game.Look().Any(), "a list that the game emptied is a new start");
    game.Pass(1);
    game.Add(kMail);
    Check(game.Look() == core::kNewsTick, "from which the next message is felt");
    game.Pass(60);  // nobody looked for a minute
    game.Add(kMail);
    Check(!game.Look().Any(), "what came while nobody looked is old");

    Game quick(1);
    quick.list = {};
    quick.list.now = 105;
    quick.Add(kMail);
    Check(quick.Look() == core::kNewsTick, "emptied and filled again between two looks, the time tells the new line from the old one");
}

void TestRing() {
    Game game(99);
    int felt = 0;
    for (int i = 0; i < 250; ++i) {
        Check(!game.After(4).Any(), "nothing without a line");
        game.Add(kMail);
        felt += game.Look() == core::kNewsTick;
    }
    Check(felt == 250, "each one is felt after the list has gone round");
}

void TestCrowd() {
    Game game;
    for (int i = 0; i < 4; ++i) game.Add(kMail);
    Check(game.Look() == core::kNewsTick, "four messages at once are one tick");
    game.Pass(1);
    game.Add(kMail);
    Check(!game.Look().Any(), "and one right after them is none");
    game.Pass(1);
    game.Add(kFlood);
    Check(game.Look() == core::kDangerTick, "but no message keeps a danger back");
}

void TestCalls() {
    Game game;
    game.list.calling = true;
    Check(game.Look() == core::kNewsTick && !game.After(10).Any(), "a call is one light tick for as long as it lasts");
    game.list.calling = false;
    Check(!game.Look().Any(), "its end is none");
    game.Pass(1);
    game.Add(kMail);
    game.list.calling = true;
    Check(game.Look() == core::kNewsTick && game.pulse.tally().calls == 2, "the next call is felt again");
}

void TestCounts() {
    Game game;
    for (int i = 0; i < 3; ++i) game.Add(kPlain);
    game.Add(kMail);
    game.Look();
    const auto& tally = game.pulse.tally();
    Check(tally.known == 2 && tally.kinds[0].sound == 12 && tally.kinds[0].came == 3 && tally.kinds[1].icon == 1 && tally.kinds[1].came == 1,
          "the lines are counted by their kinds");
    for (std::uint8_t i = 0; i < 40; ++i) game.Add({true, 0, 0, 0, 0, static_cast<std::uint8_t>(20 + i)});
    game.Look();
    Check(tally.known == tally.kinds.size() && tally.others == 10 && tally.lines == 44, "and those with no place left at least by number");
}

// The numbers are those of his session of 25 December 2026: every line had no icon of its own and no sound.
void TestCorner() {
    using enum core::NoticesUp;
    using core::NoticeWish;
    const auto line = [](std::uint8_t urgency, bool begun = true) { return core::Notice{true, 0, 0, urgency, 0, 12, begun}; };
    for (const int urgency : {1, 2, 3}) Check(core::Important(line(static_cast<std::uint8_t>(urgency))), "caution and both warnings matter");
    for (const int urgency : {0, 4, 5}) Check(!core::Important(line(static_cast<std::uint8_t>(urgency))), "an ordinary line and the likes do not");
    Check(core::Important(kMail) && core::Important(kQuake), "a mail and a danger do by themselves");

    core::NoticeList list;
    Check(core::WhatIsUp(list) == None, "nothing is up in an empty list");
    list.lines[0] = line(2, false);
    Check(core::WhatIsUp(list) == None, "one that waits in line is not on the screen");
    list.lines[1] = line(0);
    Check(core::WhatIsUp(list) == Plain, "the ordinary one is, though a warning waits behind it");
    list.lines[0].begun = true;
    Check(core::WhatIsUp(list) == Important, "of two at once the one that matters counts");
    list.lines[0].shows = false;
    Check(core::WhatIsUp(list) == Plain, "and one that is over does not");

    for (const auto up : {None, Plain, Important}) {
        Check(core::WantsNotice(NoticeWish::All, up) && !core::WantsNotice(NoticeWish::None, up), "all is all, and none is none");
        Check(core::WantsNotice(NoticeWish::Important, up) == (up == Important), "the choice between them");
    }
    Check(core::WantsNotice(NoticeWish::Important, {}) && !core::WantsNotice(NoticeWish::None, {}), "a list that cannot be read hides nothing");

    core::NoticesSeen seen;
    const auto hides = [&](std::uint64_t now) { return !core::WantsNotice(NoticeWish::Important, seen.Up(now)); };
    list = {};
    list.lines[0] = line(0);
    Check(!hides(900), "before the first look nothing is hidden");
    seen.Look(list, 1000);
    Check(hides(1000) && hides(1099), "an ordinary one is, also in the frames between two looks");
    seen.Look({}, 1100);
    Check(!hides(1100) && !hides(1199), "a look that fails shows what is up at once: it may be one that matters");
    seen.Look(list, 1200);
    Check(hides(1200) && seen.looks() == 3 && seen.refused() == 1, "the next good look hides it again, and one failure is one");
    Check(!hides(2201), "and a look that is old says nothing");
}

}  // namespace

int main() {
    TestCorner();
    TestKinds();
    TestOnce();
    TestDue();
    TestNewStart();
    TestRing();
    TestCrowd();
    TestCalls();
    TestCounts();
    return 0;
}
