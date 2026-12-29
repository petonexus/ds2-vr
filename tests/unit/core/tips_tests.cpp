// The tips of the tutorial: each until its gesture is learned, one at a time, and low at the left.
#include "core/tips.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

#include "core/gesture_art.h"
#include "core/screen.h"

namespace {

using core::Lesson;
using core::Taken;
using core::Taking;
using core::Tutorial;

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "tips: %s\n", why.c_str());
    std::exit(1);
}

// A player with a tutorial, at ninety pictures a second.
struct Player {
    Tutorial tutorial;
    core::TipLearning learning;
    core::TipMemory memory;
    core::Deeds deeds;
    core::TipsWhen when = core::TipsWhen::UntilLearned;
    unsigned day = 20813;
    std::uint64_t now = 1000;
    bool room = true;
    const Lesson* shown = nullptr;
    std::string arts;  // the tips that came, in their order

    void Step(std::optional<Taking> has) {
        const auto worked = learning.Follow(deeds, now);
        memory.Note(worked, day);
        const auto* next = tutorial.Follow(has, room, worked, when, memory, day, now);
        if (next && next != shown) arts += std::string(next->art) + " ";
        shown = next;
        now += 11;
    }
    void Run(std::optional<Taking> has, std::uint64_t ms) {
        for (const auto end = now + ms; now < end;) Step(has);
    }
    // He does what this tip says for a while, and then not.
    void Does(std::optional<Taking> has, Taken what, std::string_view art, std::uint64_t ms = 500) {
        deeds.doing = core::LessonBit(what, art);
        Run(has, ms);
        deeds = {};
        Run(has, core::TipLearning::kAgainMs);
    }
    void Away() { Run({}, Tutorial::kAwayMs + 100); }
    // What comes the next time that he takes it, for as long as four tips have.
    std::string Next(Taking has) {
        Away();
        arts.clear();
        Run(has, 4 * Tutorial::kShowMs + 200);
        return arts;
    }
    unsigned Times(Taken what, std::string_view art) const {
        for (std::size_t i = 0; i < memory.uses.size(); ++i)
            if (core::LessonBit(what, art) >> i & 1) return memory.uses[i].times;
        return 99;
    }
};

void Memory() {
    core::TipMemory memory;
    Check(!memory.Knows(3, 100) && memory.Note(1u << 3 | 1u << 31, 100) && memory.uses[3].times == 1 && memory.uses[31].times == 1 && memory.Tried() == 2,
          "one time of each that worked");
    Check(!memory.Note(0, 101), "nothing worked, and there is nothing to keep");
    memory.Note(1u << 3, 100);
    Check(!memory.Knows(3, 100), "twice is not learned");
    memory.Note(1u << 3, 100);
    Check(memory.Knows(3, 100) && !memory.Knows(31, 100), "three times is, for that one alone");
    Check(!memory.Note(1u << 3, 100) && memory.Note(1u << 3, 102) && memory.uses[3].times == 3, "after that only the day goes on");
    Check(memory.Knows(3, 116) && !memory.Knows(3, 117) && memory.Knows(3, 90), "it is forgotten after two weeks without it, and never by a clock that goes back");
    memory.Note(1u << 3, 117);
    Check(memory.Knows(3, 117), "and once more is enough to know it again");
}

void Learns() {
    core::TipLearning learning;
    std::uint64_t now = 5000;
    const auto run = [&](core::Deeds deeds, unsigned ms) {
        int counted = 0;
        for (const auto end = now + ms; now < end; now += 11) counted += learning.Follow(deeds, now) == 2;
        return counted;
    };
    Check(!run({.doing = 2}, 300) && !run({}, 5000), "a hand that only passes there has done nothing");
    Check(run({.doing = 2}, 20000) == 1, "what goes on is one time, however long");
    run({}, 100);
    Check(!run({.doing = 2}, 2000), "a word of the game that is missing for a moment makes no second one");
    run({}, 5000);
    Check(run({.doing = 2}, 500) == 1, "but a new one counts");
    run({}, 5000);
    Check(run({.did = 2}, 11) == 1 && !run({.did = 2}, 500), "and what is over at once counts at once");
}

