#include "ds2/far_mark.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "core/head_anchor.h"
#include "core/ideas.h"
#include "core/json.h"
#include "core/live.h"
#include "decima/far_mark.h"
#include "decima/mission_marker.h"
#include "decima/near_camera.h"
#include "ds2/find.h"
#include "ds2/steering.h"
#include "ds2/view_probe.h"
#include "ds2/view_report.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kOpenMs = 250;  // the camera's thread hears of the circle from the session's

std::uintptr_t g_first_person = 0;
bool g_installed = false;
std::atomic<bool> g_on = true;
const std::atomic<double>* g_in_circle = nullptr;
std::atomic<unsigned> g_in_sight = 0;  // marks that the circle showed last
std::atomic<std::uint64_t> g_open_at = 0;
struct ViewSample {
    const void* player = nullptr;
    std::uint64_t at = 0;
    bool Current(const void* owner, std::uint64_t now) const {
        return owner && owner == player && at && (now < at || now - at <= kOpenMs);
    }
};
std::atomic<ViewSample> g_visor{}, g_compass{};
struct RideHit {
    ViewSample sample;
    unsigned camera = 0;
    std::uint64_t board = 0;
};
std::atomic<RideHit> g_hit{};
std::atomic<unsigned> g_offered = 0, g_turned = 0, g_pressed = 0;  // for the report
std::mutex g_lock;
ViewSample g_compass_hit;
std::optional<decima::LookedAt> g_looked;
decima::MarkReading g_reading;

// Session thread only. The game can accept a button without placing a marker.
struct Confirmation {
    ViewSample press;
    std::array<double, 3> place{};
    std::optional<decima::Marks> before;
};
std::optional<Confirmation> g_pending;
bool g_refused = false;

bool On() { return g_on && core::Ideas::On(core::Idea::Mark); }
bool Open(std::uint64_t now) {
    const auto at = g_open_at.load();
    return On() && at && (at > now || now - at <= kOpenMs);
}

const void* VisorRider(std::uint64_t now) {
    const auto request = g_visor.load();
    if (!request.player || !request.Current(PlayerEntity(), now) || !On() || AnotherCamera()) return nullptr;
    return RideCamera() || CurrentBoardVisit() || decima::RidesCarrier(request.player) ? request.player : nullptr;
}

const void* CompassWalker(std::uint64_t now) {
    const auto request = g_compass.load();
    if (!request.player || !On() || Open(now) || !request.Current(RestPlayer(now), now)) return nullptr;
    return request.player;
}

// The host's fault fence can skip C++ destructors, so the camera's own direction comes back before a fault reaches it.
void LookWithHead(live::Original<decima::LookPlace>& original, void* mode, float seconds, const decima::LookTurn& turn) {
    __try {
        original(mode, seconds);
    } __finally {
        const DWORD error = GetLastError();
        decima::PutLookBack(mode, turn);
        SetLastError(error);
    }
}

void OnLookPlace(live::Original<decima::LookPlace>& original, void* mode, float seconds) {
    DWORD error = GetLastError();
    const auto now = GetTickCount64();
    const auto* rider = VisorRider(now);
    const auto* walker = rider ? nullptr : CompassWalker(now);
    const bool own = walker && decima::PlayersOwnView(mode) && decima::PlayerOf(mode) == walker;
    const auto look = rider || own || Open(now) ? WantedLook(now) : std::nullopt;
    const auto ride = rider ? RideHit{{rider, now}, RideCamera(), CurrentBoardVisit()} : RideHit{};
    const auto turn = look ? decima::TurnLook(mode, g_first_person, *look, rider) : std::nullopt;
    if (!turn) {
        if (rider) g_hit.store({});
        if (walker) {
            const std::lock_guard lock(g_lock);
            g_compass_hit = {};
        }
        SetLastError(error);
        original(mode, seconds);
        return;
    }
    SetLastError(error);
    LookWithHead(original, mode, seconds, *turn);
    error = GetLastError();
    ++g_turned;
    const auto looked = decima::ReadLookedAt(mode);
    if (rider) g_hit.store(looked && looked->found ? ride : RideHit{});
    {
        const std::lock_guard lock(g_lock);
        g_looked = looked;
        g_compass_hit = own && looked && looked->found ? ViewSample{walker, now} : ViewSample{};
    }
    SetLastError(error);
}

}  // namespace

