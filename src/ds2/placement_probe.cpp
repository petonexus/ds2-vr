#include "ds2/placement_probe.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <cstdio>
#include <mutex>

#include "core/json.h"
#include "decima/construction_witness.h"
#include "decima/hand_state.h"
#include "decima/placement.h"
#include "ds2/placement_aim.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

struct Event {
    std::uint64_t tick;
    std::uint16_t tool, project, menu_project;
    std::uint8_t state, category, menu_flags, down, pressed, adjustment_down, adjustment_pressed;
    bool visible;

    bool Same(const Event& e) const {
        return tool == e.tool && project == e.project && menu_project == e.menu_project && state == e.state &&
               category == e.category && menu_flags == e.menu_flags && down == e.down &&
               pressed == e.pressed && visible == e.visible && adjustment_down == e.adjustment_down &&
               adjustment_pressed == e.adjustment_pressed;
    }
};

std::mutex g_lock;
std::atomic<std::uint64_t> g_until = 0;
std::array<Event, 16> g_events{};
unsigned g_next = 0, g_count = 0;
std::uint64_t g_clock = 0;

std::string Point(const std::optional<decima::Placement::Point>& point) {
    if (!point) return "null";
    char text[96]{};
    std::snprintf(text, sizeof text, "[%.17g,%.17g,%.17g]", (*point)[0], (*point)[1], (*point)[2]);
    return text;
}

std::string Offers(const auto& rows, unsigned count) {
    std::string text = "[";
    for (unsigned i = 0; i < count; ++i) {
        if (i) text += ',';
        text += core::Json().Add("id", rows[i].id).Add("category", rows[i].category).Text();
    }
    return text + ']';
}

std::string Snapshot(const decima::Placement& read, const decima::GunTables& tables) {
    core::Json json;
    json.Add("tool", read.tool).Add("attack_state", read.state).Add("project", read.project).Add("category", read.category)
        .Add("preview_category", read.preview_category).Add("preview_entity", read.preview_entity).Add("visible", read.visible)
        .Add("preview_requested", read.preview_requested).Add("fire_queue", read.fire_queue)
        .Raw("spawn_origin", Point(read.origin)).Raw("entity_position", Point(read.entity_position))
        .Raw("preview_position", Point(read.position))
        .Raw("aim_target", Point(read.aim_target)).Raw("offers", Offers(read.offers, read.count));
    if (read.information && read.visible && read.category == read.preview_category) {
        const auto sample = decima::ReadConstructionPayload(reinterpret_cast<const void*>(read.information), tables);
        if (sample && sample->descriptor && sample->category_byte == read.category)
            json.Raw("placement_position", Point(sample->position)).Raw("placement_axis", Point(sample->axis));
    }
    if (const auto axes = decima::PreviewAxes(read)) {
        const auto& [right, forward, up] = *axes;
        json.Raw("preview_axes", "[" + Point(right) + "," + Point(forward) + "," + Point(up) + "]");
    }
    if (read.restriction_mask) json.Add("restriction_mask", *read.restriction_mask);
    if (read.refused_by) {
        std::string marks = "[";
        for (std::size_t i = 0; i < read.refused_by->size(); ++i)
            if ((*read.refused_by)[i]) marks += (marks.size() > 1 ? "," : "") + std::to_string(i);
        json.Raw("refused_by", marks + "]");
    }
    if (read.checks_weapon_readiness) json.Add("checks_weapon_readiness", *read.checks_weapon_readiness);
    if (read.menu) {
        const auto& menu = *read.menu;
        std::string commands = "[";
        for (unsigned i = 0; i < menu.count; ++i) {
            if (i) commands += ',';
            const auto& command = menu.commands[i];
            commands += command ? core::Json().Add("selectable", command->selectable).Add("pending", command->pending).Text() : "null";
        }
        json.Raw("menu", core::Json().Add("cursor", menu.cursor).Add("previous", menu.previous).Add("flags", menu.flags)
                 .Raw("rows", Offers(menu.rows, menu.count)).Raw("commands", commands + ']').Text());
    }
    if (read.ladder_variant) json.Add("ladder_variant", *read.ladder_variant);
    if (read.angle) json.Add("angle_rad", *read.angle);
    if (read.input) json.Add("input_down", read.input->down).Add("input_pressed", read.input->pressed)
        .Add("adjustment_down", read.input->adjustment_down).Add("adjustment_pressed", read.input->adjustment_pressed);
    return json.Text();
}

