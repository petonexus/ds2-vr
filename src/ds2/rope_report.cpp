#include "ds2/rope_report.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <optional>

#include "decima/arm_pose.h"
#include "decima/rope_release.h"
#include "ds2/view_probe.h"

namespace ds2 {
namespace {

const std::optional<decima::RopeTables>& Tables() {
    static const auto tables = decima::ResolveRopeTables();
    return tables;
}

WallFeet g_wall_feet;  // only for the thread that observes the hands
std::atomic<int> g_rope_mode = -1, g_rope_slope = -1, g_rope_wall = -1;
std::atomic<bool> g_rope_climbs = false;
std::atomic<std::uint64_t> g_rope_at = 0;

}  // namespace

std::optional<Wall> RopeWall(std::uintptr_t player, const std::optional<decima::HandState>& held, std::uint64_t now) noexcept {
    const bool on_rope = held && decima::OnRope(*held);
    const auto mode = on_rope && Tables() ? decima::AttachedRopeMode(player, *Tables()) : std::nullopt;
    const auto body = mode || !g_wall_feet.idle() ? decima::ReadEntityFrame(reinterpret_cast<const void*>(player)) : std::nullopt;
    const auto seen = mode && body ? decima::ReadRopeFaces(player, *Tables()) : decima::RopeFaces{};
    // Without this a single failed read would throw the boots half a metre to where the animation has them, and back.
    auto wall = !held || !body || (on_rope && !mode) ? g_wall_feet.Last(now) : std::nullopt;
    if (!wall && body) wall = g_wall_feet.Follow(seen, *body, mode == 0, now);
    if (!wall && !body) g_wall_feet = {};
    const auto degrees = [](const std::optional<decima::RopeFace>& face) {
        return face ? static_cast<int>(std::lround(Steepness(face->normal))) : -1;
    };
    g_rope_mode.store(mode.value_or(-1), std::memory_order_relaxed);
    g_rope_slope.store(degrees(seen.ground), std::memory_order_relaxed);
    g_rope_wall.store(degrees(seen.wall), std::memory_order_relaxed);
    g_rope_climbs.store(g_wall_feet.climbs(), std::memory_order_relaxed);
    g_rope_at.store(now, std::memory_order_relaxed);
    return wall;
}

RopeSeen LastRope(std::uint64_t now) noexcept {
    if (now - std::min(now, g_rope_at.load(std::memory_order_relaxed)) > 1000) return {};
    return {g_rope_mode.load(std::memory_order_relaxed), g_rope_slope.load(std::memory_order_relaxed),
            g_rope_wall.load(std::memory_order_relaxed), g_rope_climbs.load(std::memory_order_relaxed)};
}

void AddRope(core::Json& reply, std::uintptr_t player, std::uint64_t now) {
    reply.Add("rope", true);
    const auto mode = Tables() ? decima::AttachedRopeMode(player, *Tables()) : std::nullopt;
    if (!mode) return;
    const bool upright = mode == 1 || mode == 2;
    if (upright) reply.Add("rope_vertical", true);
    const auto body = decima::ReadEntityFrame(reinterpret_cast<const void*>(player));
    if (!body) return;
    std::array<float, 2> stick{0, 1};
    if (!upright) {
        const auto camera = MainCamera(now);
        if (!camera || !camera->input) return;
        const auto& [east, north, up] = camera->input->axis_forward;
        const auto ahead = decima::StickAhead(body->forward, {east, north, up});
        if (!ahead) return;
        stick = *ahead;
    }
    char spot[160];
    const auto& [x, y, z] = body->position;
    std::snprintf(spot, sizeof spot, "[%d,%.4f,%.4f,%.4f,%.4f,%.4f]", *mode, x, y, z, stick[0], stick[1]);
    reply.Raw("rope_spot", spot);
}

}  // namespace ds2
