// When a tap lets go of a rope, in a stand-in for the game's memory.
#include "decima/rope_release.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

using Block = std::vector<char>;
std::uintptr_t At(const Block& block) { return reinterpret_cast<std::uintptr_t>(block.data()); }
void Put(Block& block, std::size_t offset, auto value) { std::memcpy(block.data() + offset, &value, sizeof value); }
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "rope release: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    const decima::RopeTables tables{{101, 102, 103}, 104, 105};
    Block player(0x5700), controller(0x7580), parameters(0xCB0), actions(0xB0), plugin(0xAB8), play(0x260), rope(0x720);
    Put(player, 0x5658, At(controller));
    Put(player, 0x56C8, At(parameters));
    Put(controller, 0, tables.hands.controller);
    Put(controller, 0x73A0, At(actions));
    Put(controller, 0x7548, 11);
    Put(actions, 0xA8, At(plugin));
    Put(parameters, 0, tables.hands.parameters);
    Put(parameters, 0xCA8, At(rope));
    Put(plugin, 0, tables.plugin);
    Put(plugin, 0x28, At(controller));
    Put(plugin, 0x118, std::uint8_t{8});
    Put(plugin, 0x180, At(play));
    Put(play, 0, tables.play);
    Put(play, 0x88, At(plugin));
    Put(play, 0x98, At(player));
    Put(play, 0xA0, At(controller));
    Put(play, 0xA8, At(parameters));
    Put(rope, 0x80, At(player));
    Put(rope, 0x710, std::uint8_t{1});
    const auto lets_go = [&] { return decima::RopeLetsGo(At(player), tables); };
    for (const int mode : {0, 1, 2, 3}) {
        Put(play, 0x240, mode);
        Check(lets_go(), "on a slope, on a wall and hanging alike");
    }
    Put(controller, 0x7310, 1u);
    Check(!lets_go(), "not while the game locks the button");
    Put(controller, 0x7310, ~1u);
    Check(lets_go(), "the locks of other buttons do not count");
    Put(plugin, 0x118, std::uint8_t{17});
    Check(!lets_go(), "not once it is ending");
    Put(plugin, 0x118, std::uint8_t{8});
    Put(controller, 0x7548, 1);
    Check(!lets_go(), "nor on foot with no rope");
    Put(controller, 0x7548, 11);
    Put(rope, 0x710, std::uint8_t{0});
    Check(!lets_go() && !decima::RopeLetsGo(0, tables) && !decima::RopeLetsGo(8, tables), "nor on a loose rope, or with no player");
    Put(rope, 0x710, std::uint8_t{1});

    // The ground under the player and the wall ahead, from the rope's own searches.
    const auto ground = [&] { return decima::ReadRopeFaces(At(player), tables).ground; };
    const auto wall = [&] { return decima::ReadRopeFaces(At(player), tables).wall; };
    constexpr std::size_t kProbes = 0x1F0;
    const std::array<double, 3> spot{-2500.25, 1310.5, 88.125};
    Put(plugin, kProbes + 0x298, spot);
    Put(plugin, kProbes + 0x2B0, core::Vec3{0, -.8f, .6f});
    Check(!ground(), "no ground while the ray finds none");
    Put(plugin, kProbes + 0x887, std::uint8_t{5});
    for (const int mode : {0, 1, 2, 3}) {
        Put(play, 0x240, mode);
        const auto found = ground();
        Check(found && found->point == spot && found->normal.y == -.8f && found->normal.z == .6f, "the place and the way it faces");
    }
    Put(plugin, kProbes + 0x2B0, core::Vec3{});
    Check(!ground(), "not a place that faces nowhere");
    Put(plugin, kProbes + 0x2B0, core::Vec3{0, -.8f, .6f});
    const std::array<double, 3> ahead{-2500.25, 1311, 89.5};
    Put(plugin, kProbes + 0x3A8, ahead);
    Put(plugin, kProbes + 0x3C0, core::Vec3{0, -1, 0});
    Put(plugin, kProbes + 0x884, std::uint8_t{0xEF});
    Check(ground() && !wall(), "no wall while the spheres meet none, whatever else is found");
    Put(plugin, kProbes + 0x884, std::uint8_t{0x10});
    Check(wall() && wall()->point == ahead && wall()->normal.y == -1 && ground()->point == spot, "each has its own place");
    Put(plugin, kProbes + 0x887, std::uint8_t{4});
    Check(!ground() && wall(), "a wall with no ground under him");
    Put(plugin, kProbes + 0x887, std::uint8_t{5});
    Put(rope, 0x710, std::uint8_t{0});
    Check(!ground() && !wall() && !decima::ReadRopeFaces(0, tables).wall, "nor on a loose rope, or with no player");
    Put(rope, 0x710, std::uint8_t{1});

    // Up or down on a wall by the stick itself, with the game's own answer left to every other case.
    std::uint64_t now = 1000;
    const auto read = [&] { return decima::ReadRopeStick(play.data(), player.data(), tables); };
    // Asks a fresh memory twice, once for each answer of the game. Empty when the game's own answer comes back.
    const auto up = [&]() -> std::optional<bool> {
        const bool one = decima::RopeWay{}.Up(read(), true, now), other = decima::RopeWay{}.Up(read(), false, now);
        return one == other ? std::optional(one) : std::nullopt;
    };
    const auto stick = [&](float x, float y) {
        Put(controller, 0x3184, x);
        Put(controller, 0x3188, y);
    };
    for (const int mode : {1, 2}) {
        Put(play, 0x240, mode);
        stick(0, 1);
        Check(up() == true, "the stick up goes up a wall and a hanging rope");
        stick(.3f, -.5f);
        Check(up() == false, "and down goes down");
        stick(.8f, .3f);
        Check(!up(), "a stick to the side stays the game's");
        stick(0, .005f);
        Check(!up(), "and so does one at rest");
    }
    stick(0, 1);
    Put(controller, 0x7358, std::uint8_t{1});
    Check(!up(), "not while the game does not read the stick");
    Put(controller, 0x7358, std::uint8_t{0});
    for (const int mode : {0, 3}) {
        Put(play, 0x240, mode);
        Check(!up(), "on a slope the camera says where forward is");
    }
    Put(play, 0x240, 1);
    Block another = play;
    Check(read() && !decima::ReadRopeStick(another.data(), player.data(), tables) && !decima::ReadRopeStick(nullptr, player.data(), tables) &&
              !decima::ReadRopeStick(play.data(), nullptr, tables),
          "only the state of this player");

    // Over an edge: the ground says which way the stick goes, and the wall goes on that way until the stick moves.
    for (const float push : {1.f, -1.f}) {
        for (const bool rises : {true, false}) {
            decima::RopeWay way;
            const auto ask = [&](int mode, float y, bool game) {
                Put(play, 0x240, mode);
                stick(0, y);
                return way.Up(read(), game, now += 16);
            };
            Check(ask(0, push, rises) == rises && ask(3, push, !rises) == !rises, "on the ground and through the change the game answers");
            for (int i = 0; i < 100; ++i) Check(ask(1, push, i % 2) == rises, "he keeps going the way he walked");
            Check(ask(2, push, !rises) == rises, "also where the wall ends");
            Check(ask(1, -push, rises) == (push < 0), "a stick turned round goes by itself");
            Check(ask(1, push, !(push > 0)) == (push > 0), "and does not remember the ground");
            ask(0, push, rises);
            ask(1, 0, false);
            Check(ask(1, push, !(push > 0)) == (push > 0), "nor does one that was let go");
            ask(0, push, rises);
            now += 1000;
            Check(ask(1, push, !(push > 0)) == (push > 0), "nor another rope");
            ask(0, push, rises);
            Check(!way.Up({}, false, now += 16) && way.Up({}, true, now += 16), "somebody else's rope is not his");
            Check(ask(1, push, !rises) == rises, "and does not make him forget");
        }
    }
    Put(play, 0x240, 1);
    stick(0, 1);
    Put(controller, 0x7548, 1);
    Check(!up(), "and only on a rope");

    const auto near = [](std::optional<std::array<float, 2>> got, float across, float ahead) {
        return got && std::abs((*got)[0] - across) < .001f && std::abs((*got)[1] - ahead) < .001f;
    };
    // East is x and north is y. Facing north and looking east, the way ahead is to the left of the look.
    Check(near(decima::StickAhead({0, 1, 0}, {0, 1, 0}), 0, 1) && near(decima::StickAhead({0, 1, 0}, {1, 0, 0}), -1, 0) &&
              near(decima::StickAhead({0, 1, 0}, {-.5f, .866025f, 0}), .5f, .866025f) &&
              near(decima::StickAhead({0, .8f, .6f}, {0, .5f, -.866025f}), 0, 1),
          "the stick that walks where the body faces");
    Check(!decima::StickAhead({0, 0, 1}, {0, 1, 0}) && !decima::StickAhead({0, 1, 0}, {0, 0, -1}), "no way ahead straight up or down");
}
