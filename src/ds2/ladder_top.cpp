#include "ds2/ladder_top.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <optional>

#include "core/json.h"
#include "decima/ladder_top.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

const live::Host* g_host = nullptr;
const std::atomic<double>* g_on = nullptr;
std::atomic<bool> g_tried = false;

std::mutex g_lock;
struct Ends {
    std::uint64_t refused = 0, at = 0;
    std::optional<decima::LadderEnd> last;
} g_ends;

bool Ahead(live::Original<decima::LadderExit>& original, void* plugin) {
    const bool rock = g_on && *g_on == 2;
    if (!rock && original(plugin)) return true;
    const auto now = GetTickCount64();
    const auto end = Steered(now) ? decima::ReadLadderEnd(plugin, PlayerEntity()) : std::nullopt;
    if (!end) return rock && original(plugin);  // somebody else's, or not in VR
    bool says = false;
    {
        const std::lock_guard lock(g_lock);
        says = now - g_ends.at > 3000;
        ++g_ends.refused;
        g_ends.at = now;
        g_ends.last = end;
    }
    if (says) {
        char line[200];
        std::snprintf(line, sizeof line, "ladder: the game does not take him off the top: %s ahead, %s",
                      rock ? "refused by ladder.top" : end->ahead_blocked ? "blocked" : "nothing", end->edge ? "an edge" : "no edge");
        g_host->log(line);
    }
    return false;
}

}  // namespace

void StartLadderTop(const live::Host& host) {
    if (g_tried.exchange(true)) return;
    g_host = &host;
    auto* front = Find(host, decima::kLadderFrontExit);
    if (front) g_on = host.value("ladder.top", 1);
    if (!front || !live::Hook<Ahead>::Set(host, front)) host.log("ladder: nobody hears what the game says at the top of a ladder");
}

void StopLadderTop() {
    g_tried = false;
    g_on = nullptr;
    const std::lock_guard lock(g_lock);
    g_ends = {};
}

// It is asked while the stick goes up. Whether in every frame has not been seen.
bool LadderTopRefused(std::uint64_t now) {
    constexpr std::uint64_t kFreshMs = 600;
    const std::lock_guard lock(g_lock);
    return g_ends.at && now >= g_ends.at && now - g_ends.at <= kFreshMs;
}

std::string LadderTopReport() {
    const std::lock_guard lock(g_lock);
    core::Json json;
    json.Add("refused", g_ends.refused);
    if (g_ends.last) json.Add("ahead_blocked", g_ends.last->ahead_blocked).Add("edge", g_ends.last->edge).Add("edge_height", g_ends.last->edge_height);
    return json.Text();
}

}  // namespace ds2