std::string Events() {
    std::string text = "[";
    for (unsigned i = 0; i < g_count; ++i) {
        const auto& e = g_events[(g_next + g_events.size() - g_count + i) % g_events.size()];
        if (i) text += ',';
        text += core::Json().Add("tick", e.tick).Add("tool", e.tool).Add("project", e.project).Add("category", e.category)
            .Add("menu_project", e.menu_project).Add("menu_flags", e.menu_flags).Add("state", e.state)
            .Add("down", e.down).Add("pressed", e.pressed).Add("visible", e.visible)
            .Add("adjustment_down", e.adjustment_down).Add("adjustment_pressed", e.adjustment_pressed).Text();
    }
    return text + ']';
}

}  // namespace

void ObservePlacement(std::uint64_t now, std::uintptr_t player, const decima::GunTables& tables) {
    if (now >= g_until.load(std::memory_order_relaxed)) return;
    const auto read = decima::ReadPlacement(player, tables);
    if (!read || !read->input) return;
    const auto& m = read->menu;
    const auto id = m && m->count ? m->rows[m->cursor].id : std::uint16_t{0};
    const auto flags = m ? m->flags : std::uint8_t{0};
    const Event e{now, read->tool, read->project, id, read->state, read->category, flags,
                  read->input->down, read->input->pressed, read->input->adjustment_down, read->input->adjustment_pressed,
                  read->visible};
    const std::unique_lock lock(g_lock, std::try_to_lock);
    if (!lock || now < g_clock || now >= g_until.load(std::memory_order_relaxed)) return;
    const auto previous = (g_next + g_events.size() - 1) % g_events.size();
    if (g_count && g_events[previous].Same(e)) return;
    g_events[g_next] = e;
    g_next = (g_next + 1) % static_cast<unsigned>(g_events.size());
    if (g_count < g_events.size()) ++g_count;
}

bool PlacementCommand(std::string_view request, char* answer, std::size_t size) {
    const bool flat = request == "gun placement flat";
    if (!flat && request != "gun placement" && request != "gun placement start" && request != "gun placement stop") return false;
    const auto now = GetTickCount64();
    {
        const std::lock_guard lock(g_lock);
        if (request.ends_with("start")) {
            g_count = g_next = 0;
            g_clock = now;
            g_until = now + 20'000;
        } else if (request.ends_with("stop")) g_until = 0;
    }
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    bool eligible = player && !AnotherCamera() && Steered(now);
    if (flat) {
        // A reference pad never steers an XR camera. Read only during the explicit observation and only on foot.
        const auto hands = player && !AnotherCamera() && !Steered(now) && now < g_until.load()
                               ? decima::ResolveHandTables() : std::nullopt;
        const auto state = hands ? decima::ReadHandState(player, *hands) : std::nullopt;
        eligible = state && state->action == 1;
    }
    const auto tables = eligible ? decima::ResolveGunTables() : std::nullopt;
    auto read = tables ? decima::ReadPlacement(player, *tables) : std::nullopt;
    if (player != reinterpret_cast<std::uintptr_t>(PlayerEntity()) || AnotherCamera()) read.reset();
    const std::lock_guard lock(g_lock);
    const auto reply = core::Json().Add("ok", true).Add("active", now < g_until.load())
        .Raw("placement", read ? Snapshot(*read, *tables) : "null").Raw("hand_aim", PlacementAimReport(read ? read->preview : 0))
        .Raw("trace", Events()).Text();
    std::snprintf(answer, size, "%s", reply.size() < size ? reply.c_str() : R"({"ok":false,"why":"short placement reply"})");
    return true;
}

void StopPlacementProbe() {
    const std::lock_guard lock(g_lock);
    g_until = g_clock = 0;
    g_count = g_next = 0;
}

}  // namespace ds2
