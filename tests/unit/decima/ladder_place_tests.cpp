// Where the ladder of the player is, in a stand-in for the game's memory.
#include "decima/ladder_place.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {

using Block = std::vector<char>;
std::uintptr_t At(const Block& block) { return reinterpret_cast<std::uintptr_t>(block.data()); }
void Put(Block& block, std::size_t offset, auto value) { std::memcpy(block.data() + offset, &value, sizeof value); }
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ladder place: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    const decima::LadderTables tables{{101, 102, 103}, 104};
    Block player(0x5700), controller(0x7580), actions(0x100), plugin(0x600);
    Put(player, 0x5658, At(controller));
    Put(controller, 0, tables.hands.controller);
    Put(controller, 0x73A0, At(actions));
    Put(controller, 0x7548, std::int32_t{24});
    Put(actions, 0xF8, At(plugin));
    Put(plugin, 0, tables.plugin);
    Put(plugin, 0x28, At(controller));
    Put(plugin, 0x30, At(player));
    Put(plugin, 0x118, std::uint8_t{2});
    Put(plugin, 0x404, 6.5f);
    Put(plugin, 0x424, .5f);
    Put(plugin, 0x480, std::array{1520.25, -340.5, 31.125});
    Put(plugin, 0x498, std::array{0.f, 1.f, 0.f, -.8f, 0.f, .6f, .6f, 0.f, .8f});  // it leans
    const auto read = [&] { return decima::ReadLadder(At(player), tables); };

    const auto ladder = read();
    Check(ladder && ladder->length == 6.5f && ladder->width == .233f, "its length, and the way between the rails of a ladder that a player puts up");
    Check(ladder && ladder->frame.position[0] == 1520.25 && ladder->frame.right.y == 1 && ladder->frame.up.x == .6f && ladder->frame.up.z == .8f,
          "its foot, the way of its rungs and the way up");
    Check(ladder && std::abs(ladder->rung - .28f) < .0001f, "its first rung");
    Put(plugin, 0x432, std::uint8_t{1});
    Check(read() && std::abs(read()->rung - .40f) < .0001f, "the other kind is held higher");
    Put(plugin, 0x432, std::uint8_t{0});
    for (const float other : {0.f, .44f, 1.f}) {
        Put(plugin, 0x424, other);
        Check(read() && read()->width == 0, "the rails of another one are not known");
    }
    Put(plugin, 0x424, .5f);

    // A player's ladder may stand on either end. The game's own tables lead to it, and its axis says which one is down.
    Block tables_at(8), manager(0x60), entities(0x8000 * 8), entity(0x80);
    const decima::LadderTables whole{tables.hands, tables.plugin, At(tables_at)};
    const std::uint64_t handle = 0x1Full << 56 | 0x1234ull << 41 | 0x55;
    Put(tables_at, 0, At(manager));
    Put(manager, 0x58, At(entities));
    Put(entities, 0x1234 * 8, At(entity));
    Put(plugin, 0x5F0, handle);
    Put(entity, 0x10, std::array{1520.25, -340.5, 31.125});
    const auto stands = [&](float up) {
        Put(entity, 0x28, std::array{.6f * up, 0.f, .8f * up, 0.f, 1.f, 0.f, -.8f * up, 0.f, .6f * up});
        return decima::ReadLadder(At(player), whole);
    };
    Check(stands(1) && stands(1)->stands == 1, "a ladder that was laid down from above");
    Check(stands(-1) && stands(-1)->stands == -1, "and one that was put up from below stands on its other end");
    Check(read() && !read()->stands, "without the tables it counts as the first");
    for (const auto& other : {handle & ~(0xFFull << 56), handle + (1ull << 41)}) {
        Put(plugin, 0x5F0, other);
        Check(stands(-1) && !stands(-1)->stands, "and so does a ladder that is not in them");
    }

    for (const int state : {1, 2, 3, 4, 5, 6, 9, 10}) {
        Put(plugin, 0x118, static_cast<std::uint8_t>(state));
        Check(read().has_value(), "it is there in every state of the climb");
    }
    for (const int state : {0, 7, 8, 11, 255}) {
        Put(plugin, 0x118, static_cast<std::uint8_t>(state));
        Check(!read(), "but not before it, nor once the game takes the player off an end");
    }
    Put(plugin, 0x118, std::uint8_t{2});

    // Everything has to be the ladder of this very player.
    const auto refuses = [&](Block& block, std::size_t offset, auto wrong, const char* why) {
        const Block before = block;
        Put(block, offset, wrong);
        Check(!read(), why);
        std::memcpy(block.data(), before.data(), block.size());
        Check(read().has_value(), "and it is back");
    };
    refuses(controller, 0x7548, std::int32_t{1}, "not on foot, where the last ladder is still in memory");
    refuses(controller, 0, std::uintptr_t{9}, "not of another controller");
    refuses(actions, 0xF8, std::uintptr_t{0}, "not without its action");
    refuses(plugin, 0, std::uintptr_t{105}, "not of another action");
    refuses(plugin, 0x28, At(player), "not of an action that another controller owns");
    refuses(plugin, 0x30, At(controller), "nor another player");
    refuses(plugin, 0x404, 0.f, "not without a length");
    refuses(plugin, 0x404, std::numeric_limits<float>::quiet_NaN(), "nor with one that is no number");
    refuses(plugin, 0x424, 5.f, "not wider than any ladder");
    refuses(plugin, 0x4B0, .9f, "not in axes that are no axes");
    Check(!decima::ReadLadder(0, tables) && !decima::ReadLadder(At(player), {}), "nor without a player or in another build");
    Check(!decima::ResolveLadderTables(), "this program is not the game");
}
