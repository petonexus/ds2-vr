#include "decima/last_bloom.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
using namespace decima::bloom;
using Rect = std::array<std::int32_t, 4>;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "last bloom: %s\n", why);
    std::exit(1);
}
void Put(void* base, std::size_t offset, const auto& value) { std::memcpy(static_cast<std::byte*>(base) + offset, &value, sizeof value); }

// A picture of 4000 x 1000 for two eyes that see 1.4 outwards and .8 inwards. Beside the left one the right one is drawn with a lens that reaches
// over both halves. Alone each has the left half, here with 1600 of its pixels drawn, or 2000.
struct Game {
    std::vector<std::byte> pass = std::vector<std::byte>(0x1000), record = std::vector<std::byte>(0xA60);
    std::array<std::int32_t, 2> target{2000, 500};
    std::uint32_t frame = 7;
    Memory memory;
    Place place{};
    float width = 4000;

    Found Draw(float left, float right, Rect part) {
        Put(pass.data(), 0x9D0, width), Put(pass.data(), 0x9D4, 1000.f);
        Put(record.data(), 0, frame), Put(record.data(), 0x70, left), Put(record.data(), 0x74, right), Put(record.data(), 0x200, part);
        return memory.Look(pass.data(), target.data(), record.data(), place);
    }
    Found Left(int wide = 2000) { return Draw(-1.4f, .8f, {0, 0, wide, wide / 2}); }
    Found Right(int wide = 2000) { return Draw(-.8f, 1.4f, {0, 0, wide, wide / 2}); }
    Found RightBeside() { return Draw(-3.f, 1.4f, {1998, 0, 4000, 1000}); }
    // Where a pixel of now is looked for, in pixels.
    bool Finds(float at, float there) const { return std::abs((at / width * place.way[0] + place.way[2]) * width - there) < .1f; }
};

// Straight ahead is at 1.4 / 2.2 of the left eye's picture and at .8 / 2.2 of the right one's.
void EyesInTurnFindEachOther() {
    Game game;
    Check(game.Left() == Found::Nowhere, "before the first there is none");
    ++game.frame;
    Check(game.Right(1600) == Found::Told && game.Finds(1600 * .8f / 2.2f, 2000 * 1.4f / 2.2f), "what is far is where the left eye had it");
    Check(std::abs(game.place.way[1] - 1.25f) < 1e-5f && game.place.way[3] == 0, "as high as it was then");
    Check(std::abs(game.place.range[0] - .0005f) < 1e-6f && std::abs(game.place.range[2] - .4995f) < 1e-6f && std::abs(game.place.range[3] - .998f) < 1e-6f, "and no farther than that picture went");
    ++game.frame;
    Check(game.Left() == Found::Told && game.Finds(2000 * 1.4f / 2.2f, 1600 * .8f / 2.2f), "and back");
    game.frame += 2;
    Check(game.Right() == Found::Nowhere, "a bloom two frames old is not the last one");
}

void TheChangeOfTheKindKeepsIt() {
    Game game;
    for (int i = 0; i < 3; ++i, ++game.frame) {
        const auto wanted = i ? Found::InPlace : Found::Nowhere;
        Check(game.RightBeside() == wanted && game.Left() == wanted, "with both eyes the game finds each by itself");
    }
    Check(game.Right() == Found::Told && game.Finds(2000 * .8f / 2.2f, 2000 + 2000 * .8f / 2.2f) && game.place.range[0] == .5f, "the right eye alone finds its own, from the other half");
    ++game.frame;
    Check(game.RightBeside() == Found::Told && game.Finds(2000 + 2000 * .8f / 2.2f, 2000 * .8f / 2.2f), "and beside the left one again, in the left half");
    Check(game.Left() == Found::Told && game.Finds(2000 * 1.4f / 2.2f, 2000 * .8f / 2.2f), "as the left one does, not the picture of the same frame");
    ++game.frame;
    Check(game.Left() == Found::InPlace, "the left one alone has it in place");
}

void WhatDoesNotFitIsLeftAlone() {
    Game game;
    game.Left(), ++game.frame, game.width = 5000;
    Check(game.Right() == Found::Nowhere, "a picture of another size holds nothing of it");
    ++game.frame, game.width = 1000;
    Check(game.Left() == Found::Nowhere, "nor one smaller than its part");
    game.width = 4000, game.Left(), game.memory.Reset(), ++game.frame;
    Check(game.Right() == Found::Nowhere, "a new session starts without one");
    Check(game.memory.Look(nullptr, game.target.data(), game.record.data(), game.place) == Found::Nowhere &&
              game.memory.Look(game.pass.data(), nullptr, game.record.data(), game.place) == Found::Nowhere &&
              game.memory.Look(game.pass.data(), game.target.data(), nullptr, game.place) == Found::Nowhere, "nor does anything without its parts");
}

struct Told {
    const void *block, *home;
    std::uint64_t name;
    unsigned count;
    std::array<float, 4> numbers;
};
std::vector<Told> g_told;
void Hear(const void* const* where, std::uint64_t name, unsigned count, const float* numbers) {
    g_told.push_back({where[0], where[1], name, count, {numbers[0], numbers[1], numbers[2], numbers[3]}});
}

void TheNumbersGoWhereTheGameWroteItsOwn() {
    std::vector<std::byte> pass(0x1000), blocks(0x40), home(0x80);
    const Place place{{.8f, .9f, -.1f, 0}, {.1f, .2f, .3f, .4f}};
    Check(!Tell(&Hear, pass.data(), place) && !Tell(nullptr, pass.data(), place) && !Tell(&Hear, nullptr, place), "a pass without its blocks is left alone");
    Put(pass.data(), 0x3F0, blocks.data()), Put(pass.data(), 0x7B8, std::uint64_t{0x140}), Put(pass.data(), 0x7C8, std::uint64_t{0x250}), Put(blocks.data(), 0, home.data());
    Check(Tell(&Hear, pass.data(), place) && g_told.size() == 2, "the range and the way");
    Check(g_told[0].block == blocks.data() + 2 * 8 && g_told[1].block == blocks.data() + 3 * 8 && g_told[1].home == home.data() + 0x70, "each in the block that its name says");
    Check(g_told[0].name == 0x140 && g_told[0].numbers == place.range && g_told[1].name == 0x250 && g_told[1].numbers == place.way && g_told[1].count == 4, "under the game's own names, all four");
}

void TheCallThatSetsThemIsRead() {
    std::vector<unsigned char> code(0x700);
    Check(!NumbersOf(code.data()) && !NumbersOf(nullptr), "other code has none");
    std::memcpy(code.data() + kSetNumbersCall - 5, kBeforeNumbers.data(), kBeforeNumbers.size()), Put(code.data(), kSetNumbersCall + 1, std::int32_t{-0xF0});
    Check(reinterpret_cast<const unsigned char*>(NumbersOf(code.data())) == code.data() + kSetNumbersCall + 5 - 0xF0, "the place that the call goes to");
}

}  // namespace

int main() {
    EyesInTurnFindEachOther();
    TheChangeOfTheKindKeepsIt();
    WhatDoesNotFitIsLeftAlone();
    TheNumbersGoWhereTheGameWroteItsOwn();
    TheCallThatSetsThemIsRead();
}
