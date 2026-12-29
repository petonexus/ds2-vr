// The game's prompts and markings under its forced first person, in a stand-in for the game's memory.
#include "decima/forced_interface.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "forced interface: %s\n", why);
    std::exit(1);
}

using Address = std::uintptr_t;
constexpr std::uint64_t Bit(unsigned sequence) { return 1ull << sequence; }
constexpr unsigned kMenu = 12, kWheel = 28, kForced = 33, kZipline = 34, kNoCompass = 36, kCompass = 37, kPrivateRoom = 40, kEvents = 45;

// The game writes 2 in the words of the parts that a sequence leaves out, and clears it in the others (0x1469740).
struct Game {
    template <std::size_t N>
    struct Part {
        alignas(8) std::array<std::byte, N> bytes{};
        std::array<std::uint32_t, 4> words{};
        void Put(std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
        Address at() const { return reinterpret_cast<Address>(bytes.data()); }
        void Make(Address table, int pieces) {
            Put(0, table);
            Put(0x10, pieces);
            Put(0x18, reinterpret_cast<Address>(words.data()));
        }
    };
    Part<0x800> icons, room;
    Part<0x200> markers, compass, sequence;
    Part<0x1000> notices;
    Part<0x100> screens, parts;
    Address screens_at = screens.at(), parts_at = parts.at();
    decima::ForcedTables tables{reinterpret_cast<Address>(&screens_at), reinterpret_cast<Address>(&parts_at), 0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
    std::uint64_t active = 0;
    int applied = 0;
    int open = 0;  // frames that the compass has been opening or open

    Game() {
        icons.Make(tables.icons, 1);
        room.Make(tables.room_marks, 1);
        markers.Make(tables.markers, 3);
        compass.Make(tables.compass, 1);
        notices.Make(tables.notices, 1);
        sequence.Put(0, tables.sequence);
        screens.Put(0x80, sequence.at());
        parts.Put(0x10, notices.at());
        parts.Put(0x18, icons.at());
        parts.Put(0x20, room.at());
        parts.Put(0x28, markers.at());
        parts.Put(0x40, compass.at());
        Run(Bit(kForced));
    }
    // The game's own table, for the sequences used here: only the default one and the zipline show everything.
    void Run(std::uint64_t now) {
        active = now;
        sequence.Put(0x10, now);
        unsigned lowest = 0;
        for (unsigned i = 58; i > 2; --i) if (now & Bit(i)) lowest = i;
        const auto set = [](std::uint32_t& word, bool hide) { word = hide ? word | 2 : word & ~2u; };
        set(icons.words[0], lowest != 0 && lowest != kZipline && lowest != kPrivateRoom);
        for (int i = 0; i < 3; ++i) set(markers.words[i], lowest != 0 && lowest != kZipline);
        set(compass.words[0], lowest != 0 && lowest != kZipline);
        // The forced view takes the notices out in another way than it hides the rest: mode 1, and not 2, of 0x145EAF0.
        const bool gone = lowest == kForced;
        notices.words[0] = notices.words[0] & ~3u | (gone ? 1 : lowest == kMenu || lowest == kWheel ? 2 : 0);
        set(room.words[0], lowest != kPrivateRoom);
    }
    // The game's own function, which reads the set where it stands.
    void Apply() {
        std::uint64_t now = 0;
        std::memcpy(&now, sequence.bytes.data() + 0x10, sizeof now);
        ++applied;
        Run(now);
    }
    std::uint64_t set() const {
        std::uint64_t now = 0;
        std::memcpy(&now, sequence.bytes.data() + 0x10, sizeof now);
        return now;
    }
    void Notice(bool up) { notices.Put(0xFEA, std::uint8_t(up)); }
    // The compass's own logic (0x164B770): in mode 1 it opens, and says so with a sequence of its own (0x164C330).
    void Compass() {
        const bool on = mode() == 1 && !(compass.words[0] & 2);
        open = on ? open + 1 : 0;
        if (on != bool(active & Bit(kCompass))) Run(active ^ Bit(kCompass));
    }
    void Prompts(unsigned count) { for (unsigned i = 0; i < 8; ++i) icons.Put(0xB4 + i * 0xB8, std::uint8_t(i < count)); }
    std::uint8_t mode() const { return static_cast<std::uint8_t>(compass.bytes[0x28]); }
    void SetMode(std::uint8_t value) { compass.Put(0x28, value); }
    bool icons_hidden() const { return icons.words[0] & 2; }
    bool room_hidden() const { return room.words[0] & 2; }
    bool marks_hidden() const { return markers.words[0] & markers.words[1] & markers.words[2] & compass.words[0] & 2; }
    bool marks_shown() const { return !((markers.words[0] | markers.words[1] | markers.words[2] | compass.words[0]) & 2); }
};

void Prompts() {
    Game game;
    decima::ForcedInterface view;
    game.Prompts(2);
    Check(game.icons_hidden() && game.marks_hidden(), "the stand-in hides what the game hides in its forced view");
    const auto seen = view.Follow(game.tables, true, false);
    Check(seen.read && seen.forced && seen.icons && !seen.marks && seen.prompts == 2, "the state says what was found");
    Check(!game.icons_hidden(), "the game's own prompt is on in the forced first person");
    Check(game.marks_hidden() && !game.mode(), "and nothing else came with it");

    game.Run(Bit(kForced));  // the game applies the table again, for any reason
    Check(game.icons_hidden() && view.Follow(game.tables, true, false).icons && !game.icons_hidden(), "it comes back in the next frame");
    Check(view.Follow(game.tables, false, false).forced && game.icons_hidden(), "a panel over the world gives the game's choice back");
    Check(!view.Follow(game.tables, false, false).icons && game.icons_hidden(), "once");
}

void OthersDecide() {
    for (const auto other : {kMenu, kWheel}) {
        Game game;
        decima::ForcedInterface view;
        view.Follow(game.tables, true, true);
        game.Run(Bit(kForced) | Bit(other));
        const auto seen = view.Follow(game.tables, true, true);
        Check(!seen.icons && !seen.marks && game.icons_hidden() && game.marks_hidden(), "a menu or a wheel hides what it hides");
        Check(!game.mode(), "and the compass is not left on under it");
        game.Run(Bit(kForced));
        Check(view.Follow(game.tables, true, false).icons && !game.icons_hidden() && game.marks_hidden(), "after it, only the prompt is back");
    }
    for (const auto after : {kNoCompass, kEvents, 39u, 41u, 42u, 43u, 47u})
        Check(!decima::ForcedCoversIcons(Bit(kForced) | Bit(after)), "without the forced view these would hide the prompt too");
    for (const auto after : {kZipline, kCompass, 48u, 54u, 55u, 56u, 57u, 58u})
        Check(decima::ForcedCoversIcons(Bit(kForced) | Bit(after)) && decima::ForcedCoversMarks(Bit(kForced) | Bit(after)),
              "these would show both, a mounted gun and a sight too");
    for (const auto after : {kNoCompass, 38u, 39u, kPrivateRoom, 41u, 42u, 43u, kEvents, 46u, 51u})
        Check(!decima::ForcedCoversMarks(Bit(kForced) | Bit(after)) && !decima::ForcedCoversMarks(Bit(kForced) | Bit(after) | Bit(58)),
              "without the forced view these would hide the markings");
    Check(!decima::ForcedCoversMarks(Bit(kForced) | Bit(kMenu)) && !decima::ForcedCoversMarks(Bit(kCompass)), "and so does a menu");
    Check(decima::ForcedCoversIcons(Bit(kForced) | 7) && decima::ForcedCoversMarks(Bit(kForced) | 7 | Bit(60)), "bits that never decide");
    Check(!decima::ForcedCoversIcons(0) && !decima::ForcedCoversMarks(0) && !decima::ForcedCoversIcons(Bit(kZipline)), "no forced view");
}

void Marks() {
    Game game;
    decima::ForcedInterface view;
    Check(view.Follow(game.tables, true, true).marks && game.marks_shown() && game.mode() == 1, "the hand at the ear: markers and compass");
    for (int frame = 0; frame < 600; ++frame) view.Follow(game.tables, true, true);
    Check(game.marks_shown() && game.mode() == 1, "for as long as it rests there");
    Check(!view.Follow(game.tables, true, false).marks && game.marks_hidden() && !game.mode(), "the hand leaves and they go");
    Check(!game.icons_hidden(), "the prompt stays");

    view.Follow(game.tables, true, true);
    game.SetMode(3);  // a scripted moment took the compass
    Check(!view.Follow(game.tables, true, true).marks && game.mode() == 3, "another use of the compass is not touched");
    Check(game.marks_hidden(), "and the markings go back to the game");
}

// In his session of 2026-12-21 the markings were on in 3 of the 14 samples with the hand at the ear: the compass that the mod
// opened raised a sequence, and the mod took it for somebody else's and closed it again, every other frame.
void CompassOpens() {
    Game game;
    decima::ForcedInterface view;
    constexpr int kOpening = 40;  // frames
    for (int frame = 0; frame < 300; ++frame) {
        Check(view.Follow(game.tables, true, true).marks && game.marks_shown(), "the markings stay while the compass opens");
        game.Compass();
        Check(game.open == frame + 1, "and it opens once, to the end");
    }
    Check(game.open > kOpening && game.active == (Bit(kForced) | Bit(kCompass)), "with the sequence of the game's own compass");
    view.Follow(game.tables, true, false);
    game.Compass();
    Check(game.active == Bit(kForced) && !game.mode() && game.marks_hidden(), "the hand leaves and the game closes it");

    for (int frame = 0; frame < 60; ++frame) {
        view.Follow(game.tables, true, true);
        game.Compass();
    }
    game.Run(game.active | Bit(kWheel));  // the wheel opens with the hand still there
    Check(!view.Follow(game.tables, true, true).marks && game.marks_hidden() && !game.mode(), "a wheel takes the view back");
    game.Compass();
    game.Run(Bit(kForced));
    Check(view.Follow(game.tables, true, true).marks && game.marks_shown() && game.mode() == 1, "and after it they return");

    game.Compass();
    game.Run(0);  // the player's own first person takes over with the compass open
    game.SetMode(1);
    game.Compass();
    Check(!view.Follow(game.tables, true, true).marks && game.mode() == 1 && game.active == Bit(kCompass), "that compass is the game's");
}

// While they are out their clock stands, and all that come in first person wait in line (issue 114).
void NoticesGoOn() {
    Game game;
    game.notices.words[0] |= 0x40;  // a mark of the game's own beside them
    decima::ForcedInterface view;
    Check((game.notices.words[0] & 3) == 1, "the stand-in takes the notices out as the game does in its forced view");
    Check(!view.Follow(game.tables, true, true).notices && (game.notices.words[0] & 3) == 1, "nobody asked for them");
    Check(!view.Follow(game.tables, true, false, true).notices && game.notices.words[0] == 0x40, "asked for, they go on, with none up yet");
    game.Notice(true);
    Check(view.Follow(game.tables, true, false, true).notices, "one is up");
    game.Run(Bit(kForced));  // the game applies the table again, for any reason
    Check((game.notices.words[0] & 3) == 1 && view.Follow(game.tables, true, false, true).notices && game.notices.words[0] == 0x40,
          "they come back in the next frame");
    Check(!view.Follow(game.tables, true, false).notices && game.notices.words[0] == 0x41, "no longer asked for, they are out as before");
    game.notices.words[0] = 0;
    view.Follow(game.tables, true, false);
    Check(!game.notices.words[0], "once");

    for (const auto other : {kMenu, kWheel}) {
        game.Run(Bit(kForced));
        view.Follow(game.tables, true, false, true);
        game.Run(Bit(kForced) | Bit(other));
        Check(!view.Follow(game.tables, true, false, true).notices && (game.notices.words[0] & 3) == 2, "a menu or a wheel hides them its own way");
    }
    game.Run(Bit(kForced));
    view.Follow(game.tables, true, false, true);
    game.Run(0);
    Check(!view.Follow(game.tables, true, false, true).notices && !(game.notices.words[0] & 3), "without the forced view they are the game's");
    for (const auto after : {kNoCompass, 38u, 39u, 41u, 42u, 43u, kEvents, 47u})
        Check(!decima::ForcedCoversNotices(Bit(kForced) | Bit(after)), "without the forced view these would leave the notices out too");
    for (const auto after : {kZipline, kCompass, kPrivateRoom, 48u, 58u})
        Check(decima::ForcedCoversNotices(Bit(kForced) | Bit(after)), "these would show them");

    game.Run(Bit(kForced));
    game.notices.Put(0, Address{0x99});
    const auto seen = view.Follow(game.tables, true, false, true);
    Check(seen.icons && !seen.notices && (game.notices.words[0] & 3) == 1, "another type where the notices should be leaves the rest as it was");
}

// The names over what the sensor found are markers. The compass is no part of them.
void NamesWithoutCompass() {
    Game game;
    decima::ForcedInterface view;
    const auto names = [&] { return !((game.markers.words[0] | game.markers.words[1] | game.markers.words[2]) & 2); };
    Check(view.Follow(game.tables, true, true, false, false).marks && names(), "the names come");
    Check((game.compass.words[0] & 2) && !game.mode(), "and the compass stays away");
    Check(view.Follow(game.tables, true, true).marks && game.marks_shown() && game.mode() == 1, "the hand at the ear meanwhile: all of it");
    Check(view.Follow(game.tables, true, true, false, false).marks && names() && (game.compass.words[0] & 2) && !game.mode(),
          "the hand leaves: the names stay until their time is over");
    Check(!view.Follow(game.tables, true, false).marks && game.marks_hidden(), "and then they go too");
}

// The mod lets go of the view: the game's module clears the sequence and sets each part for itself.
void ViewEnds() {
    Game game;
    decima::ForcedInterface view;
    view.Follow(game.tables, true, true);
    game.Run(0);
    game.SetMode(1);  // the player's own first person has the compass on
    const auto seen = view.Follow(game.tables, true, false);
    Check(seen.read && !seen.forced && !seen.icons && game.mode() == 1 && !game.icons_hidden() && game.marks_shown(),
          "nothing of the game's own first person is changed");
    game.Run(Bit(kForced));
    view.Follow(game.tables, false, false);
    Check(game.icons_hidden() && game.marks_hidden() && game.mode() == 1, "and an old loan is not returned in a later view");
}

Game* g_running = nullptr;
void Apply(void* sequence) {
    Check(reinterpret_cast<Address>(sequence) == g_running->sequence.at(), "the game puts the parts of its own sequences");
    g_running->Apply();
}

void Room() {
    Game game;
    g_running = &game;
    decima::ForcedInterface view;
    constexpr auto kBoth = Bit(kForced) | Bit(kPrivateRoom);
    game.Run(kBoth);
    Check(game.room_hidden(), "the forced view hides the marks of the room");
    for (int frame = 0; frame < 100; ++frame) {
        view.Follow(game.tables, true, false);
        Check(view.ShowRoom(game.tables, Apply, true) && !game.room_hidden(), "the room's own interface is back");
        Check(game.set() == kBoth, "with the forced view still running, so the game does not hide it again in the next frame");
    }
    Check(game.applied == 1, "put once, not in each frame");
    Check(game.marks_hidden() && !game.icons_hidden(), "and nothing that the room does not show by itself");
    game.Run(kBoth | Bit(60));  // the game puts the parts again, for any reason
    Check(game.room_hidden() && view.ShowRoom(game.tables, Apply, true) && !game.room_hidden() && game.applied == 2, "it comes back");
    game.Run(kBoth);
    Check(view.ShowRoom(game.tables, Apply, true) && !game.room_hidden(), "also when the set is the one of before");
    game.Run(kBoth);
    Check(view.ShowRoom(game.tables, Apply, true) && !game.room_hidden() && game.applied == 4, "and when only the parts changed");

    game.Run(kBoth | Bit(kMenu));
    const int before = game.applied;
    Check(!view.ShowRoom(game.tables, Apply, true) && game.applied == before && game.room_hidden(), "a menu hides what it hides");
    game.Run(kBoth);
    Check(view.ShowRoom(game.tables, Apply, true) && !game.room_hidden(), "after it the room is back");
    Check(!view.ShowRoom(game.tables, Apply, false) && game.room_hidden() && game.set() == kBoth, "something was chosen: the game's own choice again");
    const int after = game.applied;
    Check(!view.ShowRoom(game.tables, Apply, false) && game.applied == after, "once");

    view.ShowRoom(game.tables, Apply, true);
    game.Run(Bit(kPrivateRoom));  // the mod let go of the view, and the game cleared the sequence and put the parts
    const int ended = game.applied;
    Check(!view.ShowRoom(game.tables, Apply, false) && game.applied == ended && !game.room_hidden(), "without the forced view nothing is left to undo");
    game.Run(kBoth);
    Check(!view.ShowRoom(game.tables, nullptr, true) && game.room_hidden(), "a build whose function was not found keeps its marks hidden");
    game.room.Put(0, Address{0x99});
    Check(!view.ShowRoom(game.tables, Apply, true) && game.applied == ended && game.room_hidden(), "nor is another type touched");
}

void Refusals() {
    const auto refuses = [](auto damage, const char* why) {
        Game game;
        damage(game);
        const auto icons = game.icons.words, markers = game.markers.words;
        decima::ForcedInterface view;
        const auto seen = view.Follow(game.tables, true, true);
        Check(!seen.icons && game.icons.words == icons && !seen.marks && game.markers.words == markers && !game.mode(), why);
    };
    refuses([](Game& g) { g.screens_at = 0; }, "no screens yet");
    refuses([](Game& g) { g.parts_at = 8; }, "a pointer that cannot be read");
    refuses([](Game& g) { g.sequence.Put(0, Address{0x99}); }, "another type where the sequence should be");
    refuses([](Game& g) { g.icons.Put(0, Address{0x99}); }, "another type where the prompts should be");
    refuses([](Game& g) { g.compass.Put(0, Address{0x99}); }, "another type where the compass should be");
    refuses([](Game& g) { g.icons.Put(0x10, 0); g.markers.Put(0x10, 1); }, "fewer pieces than known");
    refuses([](Game& g) { g.icons.Put(0x18, Address{3}); g.markers.Put(0x18, Address{0}); }, "no words");
    Game game;
    game.icons.words[0] = 3;
    decima::ForcedInterface view;
    view.Follow(game.tables, true, false);
    Check(game.icons.words[0] == 3, "a part that the game took out for good stays out");
    Check(!decima::ResolveForcedTables(), "another program has none of this");
}

// The request as the game's first-person camera writes it at 0xE369AD to 0xE36B0B: the kind of pad, the action, the words.
void ZoomPrompt() {
    struct Request {
        std::uint8_t sent = 1, pad = 9;
        int action = 214, text = 0x75, before = -1;
    };
    const auto zoom = [](Request request) { return decima::IsZoomPrompt(&request); };
    Check(zoom({}) && zoom({.pad = 6}), "the zoom that the first person offers, on a pad or on the keyboard");
    Check(!zoom({.action = 213}) && !zoom({.action = 215}), "its neighbours are other actions");
    Check(!zoom({.text = 0x74}) && !zoom({.text = 0}) && !zoom({.text = -1}), "nor the same button with other words");
    Check(!zoom({.action = 0x75, .text = 214}), "nor the two the other way round");
    Check(!decima::IsZoomPrompt(nullptr) && !decima::IsZoomPrompt(reinterpret_cast<void*>(8)), "nor what cannot be read");
}

}  // namespace

int main() {
    Prompts();
    ZoomPrompt();
    CompassOpens();
    NoticesGoOn();
    NamesWithoutCompass();
    OthersDecide();
    Marks();
    ViewEnds();
    Room();
    Refusals();
    return 0;
}