void StartFarMark(const live::Host& host, std::uintptr_t first_person) {
    g_first_person = first_person;
    g_in_circle = host.value("mark.circle", 1);
    auto* place = Find(host, decima::kLookPlace);
    g_installed = decima::IsLookPlace(place) && live::Hook<OnLookPlace>::Set(host, place);
    if (!g_installed) host.log("look far: the trigger marks nothing in this build of the game, and closes the circle");
}

void OfferFarMark(void* module, bool ours) noexcept {
    if (!ours || !g_installed) return;
    const auto now = GetTickCount64();
    const auto* owner = VisorRider(now);
    if (!owner) owner = CompassWalker(now);
    if (!owner && !(Open(now) && RestPlayer(now))) return;
    if (decima::OfferMark(module, g_first_person, owner)) ++g_offered;
}

void AimRideMark(bool open, std::uint64_t now) {
    const auto* rider = open && g_installed && On() && !AnotherCamera() ? PlayerEntity() : nullptr;
    const auto previous = g_visor.load();
    if (!rider && !previous.player) return;
    if (!previous.Current(rider, now)) g_hit.store({});
    g_visor.store({rider, now});
}

bool RideMarkReady(std::uint64_t now) {
    const auto* rider = VisorRider(now);
    if (!rider) return false;
    const auto hit = g_hit.load();
    if (!hit.sample.Current(rider, now) || hit.camera != RideCamera() || hit.board != CurrentBoardVisit()) return false;
    // A cached offer from before the exit button became available could get the player off the vehicle.
    static const auto tables = decima::ResolveRideTables();
    const auto reading = tables ? decima::ReadMarkOffer(reinterpret_cast<std::uintptr_t>(rider), *tables) : std::nullopt;
    return reading && reading->offer == core::MarkOffer::Ready;
}

bool RideMarkOwnsExit(const void* player, std::uint64_t now) {
    return g_visor.load().Current(player, now);
}

void AimCompassMark(bool open, std::uint64_t now) {
    if (!now) g_pending.reset(), g_refused = false;
    const auto* player = open && g_installed && On() && !Open(now) ? RestPlayer(now) : nullptr;
    const auto previous = g_compass.load();
    if (!player && !previous.player) return;
    if (!previous.Current(player, now)) {
        const std::lock_guard lock(g_lock);
        g_compass_hit = {};
    }
    g_compass.store({player, now});
}

bool CompassMarkOpen(std::uint64_t now) { return CompassWalker(now) != nullptr; }

bool TapCompassMark(bool first) {
    if (first) g_refused = true;
    const auto now = GetTickCount64();
    const auto* player = CompassWalker(now);
    if (!player || (first && g_pending)) return false;
    std::array<double, 3> place;
    {
        const std::lock_guard lock(g_lock);
        if (!g_compass_hit.Current(player, now) || !g_looked || !g_looked->found) return false;
        place = g_looked->place;
    }
    // X could now mean use, rest or mount. Never reuse an earlier offer, even for the tail of the tap.
    static const auto tables = decima::ResolveRideTables();
    const auto reading = tables ? decima::ReadMarkOffer(reinterpret_cast<std::uintptr_t>(player), *tables) : std::nullopt;
    if (!reading || reading->offer != core::MarkOffer::Ready) return false;
    if (first) {
        g_pending = Confirmation{{player, now}, place, decima::ReadMarks(decima::MarkKeeper(), place)};
        g_refused = false;
        NoteFarMark();
    }
    return true;
}

