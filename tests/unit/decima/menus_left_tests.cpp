// The trace of what the game's menus still hold, over a stand-in of the executable's image with only its globals written.
#include "decima/menus_left.h"
#include "decima/menu.h"

#include <windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "menus left: %s\n", why);
    std::exit(1);
}

constexpr std::size_t kImage = 0xA1E0000;

struct Game {
    std::byte* image = static_cast<std::byte*>(VirtualAlloc(nullptr, kImage, MEM_RESERVE, PAGE_NOACCESS));
    std::array<std::byte, 0x1A40> menus{};
    std::array<std::byte, 0x200> root{}, page{}, pictures{}, states{}, places{};
    std::uintptr_t ui = Address(menus);

    template <class Bytes>
    static std::uintptr_t Address(Bytes& bytes) { return reinterpret_cast<std::uintptr_t>(bytes.data()); }
    template <class Bytes, class Value>
    static void Put(Bytes& bytes, std::size_t at, Value value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
    void Global(std::size_t at, std::uintptr_t value) {
        Check(VirtualAlloc(image + at, sizeof value, MEM_COMMIT, PAGE_READWRITE) != nullptr, "a page of the image");
        std::memcpy(image + at, &value, sizeof value);
    }

    Game() {
        const auto base = reinterpret_cast<std::uintptr_t>(image);
        Global(0x623EBF8, reinterpret_cast<std::uintptr_t>(&ui));
        Global(0x623E4C0, Address(states));
        Global(0x62473F8, Address(pictures));
        Put(menus, 0x19B8, Address(root));
        Put(menus, 0x19C0, Address(places));
        Put(menus, 0x19CC, std::int32_t{8});
        Put(root, 0, base + 0x32C0D30);
        // The loading page is in the sixth place. The third had the same number and is free now.
        Put(places, 2 * 0x18 + 8, std::uint8_t{0xC});
        Put(places, 5 * 0x18, Address(page));
        Put(places, 5 * 0x18 + 8, std::uint8_t{0xC});
        Put(places, 5 * 0x18 + 0x10, 0x80000001u);
        Put(page, 0, base + 0x32C1A18);
        Put(states, 0x160, std::uint64_t{0x200});
    }
    ~Game() { VirtualFree(image, 0, MEM_RELEASE); }
    std::string Line() const { return decima::MenusLeftAt(reinterpret_cast<std::uintptr_t>(image)); }
    bool Drawn() const { return decima::MenusDrawnAt(reinterpret_cast<std::uintptr_t>(image)); }
};

bool Has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

// The repatriation as it was seen: the root menu is empty, and a page is still drawn.
void NameAPageLeftOverTheGame() {
    Game game;
    Game::Put(game.pictures, 0x88, std::int32_t{3});
    Game::Put(game.pictures, 0x7C, std::int32_t{1});
    Game::Put(game.page, 0x28, std::uint8_t{1});
    Game::Put(game.page, 0x4C, std::uint8_t{1});
    const auto line = game.Line();
    Check(Has(line, "root mode 0, pages 0, picture none") && Has(line, "menus drawn 1 of 3; states 200 0"), line.c_str());
    Check(Has(line, "loading page open 0, close wanted 1, asked 0, kind 0, wait 0/0/1"), line.c_str());
    Check(game.Drawn(), "a page that is left over the game is not noticed");
}

// The menu button did nothing any more. The line has to say what the root menu waits for.
void NameWhatKeepsAMenuFromOpening() {
    Game game;
    std::array<std::byte, 0x200> keeper{}, first{}, missions{}, machines{}, subspace{};
    Game::Put(game.root, 0x20, std::int32_t{2});
    Game::Put(game.root, 0x28, Game::Address(first));
    Game::Put(first, 0x22, std::uint8_t{5});
    game.Global(0x623EB50, Game::Address(missions));
    Game::Put(missions, 0x38, Game::Address(machines));
    Game::Put(machines, 8, Game::Address(subspace));
    Game::Put(subspace, 0, reinterpret_cast<std::uintptr_t>(game.image) + 0x32A6618);
    Game::Put(subspace, 0x50, 0xFFFFu);
    Game::Put(subspace, 0x58, 3u);
    Game::Put(game.root, 0x136, std::uint8_t{1});
    Game::Put(game.root, 0x123, std::uint8_t{2});
    Game::Put(game.root, 0x64, std::uint16_t{0x1002});
    Game::Put(game.root, 0x7C, std::int32_t{3});
    Game::Put(game.menus, 0x1A2C, 2.f);
    Game::Put(game.root, 0x88, std::int32_t{4});
    Game::Put(game.root, 0x134, std::uint8_t{1});
    Game::Put(game.menus, 0x1990, std::int32_t{5});
    Game::Put(game.menus, 0x19A2, std::uint8_t{6});
    Game::Put(game.pictures, 0x78, std::int32_t{7});
    Game::Put(game.pictures, 0xC0, Game::Address(keeper));
    Game::Put(keeper, 0x188, std::uint8_t{8});
    const auto line = game.Line();
    Check(Has(line, "quit 0/1") && Has(line, "; busy 1/0/2, flags 1002, fade runs, to open 3, to close 4, asked for 5/6, pictures kept by 7/8; in line 2, first kind 5, subspace FFFF/3; no return to the body"), line.c_str());
    Game::Put(subspace, 0, std::uintptr_t{1});
    Check(Has(game.Line(), "subspace 0/0"), "another object is read as that state");
}

// The last step of the way back to the body waits until the game's notices are gone. The next log has to say so.
void NameWhatTheReturnToTheBodyWaitsFor() {
    Game game;
    std::array<std::byte, 0x1000> log{};
    std::array<std::byte, 0x200> missions{}, machines{}, machine{}, body{}, parts{};
    const auto base = reinterpret_cast<std::uintptr_t>(game.image);
    Check(Has(game.Line(), "; no return to the body, no notices; loading page"), game.Line().c_str());
    game.Global(0x623EB50, Game::Address(missions));
    Game::Put(missions, 0x38, Game::Address(machines));
    Game::Put(machines, 0x10, Game::Address(machine));
    Game::Put(machine, 0, base + 0x32A4B20);
    Game::Put(machine, 0x58, 1u);
    Game::Put(machine, 0x78, Game::Address(body));
    Game::Put(body, 0xB4, std::uint8_t{3});
    game.Global(0xA1DED00, Game::Address(parts));
    Game::Put(parts, 0x10, Game::Address(log));
    Game::Put(log, 0, base + 0x32E9A08);
    // 207 were made, each kept in place id % 100. The newest five wait; the others have been read or, the oldest, written over.
    Game::Put(log, 0xFD0, 207u);
    Game::Put(log, 0xFEA, std::uint8_t{1});
    for (unsigned id = 107; id < 207; ++id) {
        Game::Put(log, 0x30 + id % 100 * 0x28 + 0xC, id);
        Game::Put(log, 0x30 + id % 100 * 0x28 + 0x1C, id < 202 ? 5u : 1u);
    }
    Check(Has(game.Line(), "; return stage 1, phase 3, notices up 1, waiting 5; loading page"), game.Line().c_str());
    Game::Put(log, 0x30 + 6 * 0x28 + 0xC, 6u);  // left from long ago
    Check(Has(game.Line(), "waiting 4"), "a notice that was written over counts as waiting");
    Game::Put(log, 0xFD0, 90u);
    for (unsigned id = 0; id < 100; ++id) Game::Put(log, 0x30 + id * 0x28 + 0xC, id < 90 ? id : 0u);
    for (unsigned id = 0; id < 100; ++id) Game::Put(log, 0x30 + id * 0x28 + 0x1C, id < 88 ? 5u : id < 90 ? 1u : 0u);
    Check(Has(game.Line(), "waiting 2"), "places that were never used count as waiting");
    Game::Put(machine, 0, std::uintptr_t{1});
    Game::Put(log, 0, std::uintptr_t{1});
    Check(Has(game.Line(), "; no return to the body, no notices"), "other objects are read as these");
}

// First person is his up to the choice. The stage behind it waits for notices that first person holds still.
void GiveTheEyesBackAfterTheChoice() {
    Game game;
    std::array<std::byte, 0x200> missions{}, machines{}, machine{};
    const auto base = reinterpret_cast<std::uintptr_t>(game.image);
    const auto chooses = [&] { return decima::ChoosesTheWayBackAt(base); };
    const auto dark = [&] { return decima::KeepsItDarkAt(base); };
    Game::Put(game.states, 0x160, std::uint64_t{1} << 15 | std::uint64_t{1} << 42);
    Check(!dark(), "the dark of a faint is left to the game: the light was never seen in it");
    Game::Put(game.states, 0x160, std::uint64_t{1} << 42);
    Check(!dark(), "and before the fade is over he is not");
    Game::Put(game.states, 0x160, std::uint64_t{1} << 10);
    game.Global(0x623EB50, 0);
    Check(!chooses(), "without the way back nothing is known of its stage");
    game.Global(0x623EB50, Game::Address(missions));
    Game::Put(missions, 0x38, Game::Address(machines));
    Game::Put(machines, 0x10, Game::Address(machine));
    Game::Put(machine, 0, base + 0x32A4B20);
    Check(chooses() && !dark(), "the choice is not seen");
    for (const std::uint32_t stage : {1u, 2u, 0xFFFFu}) {
        Game::Put(machine, 0x58, stage);
        Check(!chooses(), "first person stays into a stage that waits for the notices");
        Check(dark() == (stage == 1), "only the stage behind the choice is black");
    }
    Game::Put(machine, 0x58, 0u);
    Game::Put(game.states, 0x160, std::uint64_t{0x200});
    Check(!chooses() && !dark(), "a player in his body passes for one on the way back");
    Game::Put(game.states, 0x160, std::uint64_t{1} << 10);
    Game::Put(machine, 0, std::uintptr_t{1});
    Check(!chooses(), "another object is read as the way back");
}

void CallNothingLeftInPlayOrInAMenu() {
    Game play;
    play.Global(0x62473F8, 0);  // as in every return of run S026
    Check(!play.Drawn() && Has(play.Line(), "menus drawn -1 of -1") && Has(play.Line(), "pictures kept by -1/0"), play.Line().c_str());
    Game open, closing;
    Game::Put(open.root, 0x18, std::uint8_t{1});
    Game::Put(closing.root, 0x50, std::int32_t{1});
    Check(!open.Drawn() && !closing.Drawn(), "an open menu passes for one that is left");
}

void SayNothingOfAnotherBuild() {
    Game game;
    Game::Put(game.page, 0, std::uintptr_t{1});
    Check(Has(game.Line(), "no loading page"), "another object is read as the loading page");
    Game::Put(game.menus, 0x19CC, std::int32_t{0x7fffffff});
    Check(Has(game.Line(), "no loading page"), "a table of any size is searched");
    Game::Put(game.root, 0, std::uintptr_t{1});
    Check(game.Line().empty() && !game.Drawn(), "another object is read as the root menu");
    game.ui = 0;
    Check(game.Line().empty() && decima::MenusLeft(nullptr).empty(), "a missing menu is read");
    Check(!game.Drawn() && !decima::MenusDrawn(nullptr), "a missing menu counts as drawn");
}

}  // namespace

int main() {
    NameAPageLeftOverTheGame();
    NameWhatKeepsAMenuFromOpening();
    NameWhatTheReturnToTheBodyWaitsFor();
    GiveTheEyesBackAfterTheChoice();
    CallNothingLeftInPlayOrInAMenu();
    SayNothingOfAnotherBuild();
    return 0;
}
