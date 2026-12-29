#include "ds2/sign_action.h"

#include <windows.h>

#include <atomic>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "core/ideas.h"
#include "core/json.h"
#include "core/live.h"
#include "core/sign_page.h"
#include "decima/sign_list.h"
#include "ds2/file_saver.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kFreshMs = 1000;   // how old the list may be that a page is made from
constexpr std::uint64_t kWaitMs = 1000;    // how long a wish waits for the game's update
constexpr std::uint64_t kStandsMs = 5000;  // how long the world is watched for the new sign

decltype(live::Host::log) g_log = nullptr;
decima::FillSigns* g_fill = nullptr;
std::optional<decima::SignTables> g_tables;
std::optional<decima::HandTables> g_hands;
std::atomic<bool> g_hooked = false;
std::filesystem::path g_file;  // the signs that he used last, for the next session
std::optional<FileSaver> g_saver;

std::mutex g_lock;
struct {
    std::uint64_t updates = 0, at = 0;  // at: of the last look that found the list good
    bool wants = false;
    std::optional<core::SignList> list;
    core::LatestSigns latest;
    std::optional<std::uint8_t> wish;
    std::uint64_t wished = 0;
    unsigned looks = 0, asked = 0, taken = 0, stood = 0;
    const char* result = "none";
    std::optional<int> before;  // signs in the world as the last one was requested
    std::uint64_t until = 0;
} g_seen;  // under the lock

bool On() { return g_hooked && core::Ideas::On(core::Idea::Sign); }

void SaveLatestLocked() {
    if (g_file.empty()) return;
    std::string text;
    for (const auto type : g_seen.latest.all()) text += std::to_string(type) + "\n";
    if (!g_saver) g_saver.emplace([](const std::string& line) { if (g_log) g_log(line.c_str()); });
    g_saver->Save(g_file, std::move(text));
}

void ReadLatest() {
    std::ifstream in(g_file);
    std::array<int, core::LatestSigns::kMost> types{};
    std::size_t count = 0;
    while (count < types.size() && in >> types[count]) ++count;
    while (count--)
        if (types[count] >= 0 && types[count] <= core::Sign::kLast) g_seen.latest.Used(static_cast<std::uint8_t>(types[count]));
}

void Say(const char* what, std::uint8_t type) {
    char line[96];
    std::snprintf(line, sizeof line, "sign %u: %s", type, what);
    if (g_log) g_log(line);
}

// On the manager's own thread, right before it looks for a request. There the game fills this list too, after a change of its signs.
void OnServe(live::Original<decima::ServeSigns>& original, void* manager, float seconds) {
    const auto now = GetTickCount64();
    std::optional<std::uint8_t> wish;
    bool wants = false;
    {
        const std::lock_guard lock(g_lock);
        ++g_seen.updates;
        if (g_seen.wish && (now < g_seen.wished || now - g_seen.wished > kWaitMs)) g_seen.wish.reset(), g_seen.result = "too late";
        wish = std::exchange(g_seen.wish, std::nullopt);
        wants = std::exchange(g_seen.wants, false) || wish;
    }
    const bool may = wants && On() && Steered(now) && !AnotherCamera() && decima::SignsAreOurs(manager, *g_tables);
    std::optional<core::SignList> list;
    bool asked = false;
    std::optional<int> before;
    if (may) {
        g_fill(manager);
        list = decima::ReadSigns(*g_tables);
        if (wish && list) {
            before = decima::SignsInWorld(*g_tables);
            asked = decima::RequestSign(*g_tables, *wish);
        }
    }
    original(manager, seconds);
    const bool taken = asked && !decima::SignRequested(*g_tables, *wish);
    const std::lock_guard lock(g_lock);
    if (list) g_seen.list = std::move(list), g_seen.at = now, ++g_seen.looks;
    if (wish) {
        g_seen.result = !may ? "not now" : !asked ? "refused" : taken ? "taken" : "left lying";
        g_seen.asked += asked, g_seen.taken += taken;
        Say(g_seen.result, *wish);
        if (taken) {
            g_seen.latest.Used(*wish);
            g_seen.before = before, g_seen.until = now + kStandsMs;
            SaveLatestLocked();
        }
    }
    if (g_seen.before) {
        const auto count = decima::SignsInWorld(*g_tables);
        if (count && *count > *g_seen.before) ++g_seen.stood, g_seen.result = "stands", g_seen.before.reset();
        else if (now > g_seen.until) g_seen.before.reset();
    }
}

}  // namespace

