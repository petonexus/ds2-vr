// The buttons that the pause of a scene is read from, over a stand-in of the executable's image with only its globals written.
#include "decima/scene_pause.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scene pause: %s\n", why);
    std::exit(1);
}

struct Game {
    static constexpr std::size_t kImage = 0xA1E0000;
    std::byte* image = static_cast<std::byte*>(VirtualAlloc(nullptr, kImage, MEM_RESERVE, PAGE_NOACCESS));
    std::array<std::byte, 0x1B00> functions{};
    std::array<std::byte, 0x200> ui{}, parts{}, skip{};

    template <class Bytes, class Value>
    static void Put(Bytes& bytes, std::size_t at, Value value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
    void Global(std::size_t at, const void* value) {
        Check(VirtualAlloc(image + at, sizeof value, MEM_COMMIT, PAGE_READWRITE) != nullptr, "a page of the image");
        std::memcpy(image + at, &value, sizeof value);
    }
    std::uintptr_t base() const { return reinterpret_cast<std::uintptr_t>(image); }
    std::uint32_t Pressed() const {
        std::uint32_t word = 0;
        std::memcpy(&word, functions.data() + 0x19C0, sizeof word);
        return word;
    }
    Game() {
        Global(0x623EBF8, ui.data());
        Global(0xA1DED00, parts.data());
        Put(ui, 0xD8, functions.data());
        Put(parts, 0x180, skip.data());
    }
    ~Game() { VirtualFree(image, 0, MEM_RELEASE); }
};

// Back is bit 28 of that word, and bit 29 beside it is what a scene is skipped with.
void OnlyTheBackButton() {
    Game game;
    Game::Put(game.functions, 0x19C0, 0xB0000001u);
    {
        const decima::BackAside aside(decima::JustPressed(game.base()));
        Check(aside.took() && game.Pressed() == 0xA0000001u, "the back button alone is put aside");
        Game::Put(game.functions, 0x19C0, game.Pressed() | 2u);
    }
    Check(game.Pressed() == 0xB0000003u, "and is pressed again for whoever comes after, with what changed meanwhile");
    Game::Put(game.functions, 0x19C0, 0x20000000u);
    {
        const decima::BackAside aside(decima::JustPressed(game.base()));
        Check(!aside.took(), "one that was not pressed is none to put aside");
    }
    Check(game.Pressed() == 0x20000000u, "nor is it pressed by that");
    const decima::BackAside nothing(nullptr);
    Check(!nothing.took(), "without the table nothing happens");
    Game::Put(game.ui, 0xD8, std::uintptr_t{0});
    Check(!decima::JustPressed(game.base()), "as before the title");
}

void WhatTheGameReads() {
    Game game;
    auto now = decima::ReadScenePause(game.base());
    Check(now.menu_down == false && now.offered == false, "no button, and nothing to skip");
    Game::Put(game.functions, 0x1990, 1u << 28);
    Check(decima::ReadScenePause(game.base()).menu_down == false, "the back button is no menu button");
    for (const int bit : {30, 31}) {
        Game::Put(game.functions, 0x1990, 1u << bit);
        Check(decima::ReadScenePause(game.base()).menu_down == true, "both of the menu's functions are");
    }
    Game::Put(game.skip, 0x31, std::uint8_t{1});
    Check(decima::ReadScenePause(game.base()).offered == true, "a part to skip runs");
    Game::Put(game.skip, 0x31, std::uint8_t{0x40});
    Check(!decima::ReadScenePause(game.base()).offered, "another value says nothing");
    Game::Put(game.parts, 0x180, std::uintptr_t{0});
    now = decima::ReadScenePause(game.base());
    Check(!now.offered && now.menu_down == true, "nor does an interface without it");
    Game::Put(game.ui, 0xD8, std::uintptr_t{0});
    Check(!decima::ReadScenePause(game.base()).menu_down, "and without the table no button is known, up or down");
}

}  // namespace

int main() {
    OnlyTheBackButton();
    WhatTheGameReads();
    std::puts("scene pause: all passed");
}
