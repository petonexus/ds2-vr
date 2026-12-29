// The player's balance in a stand-in for the game's memory.
#include "decima/balance.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {
using namespace decima;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "balance: %s\n", why);
    std::exit(1);
}

using Bytes = std::array<std::byte, 0x8000>;  // room for the entity's controller at +0x5658 and its parameters at +0x56C8
void Put(auto& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }

struct Flag {
    std::size_t number;
    bool BalanceState::*field;
};

}  // namespace

int main() {
    alignas(8) static Bytes entity{}, parameters{}, lean{};
    const auto table = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x3245590;  // DSPlayerParamComponent
    Put(entity, 0x56C8, parameters.data());
    Put(parameters, 0, table);
    Put(parameters, 0x12A0, lean.data());
    Put(lean, 0, std::uint8_t{1});
    Put(lean, 0x48, 0.25f);
    Put(lean, 0x4C, 1.5f);
    Put(lean, 0x244, 0.75f);
    Put(lean, 0x260, -0.125f);

    auto state = ReadBalance(entity.data());
    Check(state && state->active && state->lean == 0.25f && state->raw == 1.5f && state->gain == 0.75f && state->push == -0.125f,
          "the lean's gate, lean, raw lean, gain and push from their own places");
    Check(!state->unstable && !state->right_strap && !state->left_strap && !state->right_held && !state->left_held && !state->first_person,
          "no flag is up in a game with none");

    // One bit of the action flags for each number, 32 to a dword, and each says only its own thing.
    const Flag flags[]{{2, &BalanceState::first_person}, {132, &BalanceState::right_strap}, {133, &BalanceState::left_strap},
                       {134, &BalanceState::right_held},  {135, &BalanceState::left_held},   {257, &BalanceState::unstable}};
    for (const auto& up : flags) {
        std::memset(parameters.data() + 0x5D0, 0, 9 * 4);
        Put(parameters, 0x5D0 + 4 * (up.number / 32), std::uint32_t{1} << (up.number % 32));
        state = ReadBalance(entity.data());
        for (const auto& other : flags) Check(state && (*state).*other.field == (other.number == up.number), "each flag comes from its own bit");
    }

    // The update's two other gates, and the intensity.
    alignas(8) static Bytes load{}, controller{};
    Put(lean, 0xC, 0.5f);
    state = ReadBalance(entity.data());
    Check(state && !state->load_skips && !state->locked && state->intensity == 0.5f, "no load or controller to read: neither gate holds");
    Put(parameters, 0x1340, load.data());
    Put(entity, 0x5658, controller.data());
    Put(load, 0xE1, std::uint8_t{1});
    state = ReadBalance(entity.data());
    Check(state && state->load_skips && !state->locked, "the load's byte that skips the lean");
    Put(load, 0xE1, std::uint8_t{0});
    Put(controller, 0x7390, std::uint64_t{1} << 32);
    state = ReadBalance(entity.data());
    Check(state && !state->load_skips && state->locked, "bit 32 of the controller's second lock");
    Put(controller, 0x7390, std::uint64_t{0});
    Put(controller, 0x7388, std::uint64_t{1} << 31);
    state = ReadBalance(entity.data());
    Check(state && !state->locked, "and no other bit");
    Put(controller, 0x7388, std::uint64_t{0});

    Put(lean, 0, std::uint32_t{0x100});
    state = ReadBalance(entity.data());
    Check(state && !state->active && state->lean == 0.25f, "the gate is the first byte alone, and the lean is read when it is down");
    Put(lean, 0, std::uint8_t{1});

    Put(lean, 0x48, std::numeric_limits<float>::quiet_NaN());
    Check(!ReadBalance(entity.data()), "a lean that is not a number is not read");
    Put(lean, 0x48, 0.25f);
    Put(lean, 0x260, std::numeric_limits<float>::infinity());
    Check(!ReadBalance(entity.data()), "nor is a push that is not finite");
    Put(lean, 0x260, -0.125f);
    Check(ReadBalance(entity.data()).has_value(), "the stand-in reads again once its numbers are right");

    Check(!ReadBalance(nullptr), "no entity has no balance");
    Put(parameters, 0, table + 8);
    Check(!ReadBalance(entity.data()), "parameters of another type are not read");
    Put(parameters, 0, table);
    Put(parameters, 0x12A0, std::uintptr_t{0});
    Check(!ReadBalance(entity.data()), "a player without its lean's object has none");
    Put(parameters, 0x12A0, lean.data());
    Put(entity, 0x56C8, std::uintptr_t{0});
    Check(!ReadBalance(entity.data()), "nor one without parameters");
    std::puts("balance: all passed");
}
