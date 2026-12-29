// The pointer in the game's own menus (issue 159). The game asks Windows for it once a frame (0xD26C50), keeps it in its input
// (+0x4EC) and copies it into its mouse in pixels of the window (0x213A820). The menus test that place against their items, but
// only while the last device used was the mouse or the keyboard. With a controller the mouse holds zeros and nothing lies under it.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// The menus' own mouse, the system of their input, and an EMenuInputFunction: 16 the click, 19 the pointer over an item.
using MenuMouseTest = bool(void* menu_mouse, void* system, int function);
inline constexpr int kMouseOver = 19;
inline constexpr Signature kMenuMouseTest{
    "Menu mouse test", "48 89 5C 24 18 48 89 54 24 10 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 F0"};
// It finds the items under the pointer and tells them so.
inline constexpr Signature kMenuHover{
    "Menu hover", "48 89 5C 24 08 4C 89 4C 24 20 4C 89 44 24 18 48 89 54 24 10 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E1"};

struct MenuMousePlaces {
    std::uintptr_t pages = 0, input = 0;       // where the game keeps the pointers to its menus and to its input
    std::uintptr_t mouse_used = 0, pad_used = 0;  // one byte each: the kind of device that was used last
};

struct MenuMouse {
    std::array<std::int32_t, 2> at{};  // in pixels of the window
    void* window = nullptr;
    bool present = false, mouse_used = false, pad_used = false;
    int over = 0;             // how many items lie under it
    std::uint32_t first = 0;  // tells the first of them from others, while the page stays open
};

std::optional<MenuMousePlaces> ResolveMenuMouse(const void* test, const void* hover) noexcept;
std::optional<MenuMouse> ReadMenuMouse(const MenuMousePlaces& places) noexcept;

// While it lives the menus take the mouse as the last device and find it at this place. Then all is as it was: the pictures of the
// buttons and the vibration follow the same two bytes, so it may live only around one test. On the thread that runs the test.
class MenuPointer {
public:
    MenuPointer(const MenuMousePlaces& places, std::array<std::int32_t, 2> at) noexcept;
    ~MenuPointer();
    MenuPointer(const MenuPointer&) = delete;
    MenuPointer& operator=(const MenuPointer&) = delete;
    bool points() const noexcept { return mouse_ != 0; }

private:
    struct State {
        std::array<std::int32_t, 2> at{};
        std::uint8_t present = 0, mouse_used = 0, pad_used = 0;
    };
    void Put(const State& state) const noexcept;

    MenuMousePlaces places_;
    std::uintptr_t mouse_ = 0, sample_ = 0;
    State before_;
};

}  // namespace decima