void Words() {
    Taken last = Taken::Map;
    std::uint32_t bits = 0;
    for (const auto& lesson : core::Lessons()) {
        const std::string name(lesson.art);
        Check(!core::ArtNamed(lesson.art).empty(), name + " is a drawing");
        Check(*lesson.how && *lesson.what && *lesson.how_pt && *lesson.what_pt, name + " has its words in both languages");
        Check(lesson.taken >= last, name + " stands with those of its thing");
        const auto bit = core::LessonBit(lesson.taken, lesson.art);
        Check(bit && !(bits & bit), name + " has a bit of its own");
        bits |= bit;
        last = lesson.taken;
    }
    Check(!core::LessonBit(Taken::Map, "RightGrip"), "a thing has only its own");
    for (unsigned i = 0; i < static_cast<unsigned>(Taken::Count); ++i)
        for (const bool by_hand : {false, true}) {
            unsigned count = 0;
            for (const auto& lesson : core::LessonsOf(static_cast<Taken>(i)))
                count += lesson.when == Lesson::When::Always || (lesson.when == Lesson::When::ByHand) == by_hand;
            Check(count >= 1 && count <= 4, "each thing has a tip, and no more than are read in 20 s");
        }
    Check(core::LessonBit(Taken::Board, "BoardJump"), "the board's say that raised arms make it jump");
}

void OneByOne() {
    Player player;
    const Taking gun{Taken::Gun, true};
    player.Step(gun);
    Check(player.shown && player.shown->art == "RightGrip", "the gun comes out with its first tip");
    player.Run(gun, Tutorial::kShowMs - 100);
    Check(player.arts == "RightGrip ", "which stays for five seconds");
    player.Run(gun, 200);
    Check(player.arts == "RightGrip Magazine ", "then the next one takes its place");
    player.Run(gun, 60000);
    Check(player.arts == "RightGrip Magazine HoldGun GunAway " && !player.shown, "each once, and then none while he keeps the gun");
    Check(player.memory == core::TipMemory{}, "to read them is not to have learned them");
    Check(player.Next({Taken::Gun, false}) == "RightGrip BMagazine HoldGun GunAway ", "with automatic reload it says the button");
}

void UntilLearned() {
    Player player;
    const Taking rope{Taken::Rope};
    for (int time = 0; time < 5; ++time) Check(player.Next(rope) == "RopeUp RopeDown ", "the tips come each time, however often he has read them");
    for (int time = 0; time < 2; ++time) player.Does(rope, Taken::Rope, "RopeUp");
    Check(player.Times(Taken::Rope, "RopeUp") == 2 && player.Next(rope) == "RopeUp RopeDown ", "also after two times that it worked");
    player.Does(rope, Taken::Rope, "RopeUp");
    Check(player.Next(rope) == "RopeDown ", "after the third he knows that one, and the other still comes");
    for (int time = 0; time < 3; ++time) player.Does(rope, Taken::Rope, "RopeDown");
    Check(player.Next(rope).empty(), "and then none");

    player.when = core::TipsWhen::Always;
    Check(player.Next(rope) == "RopeUp RopeDown ", "Always shows them all the same");
    player.when = core::TipsWhen::Never;
    player.memory = {};
    Check(player.Next(rope).empty(), "and Never shows none");
    player.Does(rope, Taken::Rope, "RopeUp");
    Check(player.Times(Taken::Rope, "RopeUp") == 1, "but what he does meanwhile counts");

    Player later;
    for (int time = 0; time < 3; ++time) later.Does({}, Taken::Rope, "RopeUp"), later.Does({}, Taken::Rope, "RopeDown");
    later.day += core::TipMemory::kForgotten;
    Check(later.Next(rope).empty(), "two weeks later he still knows them");
    later.day += 1;
    Check(later.Next(rope) == "RopeUp RopeDown ", "and after that they come again");
    later.Does(rope, Taken::Rope, "RopeUp");
    Check(later.Next(rope) == "RopeDown ", "until he has done it once more");
    later.Does(rope, Taken::Rope, "RopeDown");
    later.Run(rope, 1000);
    later.memory = {};
    later.arts.clear();
    later.Run(rope, 1000);
    Check(later.arts == "RopeUp ", "to start the tutorial again brings them at once, with the thing in his hand");
}

void Done() {
    Player player;
    const Taking map{Taken::Map};
    player.Run(map, 1000);
    player.deeds.doing = core::LessonBit(Taken::Map, "MapBoth");
    player.Run(map, core::TipLearning::kHoldMs + Tutorial::kDoneMs - 100);
    Check(player.shown && player.shown->art == "MapBoth", "a tip stays a moment longer as he does what it says");
    player.Run(map, 200);
    Check(player.arts == "MapBoth MapDrag ", "and makes room for the next");
}

