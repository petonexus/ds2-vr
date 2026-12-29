// The game's list of notices, in a stand-in for the game's memory.
#include "decima/notices.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "notices: %s\n", why);
    std::exit(1);
}

using Address = std::uintptr_t;

template <std::size_t N>
struct Part {
    alignas(8) std::array<std::byte, N> bytes{};
    void Put(std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
};

struct Game {
    Part<0x1000> notices;
    Part<0x40> call;
    Part<0x200> parts;
    Part<0x100> clock;
    Address parts_at = parts.at(), clock_at = clock.at();
    decima::NoticeTables tables{reinterpret_cast<Address>(&parts_at), reinterpret_cast<Address>(&clock_at), 0x10, 0x20};

    Game() {
        notices.Put(0, tables.notices);
        call.Put(0, tables.call);
        parts.Put(0x10, notices.at());
        parts.Put(0x150, call.at());
        clock.Put(0xD8, 123.5);
    }
    void Line(std::size_t slot, std::uint32_t order, float due, std::array<std::uint8_t, 3> kinds, std::uint32_t flags, std::uint32_t scenes) {
        const auto at = 0x30 + slot * 0x28;
        notices.Put(at, Address{1});  // the text: an address that nobody can read
        notices.Put(at + 0xC, order);
        notices.Put(at + 0x10, kinds);
        notices.Put(at + 0x14, due);
        notices.Put(at + 0x1C, flags);
        notices.Put(at + 0x20, scenes);
    }
    std::optional<core::NoticeList> Read() const { return decima::ReadNotices(tables); }
};

void TestLines() {
    Game game;
    game.notices.Put(0xFD0, std::uint32_t{103});
    game.Line(2, 102, 120.25f, {2, 0, 4}, 1, 1);
    game.Line(99, 99, 130, {0, 1, 0}, 9, 1);
    game.Line(5, 5, 90, {0, 1, 0}, 1 | 2 | 4, 1);
    const auto list = game.Read();
    Check(list && list->total == 103 && list->now == 123.5f && !list->calling, "the list and the clock");
    const auto &quake = list->lines[2], &mail = list->lines[99];
    Check(quake.shows && quake.order == 102 && quake.due == 120.25f && quake.urgency == 2 && quake.icon == 0 && quake.sound == 4,
          "a line has its number, its time and its kinds");
    Check(mail.shows && mail.order == 99 && mail.due == 130 && mail.icon == 1, "the last line of the ring is read too");
    Check(!list->lines[5].shows && !list->lines[6].shows, "a line that is over and a place without one do not show");
}

void TestScene() {
    Game game;
    game.notices.Put(0xFD0, std::uint32_t{2});
    game.Line(0, 0, 100, {0, 1, 0}, 1, 1);
    game.Line(1, 1, 100, {0, 1, 0}, 1, 1 | 1 << 11);
    game.notices.Put(0xFE8, std::uint8_t{11});
    const auto held = game.Read();
    Check(held && !held->lines[0].shows && held->lines[1].shows, "in a scene only the lines that it allows");
    game.notices.Put(0xFE8, std::uint8_t{0});
    Check(game.Read()->lines[0].shows, "and all of them after it");
    game.notices.Put(0xFE8, std::uint8_t{18});
    Check(!game.Read(), "a scene that the game does not have");
}

void TestCall() {
    Game game;
    game.call.Put(0x38, std::uint8_t{1});
    Check(game.Read()->calling, "a call comes in");
    game.call.Put(0, Address{0x99});
    Check(game.Read() && !game.Read()->calling, "without the controller of the calls the notices are still read");
}

void TestDoubt() {
    Game game;
    Check(game.Read().has_value(), "as it should be");
    game.clock.Put(0xD8, std::numeric_limits<double>::quiet_NaN());
    Check(!game.Read(), "no clock, no notices");
    game.clock.Put(0xD8, 5.0);
    game.notices.Put(0, Address{0x99});
    Check(!game.Read(), "another object in the place of the controller");
    game.notices.Put(0, game.tables.notices);
    game.parts.Put(0x10, Address{0});
    Check(!game.Read(), "no controller");
    game.parts_at = 0;
    Check(!game.Read(), "no interface at all");
    Check(!decima::ResolveNoticeTables(), "another program has none of this");
}

}  // namespace

int main() {
    TestLines();
    TestScene();
    TestCall();
    TestDoubt();
    return 0;
}
