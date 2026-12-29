#include "decima/ladder_place.h"

#include <windows.h>

#include <array>
#include <cmath>

#include "decima/memory.h"

namespace decima {
namespace {

std::uintptr_t At(std::uintptr_t address) noexcept {
    std::uintptr_t pointer = 0;
    return address && ReadMemory(address, pointer) ? pointer : 0;
}

// Which end of the ladder that this action holds on to is down. The game takes the lower one as the foot by the same axis of the
// ladder (0xFCE874), so nothing else of its place tells them apart.
int EndDown(std::uintptr_t plugin, std::uintptr_t objects, core::Vec3 up) noexcept {
    const auto tables = At(objects), things = tables ? At(tables + 0x58) : 0;
    std::uint64_t handle = 0;
    if (!things || !ReadMemory(plugin + 0x5F0, handle) || handle >> 56 != 0x1F) return 0;
    const auto thing = At(things + (handle >> 41 & 0x7FFF) * sizeof(std::uintptr_t));
    const auto frame = thing ? ReadWorldFrame(thing + 0x10) : std::nullopt;
    const float along = frame ? core::Dot(frame->right, up) : 0;
    return std::abs(along) > .9f ? (along > 0 ? 1 : -1) : 0;
}

}  // namespace

std::optional<LadderTables> ResolveLadderTables() noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto hands = ResolveHandTables();
    const auto plugin = base + 0x323EDA8;
    std::array<std::uintptr_t, 26> slots{};
    if (!hands || !ReadMemory(plugin, slots) || slots[1] != base + 0xFC8FD0 || slots[5] != base + 0xFC9300 ||
        slots[25] != base + 0x111F9F0) return {};
    // 0xFCE740 looks the ladder up: lea rdx, [rcx+0x5F0], then mov rcx, [tables].
    std::array<std::uint8_t, 10> looks_up{};
    std::int32_t to_tables = 0;
    constexpr std::array<std::uint8_t, 10> kLooksUp{0x48, 0x8D, 0x91, 0xF0, 0x05, 0x00, 0x00, 0x48, 0x8B, 0x0D};
    const bool known = ReadMemory(base + 0xFCE746, looks_up) && looks_up == kLooksUp && ReadMemory(base + 0xFCE750, to_tables);
    return LadderTables{*hands, plugin, known ? base + 0xFCE754 + to_tables : 0};
}

std::optional<LadderPlace> ReadLadder(std::uintptr_t player, const LadderTables& tables) noexcept {
    enum State : std::uint8_t { None, Start, Idle, Move, FastDown, FastDownEnd, Stop, End, EndTop, SlideIdle, SlideMove };
    constexpr std::int32_t kLadderAction = 24;
    if (!player || !tables.plugin) return {};
    const auto controller = At(player + 0x5658);
    const auto actions = controller && At(controller) == tables.hands.controller ? At(controller + 0x73A0) : 0;
    const auto plugin = actions ? At(actions + 0xF8) : 0;
    std::int32_t action = 0;
    std::uint8_t state = 0, stepped = 0;
    LadderPlace ladder{};
    if (!plugin || At(plugin) != tables.plugin || At(plugin + 0x28) != controller || At(plugin + 0x30) != player ||
        !ReadMemory(controller + 0x7548, action) || action != kLadderAction || !ReadMemory(plugin + 0x118, state) ||
        state == None || state == End || state == EndTop || state > SlideMove || !ReadMemory(plugin + 0x404, ladder.length) ||
        !ReadMemory(plugin + 0x424, ladder.width) || !ReadMemory(plugin + 0x432, stepped)) return {};
    const auto frame = ReadWorldFrame(plugin + 0x480);
    if (!frame || !(ladder.length > .3f && ladder.length < 100) || !(ladder.width < 2)) return {};
    // It is not the way between the rails: the ladder that a player puts up says 0.5 and has them 0.233 apart (measured in the
    // pictures of S036/012 and 013). Of any other ladder only the rungs are known.
    ladder.width = std::abs(ladder.width - .5f) < .01f ? .233f : 0;
    ladder.frame = *frame;
    // The place that 0xFCA440 gives a hand on the first rung. The next ones are 0.25 m apart.
    ladder.rung = 2 * .25f - (stepped ? .10f : .22f);
    ladder.stands = EndDown(plugin, tables.objects, ladder.frame.up);
    return ladder;
}

}  // namespace decima
