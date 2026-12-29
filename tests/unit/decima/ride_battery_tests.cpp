// The battery of the vehicle being driven, against memory laid out as the game's. No game and no headset.
#include "decima/ride_battery.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

using decima::BatteryState;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ride battery: %s\n", why);
    std::exit(1);
}

struct Fixture {
    static constexpr std::uintptr_t kTruck = 0x1000, kBike = 0x2000;
    static constexpr decima::BatteryTables kTables{0x3000, 0x4000};
    decima::PeoplesMovers movers{{}, {kTruck, kBike}};
    alignas(8) std::array<std::byte, 0xA00> vehicle{};
    alignas(8) std::array<std::byte, 0x40> driver{};

    explicit Fixture(bool bike = false) {
        Vehicle(0, bike ? kBike : kTruck);
        Vehicle(0x490, bike ? 2u : 1u);
        Vehicle(0x5C0, driver.data());
        Driver(0, kTables.driver);
        Driver(0x30, vehicle.data());
        Vehicle(0x960, kTables.battery);
        Vehicle(0x968, 600.f);
        Vehicle(0x96C, 1500.f);
        local = {vehicle.data(), 1, bike, reinterpret_cast<std::uintptr_t>(driver.data())};
    }
    void Vehicle(std::size_t at, const auto& value) { std::memcpy(vehicle.data() + at, &value, sizeof value); }
    void Driver(std::size_t at, const auto& value) { std::memcpy(driver.data() + at, &value, sizeof value); }
    auto Read() const { return decima::ReadRideBattery(local, movers, kTables); }
    decima::DrivenSample local{};
};

void Refuse(auto break_it, BatteryState state, const char* why) {
    for (const bool bike : {false, true}) {
        Fixture f(bike);
        break_it(f);
        const auto battery = f.Read();
        Check(battery.state == state && battery.level == 0 && battery.maximum == 0 && battery.bike == bike, why);
    }
}

}  // namespace

int main() {
    for (const bool bike : {false, true}) {
        Fixture f(bike);
        auto battery = f.Read();
        Check(battery.state == BatteryState::Ready && battery.bike == bike && battery.level == 600 && battery.maximum == 1500 &&
                  !battery.charging && battery.dead == 0, "the truck and the motorcycle carry the same battery");
        f.Vehicle(0x974, std::uint8_t{1});
        Check(f.Read().charging, "the charger's flag");
        f.Vehicle(0x968, 0.f);
        f.Vehicle(0x9B4, 12.f);
        battery = f.Read();
        Check(battery.state == BatteryState::Ready && battery.level == 0 && battery.dead == 12, "run out, with its wait");
        f.Vehicle(0x9B4, -1.f);
        Check(f.Read().dead == 0, "a finished wait");
        f.Vehicle(0x968, 1800.f);
        Check(f.Read().state == BatteryState::Value, "above the maximum without a charger's leave");
        f.Vehicle(0x978, 300.f);
        Check(f.Read().state == BatteryState::Ready && f.Read().level == 1800, "a charger may fill it past the maximum");
        f.Vehicle(0x968, 1000.f);
        f.Vehicle(0x978, -300.f);
        Check(f.Read().state == BatteryState::Ready, "a charger that stops short of the maximum");
    }

    constexpr float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (const float bad : {nan, inf, -inf, -1.f, 1e9f, 2000.f})
        Refuse([&](Fixture& f) { f.Vehicle(0x968, bad); }, BatteryState::Value, "an absurd level is not shown");
    for (const float bad : {nan, inf, -5.f, 0.f, 1e-20f, 1e9f, 500.f})
        Refuse([&](Fixture& f) { f.Vehicle(0x96C, bad); }, BatteryState::Value, "an absurd maximum is not shown");
    for (const float bad : {nan, inf, 1e9f}) {
        Refuse([&](Fixture& f) { f.Vehicle(0x978, bad); }, BatteryState::Value, "an absurd excess is not shown");
        if (bad != 1e9f) Refuse([&](Fixture& f) { f.Vehicle(0x9B4, bad); }, BatteryState::Value, "an absurd wait is not shown");
    }
    Refuse([](Fixture& f) { f.Vehicle(0x974, std::uint8_t{0xCD}); }, BatteryState::Value, "memory that is no flag");
    // Half loaded: the vehicle is there and its battery is not built yet. Freed: other tables, or no memory at all.
    Refuse([](Fixture& f) { f.Vehicle(0x960, std::uintptr_t{0}); }, BatteryState::Battery, "a battery not built yet");
    Refuse([](Fixture& f) { f.Vehicle(0x960, std::uintptr_t{0xDDDDDDDDDDDDDDDD}); }, BatteryState::Battery, "a freed battery");
    Refuse([](Fixture& f) { f.Vehicle(0, std::uintptr_t{0xDDDDDDDDDDDDDDDD}); }, BatteryState::Vehicle, "a freed vehicle");
    Refuse([](Fixture& f) { f.Vehicle(0, f.local.bike ? Fixture::kTruck : Fixture::kBike); }, BatteryState::Vehicle, "another type");
    Refuse([](Fixture& f) { f.Vehicle(0x490, 3u); }, BatteryState::Vehicle, "a board is not a truck");
    Refuse([](Fixture& f) { f.local.entity = nullptr; }, BatteryState::Vehicle, "no vehicle");
    Refuse([](Fixture& f) { f.local.entity = reinterpret_cast<const void*>(16); }, BatteryState::Vehicle, "an unreadable vehicle");
    Refuse([](Fixture& f) { f.movers = {}; }, BatteryState::Vehicle, "a build whose vehicles are not known");
    Refuse([](Fixture& f) { f.Vehicle(0x5C0, std::uintptr_t{0}); }, BatteryState::Driver, "a vehicle just left");
    Refuse([](Fixture& f) { f.Driver(0x30, std::uintptr_t{0}); }, BatteryState::Driver, "a driver of no vehicle");
    Refuse([](Fixture& f) { f.Driver(0x30, f.driver.data()); }, BatteryState::Driver, "a driver of another vehicle");
    Refuse([](Fixture& f) { f.Driver(0, std::uintptr_t{1}); }, BatteryState::Driver, "a driver of another type");
    Refuse([](Fixture& f) { f.local.driver = 0; }, BatteryState::Driver, "no driver");
    Refuse([](Fixture& f) { f.local.driver = 16; }, BatteryState::Driver, "an unreadable driver");

    // A vehicle at the end of its mapping: the battery's page is gone.
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    const std::size_t page = system.dwPageSize;
    auto* pages = static_cast<std::byte*>(VirtualAlloc(nullptr, 2 * page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    Check(pages, "memory for the test");
    Fixture f;
    auto* ride = pages + page - 0x960;
    std::memcpy(ride, f.vehicle.data(), f.vehicle.size());
    f.Driver(0x30, ride);
    f.local.entity = ride;
    Check(f.Read().state == BatteryState::Ready, "the moved vehicle reads the same");
    DWORD before = 0;
    Check(VirtualProtect(pages + page, page, PAGE_NOACCESS, &before), "take the page away");
    Check(f.Read().state == BatteryState::Battery, "a battery on a page that is gone");
    VirtualFree(pages, 0, MEM_RELEASE);
    Check(f.Read().state == BatteryState::Vehicle, "a vehicle whose memory was returned");
    Check(!decima::ResolveBatteryTables(), "the test process has no matching table");
    return 0;
}
