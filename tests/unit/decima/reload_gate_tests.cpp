#include "decima/reload_gate.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

namespace {
using namespace decima;
using Block = std::vector<std::byte>;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "reload gate: %s\n", why);
    std::exit(1);
}

void Put(Block& block, std::size_t offset, const auto& value) {
    Check(offset + sizeof value <= block.size(), "the fixture owns the field");
    std::memcpy(block.data() + offset, &value, sizeof value);
}

template <typename T>
T Get(const Block& block, std::size_t offset) {
    T value{};
    std::memcpy(&value, block.data() + offset, sizeof value);
    return value;
}

std::uintptr_t At(const Block& block) { return reinterpret_cast<std::uintptr_t>(block.data()); }

struct Fixture {
    static constexpr GunTables kTables{0x100, 0x200};
    Block player = Block(0x5700), controller = Block(0x73B0), parent = Block(0x110), plugin = Block(0x150);
    Block gun = Block(0x2600), parameters = Block(0x200), state = Block(0x200), input = Block(0x7400);

    Fixture() {
        Put(player, 0x5658, At(controller));
        Put(controller, 0, kTables.controller);
        Put(controller, 0x73A0, At(parent));
        Put(parent, 0x108, At(plugin));
        Put(plugin, 0, kTables.attack);
        Put(plugin, 0x118, std::uint8_t{4});  // aiming
        Put(plugin, 0x148, At(gun) + 0x20);
        Put(gun, 0x2188, std::uint16_t{47});
        Put(gun, 0x2180, At(parameters));
        Put(parameters, 0x39, std::uint8_t{1});  // a firearm
        Put(parameters, 0x3A, std::uint8_t{1});  // an assault rifle
        Put(state, 0x190, At(plugin));
        Put(state, 0xA0, At(input));
    }
    std::uintptr_t Player() const { return At(player); }
    // What the game's own update does when the magazine ran dry: ask for state 8 in the plugin.
    void GameAsksToReload() { Put(plugin, 0x11A, std::uint16_t{8}); }
    std::uint16_t Requested() const { return Get<std::uint16_t>(plugin, 0x11A); }
};

}  // namespace

int main() {
    for (const auto detail : std::array<std::uint8_t, 7>{7, 8, 13, 14, 15, 16, 38}) {
        Fixture f;
        Put(f.parameters, 0x3A, detail);
        Check(!WatchReload(f.state.data(), f.Player(), Fixture::kTables),
              "handguns, launchers and turrets keep their automatic reload");
    }
    {
        // The second fire mode of a rifle: under the barrel there may be something that loads in another way.
        Fixture f;
        Block behavior(0x700), resource(0x100), magazine(0x120);
        Put(f.gun, 0x21C0, At(behavior));
        Put(behavior, 0x30, At(resource));
        Check(!HasOwnReload({At(f.gun), 4, 47}), "the first mode is told by the kind of gun alone");
        Put(f.gun, 0x21CC, std::uint32_t{1});
        Check(HasOwnReload({At(f.gun), 4, 47}) && !WatchReload(f.state.data(), f.Player(), Fixture::kTables),
              "a second mode without a magazine is the game's own business");
        Put(resource, 0x30, At(magazine));
        Check(HasOwnReload({At(f.gun), 4, 47}), "and so is one with something else in its place");
        Put(magazine, 0, reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x33B10E0);
        Check(!HasOwnReload({At(f.gun), 4, 47}), "one with a magazine is reloaded by hand");
    }
    {
        // A pistol loads by hand too: from a magazine of its own, or into the drum of the revolver.
        Fixture f;
        Block behavior(0x700), resource(0x100), magazine(0x120);
        const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        Put(f.parameters, 0x3A, std::uint8_t{7});
        Put(f.gun, 0x21C0, At(behavior));
        Put(behavior, 0, base + 0x33CAA90);
        Put(behavior, 0x30, At(resource));
        Put(resource, 0x30, At(magazine));
        Put(magazine, 0, base + 0x33B10E0);
        Check(HasOwnReload({At(f.gun), 4, 43}), "one of an unexpected type keeps the game's reload");
        Put(behavior, 0, base + 0x33CA7E0);
        Check(!HasOwnReload({At(f.gun), 4, 39}) && WatchReload(f.state.data(), f.Player(), Fixture::kTables),
              "a pistol with a magazine waits for the hand");
        Put(resource, 0x30, std::uintptr_t{0});
        Check(HasOwnReload({At(f.gun), 4, 39}), "one without does not");
        Put(behavior, 0, base + 0x33CBEE8);
        Check(!HasOwnReload({At(f.gun), 4, 43}), "the revolver needs none");
    }
    {
        Fixture f;
        Put(f.parameters, 0x3A, std::uint8_t{4});
        Check(WatchReload(f.state.data(), f.Player(), Fixture::kTables).has_value(),
              "a light machine gun still waits for manual reload");
    }
    {
        Fixture f;
        Put(f.plugin, 0x11A, std::uint16_t{4});
        const auto watch = WatchReload(f.state.data(), f.Player(), Fixture::kTables);
        Check(watch.has_value(), "an aimed firearm of the player is watched");
        Check(!RefuseReload(*watch), "no request, nothing to take back");
        f.GameAsksToReload();
        Check(RefuseReload(*watch) && f.Requested() == 4, "the game's own request for state 8 is taken back");
    }
    {
        Fixture f;
        Put(f.input, 0x2B8, std::uint32_t{1u << 28});
        Check(!WatchReload(f.state.data(), f.Player(), Fixture::kTables), "the reload input passes untouched");
        Put(f.input, 0x730C, std::uint32_t{1u << 28});
        Check(WatchReload(f.state.data(), f.Player(), Fixture::kTables).has_value(), "a locked input is not a press");
    }
    {
        Fixture f;
        Put(f.plugin, 0x11A, std::uint16_t{8});
        Check(!WatchReload(f.state.data(), f.Player(), Fixture::kTables), "a reload already under way is left alone");
    }
    // Ready, firing from ready, aiming, and firing while aiming, where an automatic gun asks with the trigger still down.
    for (const auto [running, next] : {std::pair{2, 2}, {3, 2}, {4, 4}, {6, 4}}) {
        Fixture f;
        Put(f.plugin, 0x118, std::uint8_t(running));
        Put(f.plugin, 0x11A, std::uint16_t(running));
        const auto watch = WatchReload(f.state.data(), f.Player(), Fixture::kTables);
        Check(watch && !RefuseReload(*watch) && f.Requested() == running, "a state that asks for nothing goes on");
        f.GameAsksToReload();
        Check(RefuseReload(*watch) && f.Requested() == next, "a last shot ends as any other shot does");
    }
    {
        Fixture f;
        Put(f.parameters, 0x39, std::uint8_t{2});
        Check(!WatchReload(f.state.data(), f.Player(), Fixture::kTables), "a throwable, tool or other item keeps its own rules");
        Fixture other;
        Put(other.state, 0x190, At(other.gun));
        Check(!WatchReload(other.state.data(), other.Player(), Fixture::kTables), "another plugin than the player's is not watched");
        Check(!WatchReload(nullptr, f.Player(), Fixture::kTables) && !WatchReload(f.state.data(), 0, Fixture::kTables),
              "no state or player, no watch");
    }
}
