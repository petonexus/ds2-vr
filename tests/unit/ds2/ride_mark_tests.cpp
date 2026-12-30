// The visor and Look far share the camera hook. Only a fresh hit in the same seat may use X.
#include "ds2/far_mark.h"

#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>

#include "decima/far_mark.h"
#include "decima/near_camera.h"
#include "ds2/steering.h"
#include "ds2/view_probe.h"

namespace {
int actor, other, mode, offers;
const void* player = &actor;
unsigned seat = 181;
std::uint64_t visit = 0;
bool turned, found = true, gaze = true, valid = true, carrier = false;
bool own = true, foreign = false;
std::optional<decima::Marks> marks;
std::optional<bool> during;
std::optional<decima::MarkReading> reading = decima::MarkReading{core::MarkOffer::Ready};
decima::LookPlace* hooked;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ride mark: %s\n", why);
    std::exit(1);
}

void Game(void*, float) { during = turned; }
void Look(bool expected = true) {
    during.reset();
    hooked(&mode, .01f);
    Check(during == expected && !turned, "only the game's ray sees the temporary turn");
}
void Aim(bool open = true) { ds2::AimRideMark(open, GetTickCount64()); }
bool Ready() { return ds2::RideMarkReady(GetTickCount64()); }
}  // namespace

namespace ds2 {
const void* PlayerEntity() { return player; }
const void* RestPlayer(std::uint64_t) { return !seat && !visit && !carrier ? player : nullptr; }
bool AnotherCamera() { return false; }
unsigned RideCamera() { return seat; }
std::uint64_t CurrentBoardVisit() { return visit; }
std::optional<views::Construction> MainCamera(std::uint64_t) { return {}; }
std::optional<decima::CameraLook> WantedLook(std::uint64_t) { return gaze ? std::optional(decima::CameraLook{0, 1}) : std::nullopt; }
}  // namespace ds2

namespace decima {
bool PlayersOwnView(const void*, bool) noexcept { return own; }
const void* PlayerOf(const void*) noexcept { return foreign ? &other : player; }
bool RidesCarrier(const void* who) noexcept { return carrier && who == player; }
bool IsLookPlace(const void* place) noexcept { return place == &mode; }
std::optional<LookTurn> TurnLook(void* camera, std::uintptr_t table, CameraLook look, const void* rider) noexcept {
    Check(camera == &mode && table == 7 && look.heading == 1, "the hook aims the correct module");
    Check(rider == (seat || visit || carrier ? player : nullptr), "only the driver's request carries an owner");
    if (!valid) return {};
    turned = true;
    return LookTurn{};
}
void PutLookBack(void*, const LookTurn&) noexcept { turned = false; }
std::optional<LookedAt> ReadLookedAt(const void*) noexcept { return LookedAt{found, {10, 5, 2}}; }
bool OfferMark(void*, std::uintptr_t, const void* owner) noexcept {
    const bool visor = seat || visit || carrier || ds2::CompassMarkOpen(GetTickCount64());
    Check(owner == (visor ? player : nullptr), "both ear displays require the local player");
    ++offers;
    return true;
}
std::optional<RideTables> ResolveRideTables() noexcept { return RideTables{}; }
std::optional<MarkReading> ReadMarkOffer(std::uintptr_t who, const RideTables&) noexcept {
    Check(who == reinterpret_cast<std::uintptr_t>(player), "only the current player can offer the mark");
    return reading;
}
std::uintptr_t MarkKeeper() noexcept { return 0; }
std::optional<Marks> ReadMarks(std::uintptr_t, const std::array<double, 3>&) noexcept { return marks; }
std::size_t ReadMarkPlaces(std::uintptr_t, std::span<std::array<float, 3>>) noexcept { return 0; }
}  // namespace decima

