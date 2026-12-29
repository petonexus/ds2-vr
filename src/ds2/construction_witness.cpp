#include "ds2/construction_witness.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <mutex>

#include "core/json.h"
#include "decima/arm_pose.h"
#include "decima/construction_witness.h"
#include "decima/hand_state.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

using Point = decima::Placement::Point;

struct Expected {
    std::uintptr_t information;
    std::uint64_t watched;
    Point position;
    std::uint16_t tool, project;
    std::uint8_t category;
    std::uint32_t restriction_mask;
    std::optional<std::uint32_t> number;
};

struct Receipt {
    Expected source;
    std::uint32_t number;
    std::optional<Point> world;
    std::optional<decima::ClimbTarget> climb_target;
};

struct FactorySample {
    std::optional<decima::ConstructionPayloadSample> payload;
    std::optional<std::uint32_t> typed_number;
    std::optional<Point> typed_position;
    bool returned;
    bool entity_registered;
};

decima::GunTables g_tables{};
std::atomic<bool> g_enabled = false;
std::atomic<std::uint64_t> g_until = 0;
std::mutex g_lock;
std::optional<Expected> g_expected;
std::optional<Receipt> g_last;
std::optional<decima::ConstructionPayloadSample> g_watch_sample, g_queue_sample;
std::optional<FactorySample> g_factory_sample;
std::optional<std::uint32_t> g_queued_number;
unsigned g_submitted = 0, g_built = 0;
unsigned g_queue_payload_hits = 0, g_factory_payload_hits = 0;

std::string Position(const Point& position) {
    char json[100]{};
    std::snprintf(json, sizeof json, "[%.17g,%.17g,%.17g]", position[0], position[1], position[2]);
    return json;
}

std::string Payload(const decima::ConstructionPayloadSample& sample) {
    core::Json json;
    if (sample.table_rva) json.Add("table_rva", sample.table_rva);
    if (sample.position) json.Raw("position", Position(*sample.position));
    if (sample.axis) json.Raw("axis", Position(*sample.axis));
    return json.Add("descriptor", sample.descriptor).Add("category_byte", sample.category_byte).Add("number_word", sample.number_word).Text();
}

std::string Climb() {
    const auto* player = PlayerEntity();
    const auto at = reinterpret_cast<std::uintptr_t>(player);
    const auto hands = decima::ResolveHandTables();
    const auto action = at && hands ? decima::ReadHandState(at, *hands) : std::nullopt;
    if (!action) return core::Json().Add("ok", false).Text();
    core::Json json;
    const bool on_rope = decima::OnRope(*action);
    json.Add("ok", true).Add("action", action->action).Add("ladder", decima::OnLadder(*action)).Add("rope", on_rope);
    if (on_rope) {
        const auto tables = decima::ResolveRopeTables();
        if (tables) {
            const auto mode = decima::AttachedRopeMode(at, *tables);
            if (mode) json.Add("rope_mode", *mode);
            if (mode == 0 || mode == 1 || mode == 2) json.Add("rope_vertical", *mode != 0);
        }
    }
    if (const auto frame = decima::ReadEntityFrame(player)) json.Raw("body_position", Position(frame->position));
    {
        const std::lock_guard lock(g_lock);
        if (on_rope) {
            const auto attached = decima::AttachedFieldRope(at, *hands, g_tables);
            if (attached) json.Add("attached_number", attached->number);
        }
        if (g_last && g_last->climb_target) {
            json.Add("created_number", g_last->number)
                .Add("same_structure", decima::ClimbingTarget(at, *hands, g_tables, *g_last->climb_target));
        }
    }
    return json.Text();
}

void Submitted(live::Original<decima::ConstructionSubmission>& original, void* manager, void* information) {
    const auto now = GetTickCount64();
    if (now < g_until.load(std::memory_order_relaxed)) {
        const std::lock_guard lock(g_lock);
        if (now < g_until && g_expected && now >= g_expected->watched && now - g_expected->watched <= 20'000 &&
            reinterpret_cast<std::uintptr_t>(information) == g_expected->information) {
            ++g_queue_payload_hits;
            g_queue_sample = decima::ReadConstructionPayload(information, g_tables);
            const auto preview_number = g_expected->number;
            if (g_queue_sample && g_queue_sample->descriptor && g_queue_sample->category_byte == g_expected->category &&
                g_queue_sample->number_word != UINT32_MAX &&
                (!preview_number || *preview_number == UINT32_MAX || *preview_number == g_queue_sample->number_word)) {
                g_queued_number = g_queue_sample->number_word;
                ++g_submitted;
            }
        }
    }
    original(manager, information);
}

