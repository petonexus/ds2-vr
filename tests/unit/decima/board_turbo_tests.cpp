// The turbo of the board under the player, in a stand-in for the game's memory.
#include "decima/board_boost.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "board turbo: %s\n", why);
    std::exit(1);
}

struct Ride {
    using Bytes = std::vector<std::byte>;
    static constexpr std::size_t kDriver = 0x2A8;
    Bytes player = Bytes(0x5700), controller = Bytes(0x7600), state = Bytes(0x1A0), plugin = Bytes(0x400), vehicle = Bytes(0x600);
    Bytes service = Bytes(0x100), options = Bytes(0x80);
    // The global is far behind the module's start, so the start is taken from where it stands here.
    std::uintptr_t global = 0, base = 0;

    static std::uintptr_t At(const Bytes& object) { return reinterpret_cast<std::uintptr_t>(object.data()); }
    static void Put(Bytes& object, std::size_t at, const auto& value) { std::memcpy(object.data() + at, &value, sizeof value); }
    Ride() {
        global = At(service);
        base = reinterpret_cast<std::uintptr_t>(&global) - 0x6281F68;
        Put(state, 0xA0, At(controller));
        Put(state, 0x190, At(plugin));
        Put(player, 0x5658, At(controller));
        Put(controller, 0x7548, 14u);
        Put(plugin, kDriver, base + 0x325E2A0);
        Put(plugin, kDriver + 0x30, At(vehicle));
        Put(vehicle, 0x490, 3u);
        Put(vehicle, 0x5C0, At(plugin) + kDriver);
        Put(service, 0xA0, At(options));
        Put(options, 0x70, std::uint8_t{1});
    }
    Ride(const Ride&) = delete;
    void Flags(std::uint32_t flags) { Put(plugin, kDriver + 0x8C, flags); }
    auto Read() const { return decima::ReadBoardBoost(state.data(), player.data(), base); }
};

void Refuse(auto break_it, const char* why) {
    Ride ride;
    ride.Flags(0x44);
    Check(ride.Read() && ride.Read()->on, "a board with its turbo on");
    break_it(ride);
    Check(!ride.Read(), why);
}

}  // namespace

int main() {
    Ride ride;
    ride.Flags(0x8084);
    Check(ride.Read() == core::BoostWord{false, true}, "other flags are no turbo");
    ride.Flags(0x40);
    Check(ride.Read() == core::BoostWord{true, true}, "the turbo, and a button that is a switch");
    Ride::Put(ride.options, 0x70, std::uint8_t{0});
    Check(ride.Read() == core::BoostWord{true, false}, "a button to hold, by the game's option");
    ride.global = 0;
    Check(ride.Read() == core::BoostWord{true, true}, "without the option it is a switch");

    Refuse([](Ride& r) { Ride::Put(r.vehicle, 0x490, 2u); }, "a motorcycle is no board");
    Refuse([](Ride& r) { Ride::Put(r.vehicle, 0x490, 1u); }, "nor is a truck");
    Refuse([](Ride& r) { Ride::Put(r.vehicle, 0x5C0, std::uintptr_t{8}); }, "a board with another driver");
    Refuse([](Ride& r) { Ride::Put(r.plugin, Ride::kDriver, std::uintptr_t{8}); }, "a driver of another type");
    Refuse([](Ride& r) { Ride::Put(r.plugin, Ride::kDriver + 0x30, std::uintptr_t{0}); }, "no board");
    Refuse([](Ride& r) { Ride::Put(r.controller, 0x7548, 1u); }, "he walks");
    Refuse([](Ride& r) { Ride::Put(r.player, 0x5658, std::uintptr_t{8}); }, "another player");
    Check(!decima::ReadBoardBoost(nullptr, ride.player.data(), ride.base) && !decima::ReadBoardBoost(ride.state.data(), nullptr, ride.base) &&
          !decima::ReadBoardBoost(reinterpret_cast<const void*>(16), ride.player.data(), ride.base), "nothing to read");
    std::puts("board turbo: ok");
}