int main() {
    std::atomic<int> inside = 0;
    live::Host host{};
    host.inside = &inside;
    host.log = [](const char* why) { Check(false, why); };
    host.value = [](const char*, double) -> const std::atomic<double>* { return nullptr; };
    host.find = [](const char*, const char*) -> void* { return &mode; };
    host.guard = [](void (*run)(void*), void* context) { run(context); return true; };
    host.hook = [](void*, void* detour, void** original) {
        hooked = reinterpret_cast<decima::LookPlace*>(detour);
        *original = reinterpret_cast<void*>(&Game);
        return true;
    };
    ds2::StartFarMark(host, 7);
    Aim();
    Check(!Ready() && !ds2::RideMarkOwnsExit(&other, GetTickCount64()), "no hit yet and no control of someone else's exit");
    Look();
    ds2::OfferFarMark(&mode, true);
    Check(Ready() && offers == 1 && ds2::RideMarkOwnsExit(player, GetTickCount64()), "only the visor can use X after a hit");
    Check(!ds2::RideMarkReady(GetTickCount64() + 1000), "a stale hit expires");
    reading = decima::MarkReading{core::MarkOffer::None, 0x2C, 168};
    Check(!Ready(), "an exit sharing X immediately vetoes the mark");
    reading.reset();
    Check(!Ready(), "an unreadable offer has no grace period");
    reading = decima::MarkReading{core::MarkOffer::Ready};
    for (auto* gate : {&found, &gaze, &valid}) {
        Look();
        Check(Ready(), "a fresh hit restores the mark");
        *gate = false;
        Look(gate == &found);
        Check(!Ready(), "a miss, lost gaze or rejected turn cancels the hit immediately");
        *gate = true;
    }
    Look();
    player = &other;
    Check(!Ready(), "another player cannot inherit a hit");
    player = &actor;
    for (const auto next : {182u, 0u, 0u}) {
        Aim();
        Look();
        Check(Ready(), "this seat has a fresh hit");
        seat = next;
        if (!seat) ++visit;
        Aim();
        Check(!Ready(), "a different seat or a new board visit needs its own hit");
    }
    Look();
    ds2::OfferFarMark(&mode, false);
    Aim(false);
    Check(!Ready() && offers == 1 && !ds2::RideMarkOwnsExit(player, GetTickCount64()), "closing for a menu releases the visor");
    Aim();
    Check(!Ready(), "reopening starts without a hit");
    Aim(false);
    visit = 0;
    carrier = true;
    Aim();
    Look();
    Check(Ready(), "the floating carrier can mark without a wheeled or board camera");
    carrier = false;
    Check(!Ready(), "a walking player cannot inherit a carrier mark");
    Aim(false);
    Check(ds2::FarMarkOffer(true, GetTickCount64()) == core::MarkOffer::Ready, "Look far still marks on foot");
    Look();
    ds2::OfferFarMark(&mode, true);
    Check(offers == 2 && !Ready(), "the walking ray never lends a hit to the visor");

    const auto compass = [](bool open = true) { ds2::AimCompassMark(open, GetTickCount64()); };
    const auto refused = [] {
        Check(!ds2::TapCompassMark(true), "a missing, refused or shared mark cannot send X");
        Check(ds2::CompassFeedback(GetTickCount64()).again_ms != 0, "two taps report no confirmation");
    };
    compass();
    Check(!ds2::CompassMarkOpen(GetTickCount64()), "the circular view has priority over the compass");
    ds2::FarMarkOffer(false, GetTickCount64());
    compass();
    Check(ds2::CompassMarkOpen(GetTickCount64()) && !ds2::CompassMarkOpen(GetTickCount64() + 1000), "only a live compass");
    refused();  // the circle's last hit is not good here
    ds2::OfferFarMark(&mode, true);
    Check(offers == 3 && !Ready(), "the walking offer stays separate from the ride");
    for (auto* gate : {&found, &valid, &own, &gaze}) {
        Look();
        *gate = false;
        Look(gate == &found);
        refused();
        *gate = true;
    }
    foreign = true;
    Look(false);
    refused();
    foreign = false;
    Look();
    for (const auto kind : {core::MarkOffer::None, core::MarkOffer::Refused}) {
        reading = decima::MarkReading{kind};
        refused();
    }
    reading.reset();
    refused();
    reading = decima::MarkReading{core::MarkOffer::Ready};
    compass(false);
    compass();
    refused();
    Look();
    marks = decima::Marks{};
    Check(ds2::TapCompassMark(true) && ds2::TapCompassMark(false), "a fresh hit allows one request");
    reading.reset();
    Check(!ds2::TapCompassMark(false), "an unreadable offer interrupts the tap immediately");
    Check(!ds2::CompassFeedback(GetTickCount64()).Any(), "a press alone does not confirm a mark");
    marks = decima::Marks{1, {80, 5, 2}};
    Check(!ds2::CompassFeedback(GetTickCount64()).Any(), "an unrelated marker is not proof");
    marks = decima::Marks{2, {10.1f, 5, 2}};
    const auto tick = ds2::CompassFeedback(GetTickCount64());
    Check(tick.Any() && !tick.again_ms && !ds2::CompassFeedback(GetTickCount64()).Any(), "a new point confirms exactly once");
    reading = decima::MarkReading{core::MarkOffer::Ready};
    Check(ds2::TapCompassMark(true) && !ds2::CompassFeedback(GetTickCount64()).Any(), "an existing marker cannot confirm a tap");
    Check(ds2::CompassFeedback(GetTickCount64() + 1000).again_ms != 0, "no proof in time gives the double pulse");
    player = &other;
    refused();
    player = &actor;
    seat = 181;
    refused();
    compass(false);
}
