#include "ds2/care_action.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <string_view>

#include "core/json.h"
#include "decima/camera_look.h"
#include "ds2/care_hands.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kAskedMs = 250;

decima::CareOffer* g_offer = nullptr;
std::atomic<std::uint64_t> g_asked_at = 0, g_leave_at = 0;
std::atomic<unsigned> g_offers = 0, g_sets = 0, g_turns = 0, g_takes = 0, g_ends = 0;  // for the report
decltype(live::Host::log) g_log = nullptr;
struct {
    const void* player = nullptr;
    std::uint64_t at = 0;
} g_cared;  // the game's thread: who was last seen in the action, and when

bool Recent(const std::atomic<std::uint64_t>& asked, std::uint64_t now) {
    const auto at = asked.load();
    return at && (at > now || now - at <= kAskedMs);
}

}  // namespace

const std::optional<decima::CareTables>& GameCare() {
    static const auto tables = decima::ResolveCareTables();
    return tables;
}

void StartCare(const live::Host& host) {
    g_log = host.log;
    auto* place = Find(host, decima::kCareOffer);
    g_offer = decima::IsCareOffer(place) ? reinterpret_cast<decima::CareOffer*>(place) : nullptr;
    if (!g_offer) host.log("care: the game does not offer its care action in this first person");
}

void SayCare(const char* line) {
    if (g_log) g_log(line);
}

void BeforeCareChoice(void* module, bool ours) noexcept {
    if (ours && decima::KeepWalkingSet(module)) ++g_sets;
}

void AfterCareChoice(void* module, bool ours) noexcept {
    if (!ours || !g_offer || !Recent(g_asked_at, GetTickCount64())) return;
    g_offer(module);
    ++g_offers;
}

void BeforeCareCamera(void* mode, const void* player) noexcept {
    constexpr std::uint64_t kOverMs = 1000;
    const auto now = GetTickCount64();
    if (decima::CameraActionOf(player) == decima::CameraAction::Care) {
        const auto& tables = GameCare();
        const auto at = reinterpret_cast<std::uintptr_t>(player);
        const auto run = tables ? decima::RunningCare(at, *tables) : std::nullopt;
        if (run && run->room) return;  // its camera is the room's
        g_cared = {player, now};
        if (run && Recent(g_leave_at, now)) {
            if (decima::EndCare(at, *tables)) ++g_ends;
        } else if (run && decima::TakeThePod(at, *tables)) ++g_takes;
    }
    const bool just_over = player && g_cared.player == player && now - g_cared.at <= kOverMs;
    if (decima::ForgetCareTurn(mode, player, just_over)) ++g_turns;
}

bool CareCommand(const char* request, char* answer, std::size_t size) {
    const std::string_view asked(request);
    if (asked != "care ask" && asked != "care status" && asked != "care leave") return false;
    const auto now = GetTickCount64();
    if (asked == "care ask") g_asked_at = now;
    if (asked == "care leave") g_leave_at = now;
    const auto& tables = GameCare();
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    const auto care = tables ? decima::ReadCare(player, *tables) : std::nullopt;
    if (!care) {
        std::snprintf(answer, size, "%s", core::Json().Add("ok", false).Add("why", tables ? "no player" : "another build").Text().c_str());
        return true;
    }
    const auto run = decima::RunningCare(player, *tables).value_or(decima::CareRun{});
    static std::atomic<bool> said = false;
    if (care->active && !care->stick && g_log && !said.exchange(true))
        g_log("care: the game wants the controller's motion sensor, so the hands cannot rock the pod");
    std::snprintf(answer, size, "%s", core::Json().Add("ok", true).Add("offered", care->offered).Add("active", care->active)
        .Add("pace", care->pace).Add("least", care->least).Add("most", care->most).Add("stick", care->stick)
        .Add("counts", care->counts).Add("ahead", care->ahead).Add("locked", care->locked)
        .Add("action", care->action).Add("words", care->words).Add("listed", care->listed).Add("disabled", care->disabled)
        .Add("phase", run.phase).Add("wanted", run.wanted).Add("stage", run.stage).Add("room", run.room)
        .Add("asked", Recent(g_asked_at, now)).Add("offers", g_offers.load()).Add("sets", g_sets.load()).Add("turns", g_turns.load())
        .Add("takes", g_takes.load()).Add("ends", g_ends.load()).Raw("pod", CareHandsReport())
        .Text().c_str());
    return true;
}

}  // namespace ds2
