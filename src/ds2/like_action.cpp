#include "ds2/like_action.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

#include "core/json.h"
#include "core/live.h"
#include "decima/camera_look.h"
#include "decima/like_offer.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kFreshMs = 200;  // how old the last look may be, and how long a wish waits for the next

const std::atomic<double>* g_switch = nullptr;
decltype(live::Host::log) g_log = nullptr;
const void* g_step = nullptr;           // the game's function, once it is hooked
std::atomic<bool> g_measures = false;  // somebody wants to know how far the nearest one is
std::mutex g_lock;
struct {
    std::uint64_t at = 0;  // of the last look
    decima::LikeOffer offer;
    std::optional<decima::LikeThings> things;
    std::uint64_t wish = 0;  // when it was taken
    unsigned looks = 0, offers = 0, asked = 0, given = 0, lost = 0;
} g_seen;  // under the lock

bool On() { return g_step && g_switch && g_switch->load() == 1; }

bool FreshLocked(std::uint64_t now) { return g_seen.at && now >= g_seen.at && now - g_seen.at <= kFreshMs; }

// Whether this look is the one that answers. A wish that finds nothing on offer any more is over.
bool TakeWish(std::uint64_t now, const decima::LikeOffer& offer) {
    const std::lock_guard lock(g_lock);
    g_seen.offers += offer.open && !(g_seen.offer.open && g_seen.offer.thing == offer.thing);
    g_seen.at = now, g_seen.offer = offer;
    ++g_seen.looks;
    const auto wish = std::exchange(g_seen.wish, 0);
    if (!wish) return false;
    const bool gives = offer.open && now >= wish && now - wish <= kFreshMs;
    g_seen.lost += !gives;
    return gives;
}

void OnLike(live::Original<decima::LikeStep>& original, void* plugin, float seconds) {
    const auto now = GetTickCount64();
    const auto at = reinterpret_cast<std::uintptr_t>(plugin);
    const auto player = On() && Steered(now) ? reinterpret_cast<std::uintptr_t>(PlayerEntity()) : 0;
    if (!player || !decima::LikesFor(at, player)) {
        original(plugin, seconds);
        return;
    }
    const auto offer = decima::ReadLikeOffer(at);
    const bool gives = TakeWish(now, offer);
    {
        const decima::LookingAroundAside aside(decima::FlagsOfAction(plugin));
        const decima::LikeAnswer answer(gives ? at : 0);
        original(plugin, seconds);
    }
    const auto things = g_measures.exchange(false) ? decima::ReadLikeThings(g_step, player) : std::nullopt;
    const bool given = gives && decima::LikeGiven(at, offer.thing);
    if (gives && g_log) g_log(given ? "like: the game gave one" : "like: the game did not take the answer");
    if (!gives && !things) return;
    const std::lock_guard lock(g_lock);
    if (things) g_seen.things = things;
    g_seen.given += given;
    g_seen.lost += gives && !given;
}

}  // namespace

void StartLikes(const live::Host& host) {
    g_log = host.log;
    g_switch = host.value("like.thumb", 1);
    auto* place = Find(host, decima::kLikeStep);
    g_step = place && live::Hook<OnLike>::Set(host, place) ? place : nullptr;
    if (!g_step) host.log("like: no like by hand in this build of the game");
}

unsigned LikesGiven() {
    const std::lock_guard lock(g_lock);
    return g_seen.given;
}

bool LikeCommand(const char* request, char* answer, std::size_t size) {
    const std::string_view asked(request);
    if (asked != "like ask" && asked != "like look" && asked != "like status") return false;
    const auto now = GetTickCount64();
    const bool wants = asked == "like ask";
    if (asked == "like status") g_measures = true;
    const std::lock_guard lock(g_lock);
    const bool fresh = On() && FreshLocked(now), offered = fresh && g_seen.offer.open, taken = wants && offered;
    if (taken) g_seen.wish = now, ++g_seen.asked;
    if (wants && fresh && !taken && g_log)
        g_log(g_seen.offer.refused ? "like: a thumb up, but this one may not be liked, or not again" : "like: a thumb up, but the game offers no like here");
    core::Json json;
    json.Add("ok", g_step != nullptr).Add("on", On()).Add("fresh", fresh).Add("offered", offered)
        .Add("refused", fresh && g_seen.offer.refused).Add("taken", taken).Add("looks", g_seen.looks).Add("offers", g_seen.offers)
        .Add("asked", g_seen.asked).Add("given", g_seen.given).Add("lost", g_seen.lost);
    if (g_seen.things) {
        json.Add("things", g_seen.things->count);
        if (g_seen.things->nearest) json.Add("nearest", *g_seen.things->nearest);
    }
    std::snprintf(answer, size, "%s", json.Text().c_str());
    return true;
}

}  // namespace ds2
