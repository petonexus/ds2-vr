// The end of a ladder that has rock before it, in a stand-in for the game's memory.
#include "decima/ladder_top.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

using Block = std::vector<char>;
std::uintptr_t At(const void* block) { return reinterpret_cast<std::uintptr_t>(block); }
void Put(void* block, std::size_t offset, auto value) { std::memcpy(static_cast<char*>(block) + offset, &value, sizeof value); }
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ladder top: %s\n", why);
    std::exit(1);
}

constexpr double kEnd = 31;  // where the ladder ends, in the world

}  // namespace

int main() {
    Block plugin(0x660), sensor(0x100), player(0x10);
    Put(plugin.data(), 0, reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x323EDA8);
    Put(plugin.data(), 0x30, At(player.data()));
    Put(plugin.data(), 0x38, At(sensor.data()));
    Put(plugin.data(), 0x5F0, std::uint64_t{77});
    Put(plugin.data(), 0x434, std::uint8_t{1});
    Put(sensor.data(), 0x72, std::uint8_t{1});
    Put(sensor.data(), 0x88, kEnd + .1);
    Put(sensor.data(), 0xF0, std::uint64_t{5});

    const auto read = [&] { return decima::ReadLadderEnd(plugin.data(), player.data()); };
    Check(read() && read()->ahead_blocked && read()->edge && read()->edge_height == kEnd + .1, "the rock ahead and the edge over it");
    Check(!decima::ReadLadderEnd(plugin.data(), sensor.data()), "somebody else's ladder");
    Put(sensor.data(), 0xF0, std::uint64_t{77});
    Check(read() && !read()->edge, "an edge of the ladder itself is none");
    Put(sensor.data(), 0xF0, std::uint64_t{5});

    Put(plugin.data(), 0, std::uintptr_t{1});
    Check(!read(), "another action");
    std::puts("ladder top: ok");
}
