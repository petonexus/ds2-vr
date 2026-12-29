#include "decima/zipline.h"
#include "decima/camera_look.h"
#include "decima/hand_state.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

using Block = std::vector<char>;
using Address = std::uintptr_t;
Address At(const Block& block) { return reinterpret_cast<Address>(block.data()); }
void Put(Block& block, std::size_t offset, auto value) { std::memcpy(block.data() + offset, &value, sizeof value); }
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "zipline: %s\n", why);
    std::exit(1);
}

void AttachedRopeFixture() {
    const decima::RopeTables tables{{101, 102, 103}, 104, 105};
    Block actor(0x5700), controller(0x7580), params(0xCB0), actions(0xB0), module(0xAB8), play(0x260), rope(0x720);
    Block walk_holder(0x2B0);
    Put(actor, 0x5658, At(controller));
    Put(actor, 0x56C8, At(params));
    Put(controller, 0, tables.hands.controller);
    Put(controller, 0x73A0, At(actions));
    Put(controller, 0x7548, 11);
    Put(actions, 0xA8, At(module));
    Put(params, 0, tables.hands.parameters);
    Put(params, 0xCA8, At(rope));
    Put(module, 0, tables.plugin);
    Put(module, 0x28, At(controller));
    Put(module, 0x118, std::uint8_t{8});
    Put(module, 0x180, At(play));
    Put(module, 0xA80, At(controller));
    Put(module, 0xAB0, At(walk_holder));
    Put(walk_holder, 0x2A8, At(params));
    Put(play, 0, tables.play);
    Put(play, 0x88, At(module));
    Put(play, 0x98, At(actor));
    Put(play, 0xA0, At(controller));
    Put(play, 0xA8, At(params));
    Put(play, 0x190, At(module));
    Put(rope, 0x80, At(actor));
    Put(rope, 0x710, std::uint8_t{1});
    const auto active = [&] { return decima::VerticalRope(At(actor), tables); };
    const auto walk_flags = [&] { return decima::GroundRopeWalkFlags(play.data(), actor.data(), tables); };
    auto* expected_flags = reinterpret_cast<decima::ActionFlags*>(At(params) + 0x5D0);
    for (int mode : {0, 1, 2, 3}) {
        Put(play, 0x240, mode);
        Check(decima::AttachedRopeMode(At(actor), tables) == mode, "a transition is not evidence of a grounded rope");
        Check(active() == (mode == 1 || mode == 2), "only active wall or suspended RopePlay can be driven");
        Check(walk_flags() == (mode == 0 ? expected_flags : nullptr), "only ground RopePlay uses the walk gate");
    }
    Put(play, 0x240, 0);
    constexpr std::uint32_t subject_camera = 4, stop = 2, other = 32;
    Put(params, 0x5D0, subject_camera | stop | other);
    {
        const decima::LookingAroundAside aside(walk_flags());
        Check(*expected_flags == (stop | other), "only the subject-camera bit is cleared during ground movement");
    }
    Check(*expected_flags == (subject_camera | stop | other), "subject camera is restored after walking");
    Check(!decima::GroundRopeWalkFlags(module.data(), actor.data(), tables), "only the active play state owns the update");
    Put(walk_holder, 0x2A8, At(actor));
    Check(!walk_flags(), "the walk context must own the local player's flags");
    Put(walk_holder, 0x2A8, At(params));
    Put(rope, 0x710, std::uint8_t{0});
    Check(!walk_flags(), "a detached rope does not release the walk gate");
    Put(rope, 0x710, std::uint8_t{1});
    Put(play, 0x240, 2);
    Put(module, 0x118, std::uint8_t{17});
    Check(!active() && !decima::AttachedRopeMode(At(actor), tables), "ending is not RopePlay");
    Put(module, 0x118, std::uint8_t{8});
    Put(rope, 0x80, Address{0});
    Check(!active(), "the rope must still be attached to this player");
    Put(rope, 0x80, At(actor));
    Put(play, 0xA0, At(actor));
    Check(!active(), "a different controller cannot borrow this state");
}

void CaughtCargoFixture() {
    decima::HandState hand{{false, true}, 1, {}};
    hand.flags[6] = 1u << (207 - 192);
    Check(decima::CargoStrikeReady(hand, 1) && !decima::CargoStrikeReady(hand, 0), "only the held right piece can strike");
    hand.flags[6] |= 1u << (216 - 192);
    Check(!decima::CargoStrikeReady(hand, 1), "a packing hand owns the transfer");
    hand.flags[6] = 0;
    Check(!decima::CargoStrikeReady(hand, 1), "slot contents alone cannot prove a caught piece");
}

}  // namespace

int main() {
    AttachedRopeFixture();
    CaughtCargoFixture();
    const decima::ZiplineTables tables{101, 102};
    constexpr std::uint64_t source = 0x2000000000000000, destination = source + 1;
    Block player(0x57C0), controller(0xA530), actions(0x100), plugin(0x3C0), entries(0x90);
    Put(player, 0x5658, At(controller));
    Put(controller, 0, tables.controller);
    Put(controller, 0x7548, 1);
    Put(controller, 0x73A0, At(actions));
    Put(actions, 0x70, At(plugin));
    Put(plugin, 0, tables.plugin);
    Put(plugin, 0x28, At(controller));
    Put(plugin, 0x30, At(player));
    Put(plugin, 0x118, std::uint8_t{2});
    Put(plugin, 0x150, source);
    Put(plugin, 0x158, destination);
    Put(plugin, 0x160, 2);
    Put(plugin, 0x168, At(entries));
    Put(plugin, 0x290, std::uint8_t{8});
    Put(entries, 0, destination + 1);
    Put(entries, 0x30, destination);
    const auto bytes = plugin;
    const auto read = [&] { return decima::ReadZipline(At(player), tables); };
    const auto off = read();
    Check(off && !off->active && !off->count && !off->target, "a leftover selection off the line is never a target");
    Put(controller, 0x7548, 15);
    const auto selected = read();
    Check(selected && selected->active && selected->state == 2 && selected->count == 2 && selected->target &&
          selected->source && selected->listed && selected->gate, "distinct candidate and matching selection with native gate");
    Check(bytes == plugin, "the probe only reads");
    Put(entries, 0, destination);
    Check(!read()->listed, "a duplicate route ID cannot label a unique HUD destination");
    Put(entries, 0, destination + 1);
    Put(entries, 0x30, source);
    const auto vanished = read();
    Check(vanished && vanished->target && !vanished->listed, "a vanished candidate is not a confirmed choice");
    Put(plugin, 0x158, source);
    Check(!read()->target && !read()->listed, "the source is not a distinct destination");
    Put(plugin, 0x158, UINT64_MAX);
    Put(plugin, 0x290, std::uint8_t{2});
    Put(plugin, 0x160, 0);
    Put(plugin, 0x168, Address{0});
    const auto empty = read();
    Check(empty && !empty->count && !empty->target && !empty->gate, "no candidates is distinct from unavailable data");
    Put(plugin, 0x160, 1);
    Check(!read(), "a count without storage cannot support a diagnosis");
    Put(plugin, 0x160, -1);
    Check(!read(), "negative candidate count fails closed");
    Put(plugin, 0x160, 0);
    Put(plugin, 0x30, Address{0});
    Check(!read(), "another character's route is not ours");
    Put(plugin, 0x30, At(player));
    Put(plugin, 0, Address{103});
    Check(!read(), "reject another action module");
}
