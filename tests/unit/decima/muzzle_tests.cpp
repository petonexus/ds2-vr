// Local shape of the already-returned muzzle transform. No game calls.
#include "decima/muzzle.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "muzzle: %s\n", why);
    std::exit(1);
}
}  // namespace

int main() {
    std::array<std::byte, 0x58> behaviour{};
    std::array<std::byte, 0x21c8> entity{};
    const auto weapon = reinterpret_cast<std::uintptr_t>(entity.data());
    const auto source = reinterpret_cast<std::uintptr_t>(behaviour.data());
    std::memcpy(behaviour.data() + 0x50, &weapon, sizeof weapon);
    std::memcpy(entity.data() + 0x21c0, &source, sizeof source);
    const std::uint16_t id = 47;
    std::memcpy(entity.data() + 0x2188, &id, sizeof id);
    decima::BodyFrame returned{{753.5672, -542.8283, 995.3286}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};
    const auto read = [&] { return decima::ReadMuzzle(behaviour.data(), &returned, {weapon, 4, id}); };
    const auto observed = read();
    Check(observed && observed->position == returned.position && observed->forward.x == -1,
          "take the returned muzzle's double position and local Y axis");
    Check(!decima::ReadMuzzle(nullptr, &returned, {weapon, 4, id}) &&
          !decima::ReadMuzzle(behaviour.data(), nullptr, {weapon, 4, id}), "missing behaviour or output");
    Check(!decima::ReadMuzzle(behaviour.data(), &returned, {weapon + 8, 4, id}) &&
          !decima::ReadMuzzle(behaviour.data(), &returned, {weapon, 4, 43}), "require the equipped entity and model");
    returned.forward = {1, 0, 0};
    Check(!read(), "a mirrored basis is not the weapon transform");
    returned.forward = {-1, 0, 0};
    returned.position[0] = std::numeric_limits<double>::infinity();
    Check(!read(), "reject invalid position");
    returned.position[0] = 12;
    entity[0x21c0] ^= std::byte{1};
    Check(!read(), "an old behaviour cannot represent a new weapon");
}
