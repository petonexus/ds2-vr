// What the hunters do to the player, in a stand-in for the game's memory.
#include "decima/clung.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "clung: %s\n", why);
    std::exit(1);
}

using Bytes = std::array<std::byte, 0x8000>;
void Put(auto& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }

}  // namespace

int main() {
    alignas(8) static Bytes entity{}, parameters{}, hunters{};
    const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto table = module + 0x3245590;  // DSPlayerParamComponent
    Put(entity, 0x56C8, parameters.data());
    Put(parameters, 0, table);
    Put(parameters, 0x1338, hunters.data());
    const auto say = [&](std::uint8_t there, std::uint8_t hold, float strength) {
        Put(hunters, 0, there), Put(hunters, 1, hold), Put(hunters, 4, strength);
        return decima::Clung(entity.data());
    };
    Check(!say(0, 0, 0), "nothing is there");
    Check(!say(1, 0, 0), "they are near and do not hold him");
    Check(say(1, 1, .4f) && say(1, 1, 12), "they hold him");
    Check(!say(1, 1, 0) && !say(1, 0, .4f), "both numbers have to say so");
    Check(!say(1, 7, .4f) && !say(9, 1, .4f) && !say(1, 1, std::numeric_limits<float>::quiet_NaN()) && !say(1, 1, -1), "and to be what the game writes");
    Check(say(1, 1, 1), "held again");
    Put(parameters, 0, table + 8);
    Check(!decima::Clung(entity.data()), "another kind of object says nothing");
    Put(parameters, 0, table);
    Put(parameters, 0x1338, std::uintptr_t{0});
    Check(!decima::Clung(entity.data()) && !decima::Clung(nullptr), "nor does one that is not there");

    alignas(8) static Bytes plugin{}, creatures{}, controller{};
    Put(entity, 0x5658, controller.data());
    Put(plugin, 0, module + 0x323E4D0);
    Put(plugin, 0x28, controller.data());
    Put(plugin, 0x38, parameters.data());
    constexpr std::size_t state = 0x25C8;
    Put(plugin, state, module + 0x3263798);
    Put(plugin, state + 0x98, entity.data());
    Put(plugin, state + 0xA0, controller.data());
    Put(plugin, state + 0xA8, parameters.data());
    Put(plugin, state + 0x190, plugin.data());
    const auto shake = [&] { return decima::ShakeOffHeld(entity.data(), plugin.data(), module, creatures.data()); };
    Check(!shake(), "a distant creature or old offer cannot hold the player");
    Put(creatures, 0x338, std::uintptr_t{1});
    Check(shake(), "a current hold on the player with the matching shake-off state");
    Put(plugin, state + 0x98, hunters.data());
    Check(!shake(), "the creature hold must belong to this player");
    Put(plugin, state + 0x98, entity.data());
    Put(plugin, state + 0x190, hunters.data());
    Check(!shake(), "the state's plugin must be the one asked to start the move");
    Put(plugin, state + 0x190, plugin.data());
    Put(creatures, 0x338, std::uintptr_t{0});
    Check(!shake(), "the escape is unavailable immediately when the live hold ends");
    std::puts("clung: ok");
}
