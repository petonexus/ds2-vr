// Made-up memory of the game's menus and their mouse, in one block, so that the places inside the code reach the data.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

struct MenuGame {
    static constexpr std::size_t kHover = 0x200, kAsks = 0x500, kPages = 0x600, kInput = 0x608, kMouse = 0x610, kMouseUsed = 0x620,
                                 kPadUsed = 0x621, kDevice = 0xA00;
    std::vector<std::byte> bytes = std::vector<std::byte>(0x1000);

    MenuGame() {
        Refer(0x8C, {0x48, 0x8B, 0x05}, kPages), Refer(0xDD, {0x48, 0x8B, 0x0D}, kInput);
        Refer(kHover + 0x32, {0x44, 0x38, 0x35}, kPadUsed), Refer(kHover + 0x253, {0x44, 0x38, 0x35}, kMouseUsed);
        Refer(kAsks, {0x48, 0x8B, 0x05}, kMouse);
        Set(kPages, At(0x700)), Set(0x700 + 0xB8, At(0x800)), Set(0x800 + 0x10, At(0x900)), Set(0x900 + 0x18, At(kAsks));
        Set(kMouse, At(kDevice)), Set(kInput, At(0xB00)), Set(0xB00 + 0x10, std::uintptr_t{0x1234});
        Set(0x700 + 0xA0, At(0xC00)), Set(0xC00 + 0x38, At(0xD00)), Set(0xD00, std::uintptr_t{0x77});
        Set(kPadUsed, std::uint8_t{1});
        Set(kDevice + 0x68, std::uint8_t{1});  // the second of the two samples is the new one
        Set(kDevice + 8 + 0x20, std::array{5, 6});
    }
    std::uintptr_t At(std::size_t offset) const { return reinterpret_cast<std::uintptr_t>(bytes.data()) + offset; }
    const void* Code(std::size_t offset) const { return bytes.data() + offset; }
    void Set(std::size_t offset, const auto& value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
    template <class T>
    T Get(std::size_t offset) const {
        T value;
        std::memcpy(&value, bytes.data() + offset, sizeof value);
        return value;
    }
    void Refer(std::size_t at, std::array<std::uint8_t, 3> begins, std::size_t to) {
        Set(at, begins), Set(at + 3, static_cast<std::int32_t>(to) - static_cast<std::int32_t>(at) - 7);
    }
    std::array<int, 2> Pointer() const { return Get<std::array<int, 2>>(kDevice + 8 + 0x20); }
    // As a controller leaves it: the pad is the last device and the mouse is where it was.
    bool Untouched() const {
        return Pointer() == std::array{5, 6} && !Get<std::uint8_t>(kDevice + 0x6C) && !Get<std::uint8_t>(kMouseUsed) && Get<std::uint8_t>(kPadUsed) == 1;
    }
};

inline void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "menu mouse: %s\n", why);
    std::exit(1);
}
