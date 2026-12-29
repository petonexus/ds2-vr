#include "ds2/placement_aim.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>

#include "core/json.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kAimFreshnessMs = 100;

struct Ray {
    std::uintptr_t player = 0;
    decima::Gun tool{};
    std::uint64_t tick = 0;
    core::Pose aim{};
    decima::BodyFrame hand{};
};

struct Scope {
    std::uintptr_t preview = 0;
    const decima::BodyFrame& hand;
    const void* rope_component = nullptr;
    bool rope_input = false;
    bool applied = false;
};

thread_local Scope* g_scope = nullptr;
std::atomic<bool> g_enabled = false;
decima::GunTables g_tables{};

std::mutex g_lock;
Ray g_ray, g_used;
std::uintptr_t g_preview = 0;
std::uint64_t g_checks = 0, g_applied = 0, g_revision = 0;

bool Fresh(const Ray& ray, std::uint64_t now) {
    return ray.tick && now >= ray.tick && now - ray.tick <= kAimFreshnessMs;
}

bool MatchesAim(const Ray& ray, const core::Pose& aim) {
    constexpr core::Vec3 forward{0, 0, -1};
    return core::Length(ray.aim.position - aim.position) <= .08f &&
           core::Dot(core::Rotate(ray.aim.orientation, forward), core::Rotate(aim.orientation, forward)) >= .996f;
}

void* Context(live::Original<decima::BuildabilityContext>& original, void* context, void* request) {
    if (g_scope && !g_scope->applied) {
        g_scope->applied = g_scope->rope_component ? g_scope->rope_input && decima::IsPlacementRequest(request, g_scope->preview)
                                                 : decima::RedirectPlacement(request, g_scope->preview, g_scope->hand);
    }
    return original(context, request);
}

void OffsetRope(live::Original<decima::FieldRopePlacementOffset>& original, void* component, void* transform) {
    if (g_scope && g_scope->rope_component == component && !g_scope->rope_input)
        g_scope->rope_input = decima::RedirectPlacementTransform(transform, g_scope->hand);
    original(component, transform);
}

void Evaluate(live::Original<decima::PlacementUpdate>& original, void* component, Scope* scope) {
    const auto previous = g_scope;
    g_scope = scope;
    __try {
        original(component);
    } __finally {
        g_scope = previous;
    }
}

void Update(live::Original<decima::PlacementUpdate>& original, void* component) {
    const auto now = GetTickCount64();
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    Ray ray;
    std::uint64_t revision = 0;
    if (g_enabled && player && Steered(now) && !AnotherCamera()) {
        const std::lock_guard lock(g_lock);
        if (g_ray.player == player && Fresh(g_ray, now)) ray = g_ray;
        revision = g_revision;
    }
    const auto held = ray.player ? decima::PlayersGun(ray.player, g_tables) : std::nullopt;
    const auto preview = held && held->state == 4 && held->weapon == ray.tool.weapon && held->id == ray.tool.id
                       ? decima::PlacementPreview(*held, g_tables) : 0;
    if (!preview || preview != decima::ImaginaryMeshOwner(component)) {
        original(component);
        return;
    }

    const bool rope = decima::IsFieldRopeMesh(component, g_tables.selector);
    Scope scope{preview, ray.hand, rope ? component : nullptr};
    Evaluate(original, component, &scope);
    const std::lock_guard lock(g_lock);
    ++g_checks;
    if (scope.applied) ++g_applied;
    if (g_revision != revision) return;
    if (!scope.applied) {
        g_preview = 0;
        g_used = {};
        return;
    }
    g_preview = preview;
    g_used = ray;
}

}  // namespace

void StartPlacementAim(const live::Host& host, const decima::GunTables& tables) {
    g_tables = tables;
    auto* update = Find(host, decima::kPlacementUpdate);
    auto* context = Find(host, decima::kBuildabilityContext);
    auto* rope = Find(host, decima::kFieldRopePlacementOffset);
    if (rope) live::Hook<OffsetRope>::Set(host, rope);
    g_enabled = update && context && live::Hook<Context>::Set(host, context) && live::Hook<Update>::Set(host, update);
    if (!g_enabled) host.log("placement aim: native construction route did not match");
}

