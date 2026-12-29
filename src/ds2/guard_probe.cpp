#include "ds2/guard_probe.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <mutex>
#include <optional>
#include <utility>

#include "core/guard_feel.h"
#include "core/json.h"
#include "decima/arm_pose.h"
#include "decima/guard_damage.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

struct Impact {
    std::uint64_t serial, tick;
    decima::AttackDamage before, after;
    std::optional<std::array<bool, 2>> sides;
};
struct Evaluation {
    const void* context;
    const void* attack;
    std::optional<std::array<bool, 2>> sides;
};
thread_local Evaluation* g_evaluation = nullptr;
std::mutex g_lock;
bool g_tried = false;
std::atomic<bool> g_ready = false;
const void* g_player = nullptr;
std::array<Impact, 16> g_hits{};
std::uint64_t g_count = 0;
const live::Host* g_host = nullptr;
constexpr int kLines = 200;  // a long fight must not fill the log
int g_lines = 0;
core::GuardFeel g_feel;

// The log stops after `kLines` hits. This goes on for the whole session, and also tells which kinds decima::CloseBlow lacks.
struct KindCount {
    std::uint16_t kind = 0;
    std::uint32_t open = 0, softened = 0, stopped = 0, felt = 0;
};
std::array<KindCount, 40> g_kinds{};
std::size_t g_known = 0;
std::uint32_t g_others = 0;  // hits of kinds that had no place left

// Under `g_lock`.
void Count(std::uint16_t kind, bool guarded, bool stopped, bool felt) {
    std::size_t at = 0;
    while (at < g_known && g_kinds[at].kind != kind) ++at;
    if (at == g_kinds.size()) return void(++g_others);
    if (at == g_known) g_kinds[g_known++] = {kind};
    auto& count = g_kinds[at];
    ++(!guarded ? count.open : stopped ? count.stopped : count.softened);
    if (felt) ++count.felt;
}

void Classify(live::Original<decima::GuardDamage>& original, void* context, void* attack) {
    original(context, attack);
    if (g_evaluation && g_evaluation->context == context && g_evaluation->attack == attack)
        g_evaluation->sides = decima::ReadGuardClassification(context);
}

void Reduce(live::Original<decima::GuardDamage>& original, void* context, void* attack) {
    const auto now = GetTickCount64();
    const auto* player = g_ready && Steered(now) && !AnotherCamera() ? PlayerEntity() : nullptr;
    if (!decima::GuardContextOwns(context, player)) return original(context, attack);
    const auto before = decima::ReadAttackDamage(attack);
    Evaluation evaluation{context, attack, {}};
    auto* outer = std::exchange(g_evaluation, &evaluation);
    original(context, attack);
    g_evaluation = outer;
    const auto after = decima::ReadAttackDamage(attack);
    if (!before || !after || before->kind != after->kind ||
        player != PlayerEntity() || !decima::GuardContextOwns(context, player)) return;

    if (g_lines < kLines && ++g_lines) g_host->log(("guard: " + decima::DescribeHit(*before, *after, evaluation.sides)).c_str());
    // The game asks about the sides only with the guard up. When it names neither it only softened the blow, as it did with every
    // one that was recorded.
    const auto& sides = evaluation.sides;
    const bool stopped = sides && ((*sides)[0] || (*sides)[1]);
    const auto body = sides && decima::CloseBlow(before->kind) ? decima::ReadEntityFrame(player) : std::nullopt;
    // In the world, and away from who struck, as the mod's own fists give it to the game.
    const core::Vec3 push{before->channels[0], before->channels[1], before->channels[2]};
    const std::lock_guard lock(g_lock);
    const bool felt = body && g_feel.Hit(now, {body->Direction(push), stopped});
    Count(before->kind, sides.has_value(), stopped, felt);
    if (g_player != player) {
        g_player = player;
        g_count = 0;
    }
    auto& hit = g_hits[g_count % g_hits.size()];
    hit = {++g_count, now, *before, *after, evaluation.sides};
}

std::string Channels(const decima::AttackDamage& attack) {
    char text[96];
    const auto& [a, b, c, d] = attack.channels;
    std::snprintf(text, sizeof text, "[%.9g,%.9g,%.9g,%.9g]", a, b, c, d);
    return text;
}

}  // namespace

void StartGuardProbe(const live::Host& host) {
    if (g_tried) return;
    g_tried = true;
    g_host = &host;
    auto* reducer = Find(host, decima::kGuardReducer);
    auto* classifier = Find(host, decima::kGuardClassifier);
    g_ready = decima::GuardDamageSites(reducer, classifier) && live::Hook<Classify>::Set(host, classifier) &&
              live::Hook<Reduce>::Set(host, reducer);
}

void StopGuardProbe() {
    g_ready = g_tried = false;
    const std::lock_guard lock(g_lock);
    g_player = nullptr;
    g_count = 0;
    g_feel = {};
    g_known = 0;
    g_others = 0;
}

std::array<core::Tick, 2> TakeGuardTicks(std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    return g_feel.Take(now);
}

std::string GuardHitsJson() {
    const std::lock_guard lock(g_lock);
    std::string rows;
    for (std::size_t i = 0; i < g_known; ++i) {
        const auto& count = g_kinds[i];
        rows += (i ? ", " : "") + core::Json().Add("kind", count.kind).Add("open", count.open).Add("softened", count.softened)
            .Add("stopped", count.stopped).Add("felt", count.felt).Text();
    }
    return core::Json().Add("ready", g_ready.load()).Raw("kinds", '[' + rows + ']').Add("others", g_others).Text();
}

std::string GuardImpactReport() {
    const auto* player = PlayerEntity();
    const std::lock_guard lock(g_lock);
    const auto count = player && player == g_player ? g_count : 0;
    std::string rows = "[";
    for (auto i = count > g_hits.size() ? count - g_hits.size() : 0; i < count; ++i) {
        const auto& hit = g_hits[i % g_hits.size()];
        auto row = core::Json().Add("serial", hit.serial).Add("tick", hit.tick).Add("kind", hit.before.kind)
            .Raw("before", Channels(hit.before)).Raw("after", Channels(hit.after));
        if (hit.sides) row.Add("left", (*hit.sides)[0]).Add("right", (*hit.sides)[1]);
        if (rows.size() > 1) rows += ',';
        rows += row.Text();
    }
    return core::Json().Add("ok", g_ready.load()).Add("count", count).Raw("hits", rows + ']').Text();
}

}  // namespace ds2