core::Tick CompassFeedback(std::uint64_t now) {
    constexpr core::Tick missed{.4f, 25, 90}, confirmed{.5f, 35};
    if (g_refused) {
        g_refused = false;
        return missed;
    }
    if (!g_pending) return {};
    const auto& [press, place, before] = *g_pending;
    if (press.player != PlayerEntity() || now < press.at || now - press.at > 600) {
        g_pending.reset();
        return missed;
    }
    const auto marks = decima::ReadMarks(decima::MarkKeeper(), place);
    // A new point must be near the original ray, even if the head has since turned. A point already there is not proof.
    if (!before || !marks || marks->count <= before->count || (before->count && before->nearest == marks->nearest)) return {};
    const auto& [x, y, z] = marks->nearest;
    if (std::hypot(x - place[0], y - place[1], z - place[2]) > 1.5) return {};
    g_pending.reset();
    return confirmed;
}

core::MarkOffer FarMarkOffer(bool open, std::uint64_t now) {
    static const auto tables = decima::ResolveRideTables();
    static decima::MarkReading last;
    static std::uint64_t last_at = 0;
    if (!open || !g_installed || !On()) {
        g_open_at = 0;
        last = {};
        return core::MarkOffer::None;
    }
    g_open_at = now;
    const auto* player = RestPlayer(now);
    const auto reading = player && tables ? decima::ReadMarkOffer(reinterpret_cast<std::uintptr_t>(player), *tables) : std::nullopt;
    if (reading) last = *reading, last_at = now;
    else if (!player || now - last_at > kOpenMs) last = {};  // the game writes its list anew in every frame, so a look may miss it
    const std::lock_guard lock(g_lock);
    g_reading = last;
    return last.offer;
}

core::scope::Marks MarksInCircle(const std::optional<core::Pose>& gaze, const std::optional<core::Pose>& to, std::uint64_t now) {
    core::scope::Marks marks;
    const bool shows = gaze && to && g_installed && Open(now) && g_in_circle && *g_in_circle != 0;
    if (const auto camera = shows ? NeutralCamera(now) : std::nullopt) {
        std::array<std::array<float, 3>, 100> places{};
        const auto count = decima::ReadMarkPlaces(decima::MarkKeeper(), places);
        for (std::size_t i = 0; i < count; ++i)
            marks.Add(*gaze, core::TransformPose(*to, {{}, decima::FromCamera(*camera, places[i])}).position);
    }
    g_in_sight = static_cast<unsigned>(marks.count);
    return marks;
}

void NoteFarMark() { ++g_pressed; }

bool FarMarkCommand(const char* request, char* answer, std::size_t size) {
    const std::string_view asked(request);
    if (asked != "farmark" && asked != "farmark on" && asked != "farmark off") return false;
    if (asked != "farmark") g_on = asked == "farmark on";
    const auto now = GetTickCount64();
    decima::MarkReading reading;
    std::optional<decima::LookedAt> looked;
    {
        const std::lock_guard lock(g_lock);
        reading = g_reading;
        looked = g_looked;
    }
    const bool open = Open(now);
    constexpr std::string_view kOffers[]{"none", "refused", "ready"};
    core::Json json;
    json.Add("ok", g_installed).Add("on", On()).Add("open", open)
        .Add("offer", open ? kOffers[static_cast<unsigned>(reading.offer)] : kOffers[0])
        .Add("words", open ? reading.words : 0).Add("other", open ? reading.other : 0).Add("listed", open && reading.listed)
        .Add("offered", g_offered.load()).Add("turned", g_turned.load()).Add("pressed", g_pressed.load()).Add("in_circle", open ? g_in_sight.load() : 0u);
    if (open && looked) json.Add("found", looked->found).Raw("place", views::Numbers(looked->place));
    if (const auto marks = looked && g_installed ? decima::ReadMarks(decima::MarkKeeper(), looked->place) : std::nullopt) {
        json.Add("marks", marks->count);
        const auto& [x, y, z] = marks->nearest;
        if (marks->count) json.Raw("mark", views::Numbers(std::array<double, 3>{x, y, z}));
    }
    std::snprintf(answer, size, "%s", json.Text().c_str());
    return true;
}

}  // namespace ds2