void* Materialized(live::Original<decima::ConstructionFactory>& original, void* manager, void* information, void* entity) {
    auto* structure = original(manager, information, entity);
    const auto now = GetTickCount64();
    if (now >= g_until.load(std::memory_order_relaxed)) return structure;
    const std::lock_guard lock(g_lock);
    if (now >= g_until) return structure;
    if (g_expected && reinterpret_cast<std::uintptr_t>(information) == g_expected->information) {
        ++g_factory_payload_hits;
        const auto category = g_expected->category;
        g_factory_sample = FactorySample{decima::ReadConstructionPayload(information, g_tables),
                                        decima::BuiltConstructionNumber(structure, g_tables, category),
                                        decima::BuiltPlacement(structure, entity, g_tables, category), structure != nullptr,
                                        decima::RegisteredConstructionEntity(entity, structure, g_tables)};
        const auto& payload = g_factory_sample->payload;
        if (g_queue_payload_hits == 1 && g_factory_payload_hits == 1 && g_submitted == 1 && g_queued_number &&
            payload && payload->descriptor && payload->category_byte == category && payload->number_word == *g_queued_number) {
            if (const auto world = decima::RegisteredBuiltPlacement(structure, entity, g_tables, category, *g_queued_number)) {
                const auto climb = decima::CreatedClimbTarget(structure, g_tables, category);
                g_last = Receipt{*g_expected, *g_queued_number, world, climb};
                ++g_built;
            }
        }
    }
    return structure;
}

}  // namespace

void StartConstructionWitness(const live::Host& host, const decima::GunTables& tables) {
    g_tables = tables;
    auto* submit = Find(host, decima::kConstructionSubmission);
    auto* build = Find(host, decima::kConstructionFactory);
    g_enabled = submit && build && live::Hook<Submitted>::Set(host, submit) && live::Hook<Materialized>::Set(host, build);
}

void StopConstructionWitness() {
    g_enabled = false;
    g_until = 0;
}

bool ConstructionCommand(std::string_view request, char* answer, std::size_t size) {
    if (request == "gun construction climb") {
        std::snprintf(answer, size, "%s", Climb().c_str());
        return true;
    }
    if (request != "gun construction" && request != "gun construction start" && request != "gun construction watch" &&
        request != "gun construction stop") return false;
    const auto now = GetTickCount64();
    const std::lock_guard lock(g_lock);
    bool watching = false;
    if (request.ends_with("start")) {
        g_last.reset();
        g_expected.reset();
        g_watch_sample.reset();
        g_queue_sample.reset();
        g_factory_sample.reset();
        g_queued_number.reset();
        g_submitted = g_built = 0;
        g_queue_payload_hits = g_factory_payload_hits = 0;
        g_until = g_enabled ? now + 60'000 : 0;
    } else if (request.ends_with("stop")) {
        g_until = 0;
        g_expected.reset();
    } else if (request.ends_with("watch") && now < g_until) {
        g_expected.reset();
        g_watch_sample.reset();
        const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
        const auto p = player && Steered(now) && !AnotherCamera() ? decima::ReadPlacement(player, g_tables) : std::nullopt;
        if (p && p->state == 4 && p->position && p->information && p->restriction_mask &&
            decima::WitnessedConstructionType(p->category)) {
            const auto number = decima::ConstructionNumber(reinterpret_cast<const void*>(p->information), g_tables, p->category);
            g_watch_sample = decima::ReadConstructionPayload(reinterpret_cast<const void*>(p->information), g_tables);
            if (number && g_watch_sample && g_watch_sample->descriptor && g_watch_sample->number_word == *number) {
                g_expected = Expected{p->information, now, *p->position, p->tool, p->project, p->category,
                                      *p->restriction_mask, number};
                watching = true;
            }
        }
    }
    core::Json json;
    json.Add("ok", g_enabled.load()).Add("watching", watching).Add("submitted", g_submitted).Add("built", g_built)
        .Add("queue_payload_hits", g_queue_payload_hits).Add("factory_payload_hits", g_factory_payload_hits);
    if (g_expected) {
        json.Add("watch_tool", g_expected->tool).Add("watch_project", g_expected->project)
            .Add("watch_restriction_mask", g_expected->restriction_mask)
            .Raw("watch_position", Position(g_expected->position));
        if (g_expected->number) json.Add("watch_number", *g_expected->number);
    }
    if (g_watch_sample) json.Raw("watch_payload", Payload(*g_watch_sample));
    if (g_queue_sample) json.Raw("queue_payload", Payload(*g_queue_sample));
    if (g_queued_number) json.Add("queued_number", *g_queued_number);
    if (g_factory_sample) {
        const auto& factory = *g_factory_sample;
        core::Json sample;
        sample.Add("returned", factory.returned).Add("entity_registered", factory.entity_registered);
        if (factory.payload) sample.Raw("payload", Payload(*factory.payload));
        if (factory.typed_number) sample.Add("typed_number", *factory.typed_number);
        if (factory.typed_position) sample.Raw("typed_position", Position(*factory.typed_position));
        json.Raw("factory_observation", sample.Text());
    }
    if (g_last) {
        const auto& r = *g_last;
        json.Add("tool", r.source.tool).Add("project", r.source.project).Add("category", r.source.category)
            .Add("number", r.number).Raw("expected_position", Position(r.source.position))
            .Raw("entity_position", r.world ? Position(*r.world) : "null");
    }
    std::snprintf(answer, size, "%s", json.Text().c_str());
    return true;
}

}  // namespace ds2
