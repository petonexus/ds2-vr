// Which particle effects are drops on the camera's lens, and that rain in the world is not one.
#include "decima/lens_drops.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

namespace drops = decima::lens_drops;
constexpr std::uintptr_t kTable = 0x1234560;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "lens drops: %s\n", why);
    std::exit(1);
}

template <typename T>
void Put(std::byte* at, const T& value) {
    std::memcpy(at, &value, sizeof value);
}

// An effect of the game with one system for each letter: c lives in the camera's space, w in the world, ? cannot be read.
bool Is(const char* systems, bool carried_by_camera = true, std::uintptr_t table = kTable, std::array<std::uint8_t, 16> name = drops::kDrops) {
    static std::array<std::byte, 0xCF0> camera{}, world{};
    Put(camera.data() + 0x1B4, std::uint8_t{1});
    std::vector<const void*> list;
    for (const char* s = systems; *s; ++s) list.push_back(*s == 'c' ? camera.data() : *s == 'w' ? world.data() : nullptr);
    alignas(16) std::array<std::byte, 0xA0> effect{};
    Put(effect.data(), kTable);
    Put(effect.data() + 0x10, name);
    Put(effect.data() + 0x30, static_cast<std::uint32_t>(list.size()));
    Put(effect.data() + 0x38, reinterpret_cast<std::uintptr_t>(list.data()));
    Put(effect.data() + 0x86, static_cast<std::uint8_t>(carried_by_camera));
    return drops::Is(effect.data(), table);
}

}  // namespace

int main() {
    Check(Is("ccccwcc"), "the game's own drops, six of seven in the camera's space, are on the lens");
    Check(Is("c"), "one system in the camera's space is all of it");
    Check(!Is("wwww"), "rain in the world stays, even when the camera carries its source");
    Check(!Is("cwww") && !Is("cw"), "it takes more than half of an effect");
    Check(!Is("ccccwcc", false), "what something else than the camera carries stays");
    Check(!Is("ccc?"), "an effect that cannot be read whole stays");
    Check(!Is(""), "an effect of nothing stays");
    auto other = drops::kDrops;
    other[15] ^= 1;
    Check(!Is("ccccwcc", true, kTable, other), "another effect that is made the same way stays, nobody knows what it shows");
    Check(!Is("ccc", true, kTable + 8) && !Is("ccc", true, 0) && !drops::Is(nullptr, kTable), "only the game's own effects are judged");
    alignas(16) std::array<std::byte, 0xA0> any{};
    Put(any.data(), kTable);
    Put(any.data() + 0x10, other);
    Check(drops::NameOf(any.data(), kTable) == other, "any effect of the game says its name");
    Check(!drops::NameOf(any.data(), kTable + 8) && !drops::NameOf(any.data(), 0) && !drops::NameOf(nullptr, kTable), "and nothing else does");
    Check(drops::ResourceTable() == 0, "this program is not the game");
    std::puts("lens drops: all passed");
}
