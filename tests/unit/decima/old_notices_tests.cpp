// The notices that waited behind first person, over a stand-in of the executable's image with only its globals written.
#include "decima/old_notices.h"

#include <windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "old notices: %s\n", why);
    std::exit(1);
}

struct Game {
    std::byte* image = static_cast<std::byte*>(VirtualAlloc(nullptr, 0xA1E0000, MEM_RESERVE, PAGE_NOACCESS));
    std::array<std::byte, 0x1000> log{};
    std::array<std::byte, 0x200> states{}, parts{};

    static std::uintptr_t Address(auto& bytes) { return reinterpret_cast<std::uintptr_t>(bytes.data()); }
    static void Put(auto& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
    std::uintptr_t base() const { return reinterpret_cast<std::uintptr_t>(image); }
    void Global(std::size_t at, std::uintptr_t value) {
        Check(VirtualAlloc(image + at, sizeof value, MEM_COMMIT, PAGE_READWRITE) != nullptr, "a page of the image");
        std::memcpy(image + at, &value, sizeof value);
    }
    Game() {
        Global(0x623E4C0, Address(states));
        Global(0xA1DED00, Address(parts));
        Put(parts, 0x10, Address(log));
        Put(log, 0, base() + 0x32E9A08);
    }
    ~Game() { VirtualFree(image, 0, MEM_RELEASE); }

    void State(int bit) { Put(states, 0x160, bit < 0 ? 0 : std::uint64_t{1} << bit); }
    void Make(std::uint32_t number, std::uint32_t flags = 1, std::uint8_t urgency = 0) {
        const auto at = 0x30 + number % 100 * 0x28;
        Put(log, at + 0xC, number);
        Put(log, at + 0x10, urgency);
        Put(log, at + 0x1C, flags);
        Put(log, 0xFD0, number + 1);
    }
    std::uint32_t Flags(std::uint32_t number) const {
        std::uint32_t flags = 0;
        std::memcpy(&flags, log.data() + 0x30 + number % 100 * 0x28 + 0x1C, sizeof flags);
        return flags;
    }
    SRWLOCK* lock() { return reinterpret_cast<SRWLOCK*>(log.data() + 0xFD8); }
};

void GiveUpWhatWaitedWhenHeGoesDown() {
    for (const int down : {10, 15, 41, 42}) {
        Game game;
        decima::OldNotices old;
        for (std::uint32_t number = 0; number < 14; ++number) game.Make(number, number < 5 ? 7u : 1u);
        Check(old.Follow(game.base()) == 0 && game.Flags(13) == 1, "in play the notices keep waiting");
        game.State(down);
        Check(old.Follow(game.base()) == 9, "nine of them waited");
        Check(game.Flags(13) == 7 && game.Flags(5) == 7 && game.Flags(0) == 7, "begun and over, as the game marks them, so that his list keeps them");
        Check(game.Flags(14) == 0, "an empty place is no notice");
        game.Make(14);
        Check(old.Follow(game.base()) == 0 && game.Flags(14) == 1, "what the game says after that is still shown");
        game.State(-1);
        old.Follow(game.base());
        game.State(down);
        Check(old.Follow(game.base()) == 1 && game.Flags(14) == 7, "until the next time");
        Check(TryAcquireSRWLockExclusive(game.lock()), "the game's lock is given back");
        ReleaseSRWLockExclusive(game.lock());
    }
}

void LeaveTheRestAlone() {
    Game game;
    decima::OldNotices old;
    game.Make(0, 1, 2), game.Make(1, 9), game.Make(2, 3), game.Make(3, 0), game.Make(4);
    game.State(41);
    Check(old.Follow(game.base()) == 0 && game.Flags(4) == 1, "without the moment he went down nothing is old");
    game.State(-1);
    old.Follow(game.base());
    game.State(6);
    Check(old.Follow(game.base()) == 0, "a scene in play is no death");
    game.State(41);
    const auto table = game.base() + 0x32E9A08;
    Game::Put(game.log, 0, std::uintptr_t{1});
    Check(old.Follow(game.base()) == 0 && game.Flags(4) == 1, "another object is written to");
    Game::Put(game.log, 0, table);
    AcquireSRWLockShared(game.lock());
    Check(old.Follow(game.base()) == 0 && game.Flags(4) == 1, "written to while the game reads them");
    ReleaseSRWLockShared(game.lock());
    Check(old.Follow(game.base()) == 2 && game.Flags(4) == 7 && game.Flags(2) == 7, "the next time it is free");
    Check(game.Flags(0) == 1, "an urgent one waits on");
    Check(game.Flags(1) == 9, "one that has yet to tell the game that it was shown waits on");
    Check(game.Flags(3) == 0, "one that the game has dropped stays dropped");
}

// The game tells its other parts of a notice in the same step in which it marks it as begun.
void GiveUpThoseThatTellOnceTheyHaveTold() {
    Game game;
    decima::OldNotices old;
    game.Make(0, 11), game.Make(1, 11, 2), game.Make(2, 9), game.Make(3, 9), game.Make(4, 9, 2);
    old.Follow(game.base());
    game.State(41);
    Check(old.Follow(game.base()) == 1 && game.Flags(0) == 15, "one that has told is given up with the others");
    Check(game.Flags(1) == 11 && game.Flags(2) == 9, "an urgent one waits on, and so does one that has not told yet");
    game.Make(5, 9);
    game.Make(2, 11), game.Make(5, 11), game.Make(4, 11, 2), game.Make(5, 11);
    game.State(10);
    AcquireSRWLockShared(game.lock());
    Check(old.Follow(game.base()) == 0 && game.Flags(2) == 11, "written to while the game reads them");
    ReleaseSRWLockShared(game.lock());
    Check(old.Follow(game.base()) == 1 && game.Flags(2) == 15, "on the way back it begins, so it has told, and is given up");
    Check(game.Flags(4) == 11 && game.Flags(5) == 11, "an urgent one is shown, and so is what the game said after the fall");
    game.Make(6, 3);
    Check(old.Follow(game.base()) == 0 && game.Flags(6) == 3 && game.Flags(3) == 9, "the others go on waiting");
    game.State(-1);
    game.Make(3, 11);
    Check(old.Follow(game.base()) == 0 && game.Flags(3) == 11, "once he stands again it is shown like any other");
    game.State(41);
    game.Make(7);
    Check(old.Follow(game.base()) == 4 && game.Flags(3) == 15 && game.Flags(5) == 15 && game.Flags(7) == 7, "until the next time");
}

}  // namespace

int main() {
    GiveUpWhatWaitedWhenHeGoesDown();
    LeaveTheRestAlone();
    GiveUpThoseThatTellOnceTheyHaveTold();
    return 0;
}