void StartSigns(const live::Host& host) {
    g_log = host.log;
    const auto* fill = Find(host, decima::kFillSigns);
    g_fill = reinterpret_cast<decima::FillSigns*>(const_cast<void*>(static_cast<const void*>(fill)));
    g_tables = decima::ResolveSigns(fill);
    g_hands = decima::ResolveHandTables();
    if (host.folder) g_file = std::filesystem::path(host.folder) / "signs-latest.txt";
    {
        const std::lock_guard lock(g_lock);
        g_seen = {};
        ReadLatest();
    }
    auto* serve = Find(host, decima::kServeSigns);
    g_hooked = g_fill && g_tables && serve && live::Hook<OnServe>::Set(host, serve);
    if (!g_hooked) host.log("sign: no signs from the wheel in this build of the game");
}

void StopSigns() {
    g_hooked = false;
    const std::lock_guard lock(g_lock);
    g_file.clear();   // an update that still runs begins no other thread
    g_saver.reset();  // after the last word was written
}

bool SignsOffered(const decima::HandState& hands) { return On() && hands.action == 1 && decima::MaySign(hands); }

std::optional<core::GearList> SignWheel(core::SignGroup group, unsigned page, std::uint64_t now) {
    if (!On()) return core::GearList{};
    const std::lock_guard lock(g_lock);
    if (g_seen.list && now >= g_seen.at && now - g_seen.at <= kFreshMs) return core::ListSigns(*g_seen.list, g_seen.latest, group, page);
    g_seen.wants = true;
    return {};
}

void PutSign(unsigned slot, std::uint64_t now) {
    const auto type = core::SignOfSlot(slot);
    if (!type || !On()) return;
    const std::lock_guard lock(g_lock);
    g_seen.wish = type, g_seen.wished = now, g_seen.result = "waiting";
}

bool SignCommand(const char* request, char* answer, std::size_t size) {
    const std::string_view asked(request);
    constexpr std::string_view put = "sign put ";
    if (asked != "sign list" && asked != "sign status" && !asked.starts_with(put)) return false;
    const auto now = GetTickCount64();
    bool ok = On();
    if (asked.starts_with(put)) {
        unsigned type = 0;
        const auto* end = asked.data() + asked.size();
        const auto parsed = std::from_chars(asked.data() + put.size(), end, type);
        ok = ok && parsed.ec == std::errc{} && parsed.ptr == end && type <= core::Sign::kLast;
        if (ok) PutSign(core::SlotOfSign(static_cast<std::uint8_t>(type)), now);
    }
    const auto hands = g_hands ? decima::ReadHandState(reinterpret_cast<std::uintptr_t>(PlayerEntity()), *g_hands) : std::nullopt;
    const auto leave = hands ? decima::MaySign(*hands) : decima::SignLeave{false, true};
    core::Json json;
    const std::lock_guard lock(g_lock);
    json.Add("ok", ok).Add("hooked", g_hooked.load()).Add("on", On()).Add("updates", g_seen.updates).Add("looks", g_seen.looks)
        .Add("enabled", leave.enabled).Add("forbidden", leave.refused).Add("asked", g_seen.asked).Add("taken", g_seen.taken)
        .Add("stood", g_seen.stood).Add("result", g_seen.result);
    if (const auto world = g_tables ? decima::SignsInWorld(*g_tables) : std::nullopt) json.Add("world", *world);
    if (g_seen.list) {
        // Number, kind and refusal of each, and how many have a name. Never the names: they go to the wheel alone.
        std::string rows;
        unsigned named = 0;
        for (const auto& sign : g_seen.list->all()) {
            named += sign.name[0] != 0;
            rows += (rows.empty() ? "" : " ") + std::to_string(sign.type) + ":" + std::to_string(static_cast<unsigned>(sign.group)) + ":" +
                    std::to_string(static_cast<unsigned>(sign.refusal));
        }
        json.Add("count", g_seen.list->count).Add("named", named).Add("age", now - g_seen.at).Add("signs", rows);
    }
    if (asked == "sign list") g_seen.wants = true;
    std::snprintf(answer, size, "%s", json.Text().c_str());
    return true;
}

}  // namespace ds2