void ShortTimes() {
    Player player;
    const Taking box{Taken::Cargo};
    player.Run(box, 2000);
    player.Away();
    player.Run(box, 3500);
    Check(player.arts == "Stow BoxFace ", "the next time goes on with the next tip");
    player.arts.clear();
    for (int i = 0; i < 10; ++i) player.Run({}, 100), player.Run(box, 100);
    Check(player.arts == "BoxFace BoxFace BoxFace BoxFace BoxFace BoxFace BoxFace BoxFace BoxFace BoxFace ",
          "a hand that opens for a moment, or a word that the game leaves out, is no new time");
    Player other;
    other.Run(box, 1000);
    other.Run(Taking{Taken::Gun}, 3000);
    Check(other.arts == "Stow RightGrip ", "what he takes next has its own tips at once");
    other.arts.clear();
    other.Run(box, 6000);
    Check(other.arts.empty(), "and the way back to the first is no new time");
}

void Waits() {
    Player player;
    const Taking board{Taken::Board};
    player.room = false;
    player.Run(board, 20000);
    Check(player.arts.empty(), "with something else before his eyes a tip waits");
    player.room = true;
    player.Run(board, 2000);
    player.room = false;
    player.Run(board, 20000);
    player.room = true;
    player.Run(board, 2900);
    Check(player.arts == "Turbo Turbo " && player.shown, "and has all of its five seconds");
    player.Run(board, 300);
    Check(player.arts == "Turbo Turbo BoardJump ", "before the next");
    Player stopped;
    stopped.Step(board);
    stopped.now += 9000;
    stopped.Step(board);
    Check(stopped.shown && stopped.shown->art == "Turbo", "a stop of the headset is no time to read");
}

// A tip that nobody could see is still the next one (R41-08 of the review).
void Unseen() {
    const Taking gun{Taken::Gun, true};
    Player aiming;
    aiming.room = false;
    aiming.Run(gun, 3000);
    aiming.Away();
    aiming.room = true;
    aiming.Run(gun, 1000);
    Check(aiming.arts == "RightGrip ", "a gun that was drawn and put away with no tip on view begins with its first");
    Player busy;
    busy.Run(gun, Tutorial::kShowMs);
    busy.room = false;
    busy.Run(gun, 3000);
    Check(busy.arts == "RightGrip ", "the first had its five seconds, and then something else came before his eyes");
    busy.Away();
    busy.room = true;
    busy.Run(gun, 1000);
    Check(busy.arts == "RightGrip Magazine ", "so the next time goes on with the second");
}

void Place() {
    // A quarter turn to the left: the screen stands at -X and faces +X.
    const float half = std::sqrt(.5f);
    constexpr float kAspect = 400.f / 112;
    const core::PanelPlane screen{{{0, half, 0, half}, {-core::kScreenAway, 1.6f, 0}}, 4.2f, 2.3625f};
    float widths[2];
    for (const bool small : {false, true}) {
        const auto card = core::TipOn(screen, small, kAspect);
        widths[small] = card.width;
        Check(std::abs(card.pose.position.x + core::kScreenAway) < .001f, "it lies on the screen");
        const float across = -card.pose.position.z, up = card.pose.position.y - 1.6f;  // his right is -Z there
        Check(across - card.width / 2 > -2.1f && across + card.width / 2 < -.25f, "at the left, clear of the line of buttons");
        Check(up - card.height / 2 > -1.18f && up + card.height / 2 < -.85f, "and low, under the signs at the edge and the game's own notice");
        Check(std::abs(card.width / card.height - kAspect) < .001f, "in the shape of the card");
    }
    Check(widths[1] < .7f * widths[0], "the small one is small");
}

void Beside() {
    const core::EyePair eyes{core::Pose{{}, {-.03f, 1.7f, 0}}, core::Pose{{}, {.03f, 1.7f, 0}}};
    for (const bool small : {false, true}) {
        core::TipPlace place;
        const auto card = place.Follow(eyes, small, 400.f / 112, 1000);
        const auto way = card.pose.position - core::Vec3{0, 1.7f, 0};
        const float turn = 57.29578f, away = core::Length(way);
        const float left = std::atan2(-way.x, -way.z) * turn, below = std::asin(-way.y / away) * turn, wide = std::atan(card.width / 2 / away) * turn;
        Check(std::abs(away - core::TipPlace::kAway) < .001f, "within the reach of the eyes");
        Check(left - wide > 4 && left + wide < 36, "at the left, clear of the middle and of the edge of the lens");
        Check(below > 20 && below < 30, "and low, under the subtitles");
        const auto front = core::Rotate(card.pose.orientation, {0, 0, 1});
        Check(core::Length(front + way * (1 / away)) < .001f, "it faces him");
    }
}

}  // namespace

int main() {
    Memory();
    Learns();
    Words();
    OneByOne();
    UntilLearned();
    Done();
    ShortTimes();
    Waits();
    Unseen();
    Place();
    Beside();
    std::puts("tips: all passed");
}
