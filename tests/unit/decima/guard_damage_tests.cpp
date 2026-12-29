#include "decima/guard_damage.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

void Check(bool ok, const char* failure) {
    if (ok) return;
    std::fprintf(stderr, "guard damage: %s\n", failure);
    std::exit(1);
}

void Put(auto& memory, std::size_t offset, const auto& value) {
    std::memcpy(memory.data() + offset, &value, sizeof value);
}

}  // namespace

int main() {
    std::array<std::byte, 0x20> context{};
    std::array<std::byte, 0x40> packet{};
    std::array<std::byte, 4> player{}, other{};
    Put(context, 0, reinterpret_cast<std::uintptr_t>(player.data()));
    Put(context, 0x14, std::array<std::uint8_t, 2>{0, 1});
    Put(packet, 0, std::uint16_t{15});
    Put(packet, 0x20, std::array{20.f, 8.f, 0.f, 0.f});

    Check(decima::GuardContextOwns(context.data(), player.data()), "the context is tied to the local player");
    Check(!decima::GuardContextOwns(context.data(), other.data()), "other actors cannot supply guard evidence");
    Check(decima::ReadGuardClassification(context.data()) == std::array{true, false}, "observe the left and right in order");
    const auto before = decima::ReadAttackDamage(packet.data());
    Check(before && before->kind == 15 && before->channels == std::array{20.f, 8.f, 0.f, 0.f}, "observe exact incoming channels");
    Put(packet, 0x20, std::array{10.f, 4.f, 0.f, 0.f});
    const auto after = decima::ReadAttackDamage(packet.data());
    Check(after && after->channels[0] == 10.f && before->channels[0] == 20.f, "the snapshot survives later native mutation");
    Check(decima::DescribeHit(*before, *after, std::array{true, false}) == "a hit of kind 15 with the left arm up: 20 8 0 0 became 10 4 0 0",
          "a line names the arm and both amounts");
    for (const auto& [sides, name] : {std::pair{std::optional(std::array{true, true}), "both arms up"}, {std::optional(std::array{false, true}), "the right arm up"},
                                      {std::optional(std::array{false, false}), "no guard:"}, {std::optional<std::array<bool, 2>>{}, "no guard asked for"}})
        Check(decima::DescribeHit(*before, *after, sides).find(name) != std::string::npos, name);
    constexpr std::uint16_t kRecorded[]{421, 475, 480}, kOthers[]{315, 614, 615, 619, 12, 69, 455, 457, 149},
        kBeside[]{0, 363, 373, 411, 413, 474, 481, 9999};
    for (const auto kind : kRecorded) Check(decima::CloseBlow(kind), "the blows that were recorded on a guard are close ones");
    for (const auto kind : kOthers) Check(!decima::CloseBlow(kind), "the fire, the falls, the bullets and the blast beside them are not");
    for (const auto kind : kBeside) Check(!decima::CloseBlow(kind), "nor is a kind that is not on the list");
    Put(packet, 0x20, std::numeric_limits<float>::quiet_NaN());
    Put(context, 0x14, std::uint8_t{2});
    Check(!decima::ReadAttackDamage(packet.data()) && !decima::ReadGuardClassification(context.data()),
          "invalid channels and unrecognized classification stay unavailable");
}
