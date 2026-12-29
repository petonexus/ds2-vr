// The resource behind the game's interface texture, in a stand-in for the game's memory.
#include "decima/interface_texture.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "interface texture: %s\n", why);
    std::exit(1);
}

using Bytes = std::array<std::byte, 0x200>;
void Put(Bytes& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }

}  // namespace

int main() {
    alignas(8) static Bytes texture{}, other{};
    auto* first = reinterpret_cast<ID3D12Resource*>(0x1000), *second = reinterpret_cast<ID3D12Resource*>(0x2000);
    auto* shared = reinterpret_cast<ID3D12Resource*>(0x3000);
    Put(texture, 0x30, std::uint32_t{0x41});
    Put(texture, 0x64, std::uint32_t{0xC0});
    Put(texture, 0x80, first);
    Put(texture, 0xD0, second);

    auto read = decima::ReadInterface(texture.data(), {});
    Check(read && read->resource == first && read->home == 0xC0, "a texture with one picture gives it, and the state it rests in");
    Check(decima::ReadInterface(texture.data(), 7)->resource == first, "whatever the frame");

    Put(texture, 0x30, std::uint32_t{0x42});
    Check(!decima::ReadInterface(texture.data(), {}), "one with two pictures needs the frame");
    Check(decima::ReadInterface(texture.data(), 6)->resource == first && decima::ReadInterface(texture.data(), 7)->resource == second,
          "and gives the one of an even frame or of an odd one");

    Put(other, 8, shared);
    Put(texture, 0xD8, other.data());
    Check(decima::ReadInterface(texture.data(), 7)->resource == shared, "a picture held by another object is that one's");

    Put(texture, 0x80, nullptr);
    Check(!decima::ReadInterface(texture.data(), 6) && !decima::ReadInterface(nullptr, 6), "no picture is nothing");

    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    Check(!decima::RenderFrame(reinterpret_cast<void*>(base + 0x25D64F0 + 1)), "another build has no known count of frames");
    Check(!decima::InterfaceKnown(reinterpret_cast<void*>(base + 0x25D64F0 + 1)) && !decima::InterfaceKnown(nullptr), "nor a known interface");
    // The mod starts before the renderer (every start until 2026-12-21 said there would be no subtitles, and then showed them).
    Check(!decima::RenderFrame(reinterpret_cast<void*>(base + 0x25D64F0)) && decima::InterfaceKnown(reinterpret_cast<void*>(base + 0x25D64F0)),
          "a renderer that does not exist yet passes for an unknown build");
    return 0;
}
