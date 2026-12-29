// The player's inventory and selector as DS2.exe 1.10.89.0 lays them out, for the tests of the selector and of what it gives.
#pragma once

#include "core/ideas.h"
#include "decima/gun_select.h"
#include "decima/equipment_catalog.h"
#include "decima/gun_give.h"

#include <windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <vector>

namespace {
using namespace decima;
using Block = std::vector<std::byte>;
using Address = std::uintptr_t;

int failures = 0;
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "gun selector: %s\n", why);
    ++failures;
}

Address At(const Block& bytes) { return reinterpret_cast<Address>(bytes.data()); }
void Put(Block& bytes, std::size_t offset, const auto& value) {
    if (offset + sizeof value > bytes.size()) std::abort();
    std::memcpy(bytes.data() + offset, &value, sizeof value);
}

constexpr std::size_t Slot(unsigned i) { return 0xC0 + i * 0x40; }
void Pick(Block& inventory, unsigned i, bool picked) {
    Put(inventory, Slot(i) + 0x11, static_cast<std::uint8_t>(picked));
}
void Index(Block& inventory, unsigned i) {
    Put(inventory, 0x18C0, i);
    Put(inventory, 0x18C4, i);
}

struct Fixture {
    Block player = Block(0x5700), controller = Block(0x73B0), parent = Block(0x110), attack = Block(0x150);
    Block inventory = Block(0x1900), buttons = Block(0x294), global = Block(0x60), selector = Block(0x19800);
    Block commands{std::byte{0}, std::byte{1}, std::byte{1}, std::byte{0}};
    Block first = Block(0x2190), second = Block(0x2190), equipment = Block(0x2190), params = Block(0x200);
    Block firearm = Block(0x200);
    Address root = At(global);
    GunTables tables{0x100, 0x200, reinterpret_cast<Address>(&root)};
    HandState hands{{}, 1, {4}};  // on foot in first person
    GunSelector input;

    Fixture() {
        Put(player, 0x5658, At(controller));
        Put(controller, 0, tables.controller);
        Put(controller, 0x73A0, At(parent));
        Put(parent, 0x108, At(attack));
        Put(attack, 0, tables.attack);
        Put(attack, 0x68, At(inventory));
        Put(inventory, 0x60, At(buttons));
        Put(global, 0x58, At(selector));
        Put(params, 0x39, std::uint8_t{5});
        Put(first, 0x2180, At(params));
        Put(second, 0x2180, At(params));
        Put(first, 0x2188, std::uint16_t{123});
        Put(second, 0x2188, std::uint16_t{43});
        Put(inventory, Slot(1) + 0x20, At(equipment));  // no weapon parameters
        Put(inventory, Slot(2) + 0x20, At(first));
        Put(inventory, Slot(12) + 0x20, At(second));
        Pick(inventory, 0, true);
        Put(selector, 0x3A0 + 5, std::uint8_t{3});
        Row(2, 1, 123, 5);
        Row(12, 2, 43, 5);
    }
    static constexpr std::size_t Line(unsigned i) { return 0x3A0 + 0x1C8 + 0x118 * i; }
    void Row(std::uint8_t i, std::uint8_t u, std::uint16_t id, std::uint8_t category) {
        Put(selector, 0x3A0 + 7 + i, u);
        Put(selector, 0x3A0 + 0xE7 + u, i);
        Put(selector, Line(u) + 2, id);
        Put(selector, Line(u) + 4, category);
        Put(selector, Line(u) + 0x108, 1);
        Put(selector, Line(u) + 0x110, At(commands));
    }
    void Drawn(unsigned i, const Block& gun, std::uint8_t state = 2) {
        Pick(inventory, 0, false);
        Pick(inventory, i, true);
        Index(inventory, i);
        Put(attack, 0x118, state);
        Put(attack, 0x148, At(gun) + 0x20);
        hands.flags[3] = 4;  // ATTACK_MODE
    }
    void WithFirearm() {
        Put(firearm, 0x39, std::uint8_t{1});
        Put(second, 0x2180, At(firearm));
        Row(12, 2, 43, 1);
    }
    void Away() {
        Put(attack, 0x118, std::uint8_t{0});
        Put(attack, 0x148, Address{0});
        hands.flags[3] = 0;
    }
    bool Sample(unsigned press, bool active = true, bool advance = false) {
        Put(buttons, 0x288, (press & 1U) ? 0x800U : 0U);
        Put(buttons, 0x290, (press & 2U) ? 0x10000000U : 0U);
        return input.SelectOnPress(At(player), tables, active ? &hands : nullptr, advance);
    }
    void Refuse(const char* why) {
        const auto before = inventory;
        Check(!Sample(0) && !Sample(1) && inventory == before, why);
    }
    void Move(unsigned from, unsigned to, const char* why, bool advance = false) {
        auto expected = inventory;
        Pick(expected, from, false);
        Pick(expected, to, true);
        Index(expected, to);
        if (!to) Put(expected, 0x18C4, from);
        Check(!Sample(0) && Sample(2, true, advance) && inventory == expected && !Sample(3) && !Sample(1) && inventory == expected, why);
    }
};

}  // namespace
