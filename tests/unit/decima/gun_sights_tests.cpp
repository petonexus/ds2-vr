// The optics of a gun, on a gun laid out as the game's, with a function that shows and hides its parts as the game's does.
#include "decima/gun_sights.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

using Address = std::uintptr_t;

void Check(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "gun sights: %s\n", message);
    std::exit(1);
}

using Block = std::vector<std::byte>;
Address At(const Block& block) { return reinterpret_cast<Address>(block.data()); }
void Put(Block& block, std::size_t offset, auto value) {
    Check(offset + sizeof value <= block.size(), "field lies within the object");
    std::memcpy(block.data() + offset, &value, sizeof value);
}

constexpr std::uint32_t kMain = 0x7089CBF1, kIrons = 0x207105A7, kGlass = 0x5C0F1F69, kOptics = 0x5364765A;

struct Fixture;
Fixture* g_game;

struct Fixture {
    decima::MagazineTables tables{{21, 22, 23, {}}, 41, {}};
    Block weapon = Block(0x3000), behavior = Block(0x100), model = Block(0x100), resource = Block(0x100), parts = Block(5 * 0x30);
    std::array<std::uint32_t, 5> names{kMain, kGlass, kOptics, kIrons, 0x719F319A};
    decima::Gun gun{At(weapon), 4, 10};
    unsigned calls = 0;

    Fixture() {
        g_game = this;
        Put(weapon, 0, tables.ammo.weapon);
        Put(weapon, 0xD8, At(model));
        Put(behavior, 0x50, At(weapon));
        Put(model, 0x30, At(resource));
        Put(model, 0x58, At(parts));
        Put(resource, 0x88, static_cast<std::int32_t>(names.size()));
        Put(resource, 0x90, reinterpret_cast<Address>(names.data()));
        for (std::size_t i = 0; i < names.size(); ++i) Show(i, true);
        tables.calls.part = [](void* weapon, std::int32_t part, bool visible) {
            Check(reinterpret_cast<Address>(weapon) == At(g_game->weapon), "only that gun is asked");
            ++g_game->calls;
            g_game->Show(static_cast<std::size_t>(part), visible);
        };
    }
    void Show(std::size_t part, bool visible) { Put(parts, part * 0x30 + 0x2C, std::uint8_t{visible}); }
    bool Shown(std::size_t part) const { return parts[part * 0x30 + 0x2C] != std::byte{}; }
    std::uint64_t Hide() { return decima::HideOptics(behavior.data(), gun, tables); }
};

}  // namespace

int main() {
    {
        Fixture f;
        Check(f.Hide() == 0b10110 && !f.Shown(1) && !f.Shown(2) && !f.Shown(4), "the glass and both parts of the optic are hidden");
        Check(f.Shown(0) && f.Shown(3), "the gun and its iron sights stay");
        Check(f.Hide() == 0 && f.calls == 3, "nothing is asked again while they are hidden");
        f.Show(1, true);  // the game lights the glass when the gun is drawn
        Check(f.Hide() == 0b10 && !f.Shown(1), "and what the game shows again is hidden again");
    }
    {
        Fixture f;
        f.Show(4, false);  // the game keeps the optic of another level of this gun away
        const auto hidden = f.Hide();
        Check(hidden == 0b00110, "what the game itself hid is not the mod's");
        Check(decima::ShowOptics(f.gun, hidden, f.tables) && f.Shown(1) && f.Shown(2) && !f.Shown(4), "what was hidden comes back, and only that");
        Check(decima::ShowOptics(f.gun, hidden, f.tables) && f.calls == 4, "and is not asked for twice");
        f.Hide();
        Check(decima::ShowOptics(f.gun, ~0ull, f.tables) && f.Shown(4) && f.Shown(0) && f.Shown(3), "nothing but optics is ever touched");
        f.Hide();
        Put(f.model, 0x58, Address{0});
        Check(!decima::ShowOptics(f.gun, hidden, f.tables) && !f.Shown(1), "a model that is not ready is asked again later");
    }
    {
        Fixture f;
        Put(f.behavior, 0x50, At(f.weapon) + 8);
        Check(f.Hide() == 0, "someone else's gun is left alone");
        Put(f.behavior, 0x50, At(f.weapon));
        Put(f.weapon, 0, Address{99});
        Check(f.Hide() == 0, "and so is anything that is not the known type of weapon");
        Put(f.weapon, 0, f.tables.ammo.weapon);
        for (const std::int32_t count : {0, -1, 65}) {
            Put(f.resource, 0x88, count);
            Check(f.Hide() == 0, "a count that no gun has is no list");
        }
        Put(f.resource, 0x88, std::int32_t{5});
        Put(f.model, 0x58, Address{0});
        Check(f.Hide() == 0 && !decima::HideOptics(nullptr, f.gun, f.tables), "nor is a model that is not ready");
        Put(f.model, 0x58, At(f.parts));
        f.tables.calls.part = nullptr;
        Check(f.Hide() == 0 && f.calls == 0, "and nothing is called that was not found");
    }
    return 0;
}
