#include "decima/rope_release.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "decima/memory.h"

namespace decima {

bool RopeLetsGo(std::uintptr_t player, const RopeTables& tables) noexcept {
    std::uintptr_t controller = 0;
    std::uint32_t locks = 0;  // of the input functions 192 to 223; the action button is 192
    return AttachedRopeMode(player, tables) && ReadMemory(player + 0x5658, controller) &&
           ReadMemory(controller + 0x7310, locks) && !(locks & 1);
}

std::optional<RopeStick> ReadRopeStick(const void* state, const void* player, const RopeTables& tables) noexcept {
    const auto owner = reinterpret_cast<std::uintptr_t>(player);
    const auto mode = state ? AttachedRopeMode(owner, tables, state) : std::nullopt;
    std::uintptr_t controller = 0;
    std::array<float, 2> stick{};
    std::uint8_t unread = 0;
    if (!mode || !ReadMemory(owner + 0x5658, controller) || !ReadMemory(controller + 0x3184, stick) ||
        !ReadMemory(controller + 0x7358, unread) || (unread & 1)) return {};
    return RopeStick{*mode, stick[0], stick[1]};
}

RopeFaces ReadRopeFaces(std::uintptr_t player, const RopeTables& tables) noexcept {
    constexpr std::size_t kProbes = 0x1F0;  // inside the rope plugin
    std::uintptr_t controller = 0, actions = 0, plugin = 0;
    if (!AttachedRopeMode(player, tables) || !ReadMemory(player + 0x5658, controller) || !ReadMemory(controller + 0x73A0, actions) ||
        !ReadMemory(actions + 0xA8, plugin)) return {};
    // Each search clears its mark, writes, and may move the point after it has set the mark. So a face counts if it reads the same twice.
    const auto read = [&](std::size_t mark, std::uint8_t bit, std::size_t place) -> std::optional<RopeFace> {
        RopeFace face{}, again{};
        std::uint8_t found = 0;
        for (auto* one : {&face, &again}) {
            if (!ReadMemory(plugin + kProbes + mark, found) || !(found & bit) || !ReadMemory(plugin + kProbes + place, one->point) ||
                !ReadMemory(plugin + kProbes + place + 0x18, one->normal)) return {};
        }
        const auto& [x, y, z] = face.normal;
        if (face.point != again.point || x != again.normal.x || y != again.normal.y || z != again.normal.z ||
            !std::ranges::all_of(face.point, [](double value) { return std::isfinite(value); }) ||
            !(std::abs(core::Length(face.normal) - 1) < .01f)) return {};
        return face;
    };
    return {read(0x887, 1, 0x298), read(0x884, 0x10, 0x3A8)};
}

bool RopeWay::Up(const std::optional<RopeStick>& stick, bool game, std::uint64_t now) noexcept {
    if (!stick) return game;
    if (now - std::exchange(seen_, now) > 300) walk_.reset();
    const float ahead = std::abs(stick->ahead);
    if (!(ahead > .01f && ahead >= std::abs(stick->across))) {  // at rest, or to the side
        walk_.reset();
        return game;
    }
    const bool pushed = stick->ahead > 0;
    if (stick->mode == 0) walk_ = {pushed, game};
    if (stick->mode != 1 && stick->mode != 2) return game;
    if (walk_ && walk_->pushed == pushed) return walk_->up;
    walk_.reset();
    return pushed;
}

std::optional<std::array<float, 2>> StickAhead(core::Vec3 body, core::Vec3 camera) noexcept {
    const float faces = std::hypot(body.x, body.y), looks = std::hypot(camera.x, camera.y);
    if (!(faces > .25f && faces < 1.01f && looks > .05f && looks < 1.01f)) return {};
    const auto scale = 1 / (faces * looks);
    return std::array{(body.x * camera.y - body.y * camera.x) * scale, (body.x * camera.x + body.y * camera.y) * scale};
}

}  // namespace decima
