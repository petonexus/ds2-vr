#include "decima/hand_state.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "native stance: %s\n", why);
    std::exit(1);
}

void Put(auto& data, std::size_t offset, const auto& value) {
    std::memcpy(data.data() + offset, &value, sizeof value);
}

std::uintptr_t At(const auto& data) {
    return reinterpret_cast<std::uintptr_t>(data.data());
}

}  // namespace

int main() {
    using namespace decima;
    const HandTables tables{1, 2, 3};
    std::array<std::byte, 0x5700> player{};
    std::array<std::byte, 0x7550> controller{};
    std::array<std::byte, 0x384> params{};
    Put(player, 0x5658, At(controller));
    Put(player, 0x56C8, At(params));
    Put(controller, 0, tables.controller);
    Put(params, 0, tables.parameters);
    Put(controller, 0x7548, std::int32_t{1});
    Put(params, 0x37C, PlayerStance::Stand);
    Put(params, 0x380, PlayerStance::Crouch);

    const auto pending = ReadStance(At(player), tables);
    Check(pending && pending->current == PlayerStance::Stand && pending->requested == PlayerStance::Crouch,
          "a requested stance cannot pretend to be committed");
    Put(params, 0x37C, PlayerStance::Crouch);
    const auto settled = ReadStance(At(player), tables);
    Check(settled && settled->current == PlayerStance::Crouch && settled->requested == PlayerStance::Crouch,
          "read the committed stance from the same typed actor");
    Put(params, 0x380, std::uint32_t{3});
    Check(!ReadStance(At(player), tables), "an unknown native mode cannot become standing");
    Put(params, 0x380, PlayerStance::Crouch);
    Put(controller, 0x7548, std::int32_t{14});
    Check(!ReadStance(At(player), tables), "the vehicle action cannot supply a walking stance");
    Put(controller, 0x7548, std::int32_t{1});
    Put(params, 0, std::uintptr_t{0x90});
    Check(!ReadStance(At(player), tables), "the stance cannot come from a different parameter type");
}
