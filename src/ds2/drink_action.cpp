#include "ds2/drink_action.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "core/canteen_drink.h"
#include "core/json.h"
#include "core/live.h"
#include "decima/drink.h"
#include "ds2/hand_cargo.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kListensMs = core::CanteenReads::kListensMs, kWishMs = 1000;  // how long an answer is kept up, and a wish that the game does not take
constexpr float kInHand = .15f;  // metres from the palm: 5 to 9 cm while it is there, and 0.7 m at the hip

const std::optional<decima::DrinkTables>& Game() {
    static const auto tables = decima::ResolveDrinkTables();
    return tables;
}

decltype(live::Host::log) g_log = nullptr;
std::atomic<std::uint64_t> g_listens_at = 0, g_asked_at = 0;
std::atomic<unsigned> g_requests = 0;
core::CanteenReads g_reads;  // the game's thread
std::mutex g_lock;
struct {
    std::uint64_t at = 0;
    decima::DrinkState now;
    decima::CanteenWater water;  // as it was last read
    std::optional<core::Vec3> place;
    std::optional<float> gap;  // from the left palm
    unsigned asks = 0, begun = 0;
} g_seen;  // under the lock
struct {
    std::uint64_t since = 0;  // of the wish that the game has from here
    bool drank = false;
    std::uint64_t in_hand = 0;  // when it was last seen there
} g_wish;  // the game's thread

std::string Numbers(const char* form, float a, float b, float c) {
    char text[80];
    std::snprintf(text, sizeof text, form, a, b, c);
    return text;
}

}  // namespace

void StartDrinks(const live::Host& host) { g_log = host.log; }

void FeelCanteen(std::uint64_t now, const HandsNow& hands) {
    const bool busy = g_wish.since || g_wish.drank;
    if (!g_reads.Place(now, g_requests.load(), g_listens_at.load(), busy)) return;
    const auto& tables = Game();
    const auto drink = tables ? decima::ReadDrink(hands.player, *tables) : std::nullopt;
    if (!drink) {
        g_wish.drank = false;
        return;
    }
    const auto wish = g_asked_at.exchange(0);
    bool asked = false;
    if (wish && !g_wish.since && !(now > wish && now - wish > kListensMs) && decima::AskToDrink(hands.player, *tables, true))
        g_wish.since = now, asked = true;
    // The game takes the wish up at its next step. One that it may not follow now is no wish for later.
    else if (g_wish.since && (drink->drinks || now - g_wish.since > kWishMs)) {
        if (!drink->drinks) decima::AskToDrink(hands.player, *tables, false);
        if (g_log) g_log(drink->drinks ? "canteen: the game drinks" : "canteen: the game may not drink now");
        g_wish.since = 0;
    }
    const auto place = drink->place ? std::optional(hands.body.Point(drink->place->position)) : std::nullopt;
    const auto gap = place && hands.palms[0] ? std::optional(core::Length(*hands.palms[0] - *place)) : std::nullopt;
    const auto water = g_reads.Water(now) ? std::optional(decima::ReadCanteenWater(hands.player)) : std::nullopt;
    const std::lock_guard guard(g_lock);
    g_seen.at = now, g_seen.now = *drink, g_seen.asks += asked, g_seen.begun += drink->drinks && !g_wish.drank;
    g_wish.drank = drink->drinks;
    g_seen.place = place, g_seen.gap = gap;
    if (water) g_seen.water = *water;
    if (drink->drinks && g_seen.gap && *g_seen.gap <= kInHand) g_wish.in_hand = now;
}

bool CanteenInHand(std::uint64_t now) { return g_wish.in_hand && now - g_wish.in_hand <= 100; }

std::optional<CanteenStock> CanteenForWheel(std::uintptr_t player) {
    const auto& tables = Game();
    const auto drink = tables ? decima::ReadDrink(player, *tables) : std::nullopt;
    if (!drink || !drink->carried) return {};
    const auto [water, holds] = decima::ReadCanteenWater(player);
    if (!(holds > 0)) return {};  // the game does not say
    const float share = std::clamp(water / holds, 0.f, 1.f);
    return CanteenStock{static_cast<std::uint8_t>(std::lround(share * 100)), !(water > 0)};
}

bool DrinkCommand(const char* request, char* answer, std::size_t size) {
    const std::string_view asked(request);
    if (constexpr std::string_view kNote = "drink note "; asked.starts_with(kNote)) {
        if (g_log) g_log(("canteen: " + std::string(asked.substr(kNote.size()))).c_str());
        std::snprintf(answer, size, "{\"ok\": true}");
        return true;
    }
    if (asked != "drink ask" && asked != "drink status") return false;
    const auto now = GetTickCount64();
    g_listens_at = now;
    ++g_requests;
    if (asked == "drink ask") g_asked_at = now;
    const std::lock_guard guard(g_lock);
    core::Json json;
    const bool fresh = g_seen.at && now - g_seen.at <= kListensMs;
    json.Add("ok", Game().has_value()).Add("fresh", fresh);
    if (fresh) {
        const auto& is = g_seen.now;
        json.Add("carried", is.carried).Add("walks", is.walks).Add("drinks", is.drinks).Add("asked", is.asked).Add("water", g_seen.water.water)
            .Add("holds", g_seen.water.holds).Add("asks", g_seen.asks).Add("begun", g_seen.begun);
        if (const auto& at = g_seen.place) json.Raw("at", Numbers("[%.3f, %.3f, %.3f]", at->x, at->y, at->z));
        if (g_seen.gap) json.Add("left", *g_seen.gap);
    }
    std::snprintf(answer, size, "%s", json.Text().c_str());
    return true;
}

}  // namespace ds2