void StopPlacementAim() {
    g_enabled = false;
    ClearPlacementAim();
    const std::lock_guard lock(g_lock);
    g_checks = g_applied = 0;
}

void FollowPlacementAim(std::uintptr_t player, decima::Gun tool, std::uint64_t tick, const core::Pose& aim,
                        const decima::BodyFrame& hand) {
    if (!g_enabled) return;
    const std::lock_guard lock(g_lock);
    if (g_ray.player != player || g_ray.tool.weapon != tool.weapon) {
        ++g_revision;
        g_used = {};
        g_preview = 0;
    }
    g_ray = {player, tool, tick, aim, hand};
}

void ClearPlacementAim() {
    const std::lock_guard lock(g_lock);
    if (g_ray.tick) ++g_revision;
    g_ray = g_used = {};
    g_preview = 0;
}

bool PlacingByHand(std::uintptr_t player, decima::Gun tool, std::uint64_t now, const core::Pose& aim) {
    if (!g_enabled || !player || reinterpret_cast<std::uintptr_t>(PlayerEntity()) != player ||
        tool.state != 4 || !Steered(now) || AnotherCamera()) return false;
    const auto held = decima::PlayersGun(player, g_tables);
    if (!held || held->state != 4 || held->weapon != tool.weapon || held->id != tool.id) return false;
    const auto preview = decima::VisiblePlacementPreview(*held, g_tables);
    const std::lock_guard lock(g_lock);
    return preview && g_preview == preview && g_used.player == player && g_used.tool.weapon == tool.weapon &&
           g_used.tool.id == tool.id && Fresh(g_used, now) && MatchesAim(g_used, aim);
}

std::optional<PreviewLabel> CurrentPreview(std::uintptr_t player, std::uint64_t now, const core::Pose& aim) {
    if (!g_enabled || !player || PlayerEntity() != reinterpret_cast<const void*>(player) || !Steered(now) || AnotherCamera())
        return {};
    const auto held = decima::PlayersGun(player, g_tables);
    if (!held || held->state != 4) return {};
    const auto read = decima::ReadPlacement(player, g_tables);
    auto label = read && read->tool == held->id ? LabelOf(*read) : std::nullopt;
    if (!label) return {};
    const auto current = decima::PlayersGun(player, g_tables);
    if (!current || current->weapon != held->weapon || current->id != held->id || current->state != held->state) return {};

    const std::lock_guard lock(g_lock);
    if (g_preview != read->preview || g_used.player != player || g_used.tool.weapon != held->weapon ||
        g_used.tool.id != held->id || !Fresh(g_used, now) || !SameSweep(g_used.aim, aim)) return {};
    const auto offset = g_used.hand.Point(*read->position);
    // The applied ray ties the game's right-forward-up frame to the same OpenXR aim that drove it.
    label->target = g_used.aim.position + core::Rotate(g_used.aim.orientation, {offset.x, offset.z, -offset.y});
    return label;
}

std::string PlacementAimReport(std::uintptr_t preview) {
    const std::lock_guard lock(g_lock);
    core::Json json;
    json.Add("hooked", g_enabled.load()).Add("checks", g_checks).Add("applied", g_applied);
    if (preview && preview == g_preview && Fresh(g_used, GetTickCount64())) {
        const auto& hand = g_used.hand;
        char origin[100]{}, forward[100]{};
        std::snprintf(origin, sizeof origin, "[%.17g,%.17g,%.17g]", hand.position[0], hand.position[1], hand.position[2]);
        std::snprintf(forward, sizeof forward, "[%.9g,%.9g,%.9g]", hand.forward.x, hand.forward.y, hand.forward.z);
        json.Add("sample_tick", g_used.tick).Raw("origin", origin).Raw("forward", forward);
    }
    return json.Text();
}

}  // namespace ds2
