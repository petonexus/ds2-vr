// The rain is read from the weather of the game's world, and nothing else is taken for it.
#include "decima/rain.h"

#include <windows.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "rain: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    // As much address space as the game's image has up to its pointer to the weather. Only the page of that pointer is there.
    constexpr std::size_t kWeather = 0x6F366C8, kPage = 0x1000;
    auto* image = static_cast<std::byte*>(VirtualAlloc(nullptr, kWeather + kPage, MEM_RESERVE, PAGE_READWRITE));
    Check(image && VirtualAlloc(image + kWeather, 8, MEM_COMMIT, PAGE_READWRITE), "the test has an image");
    const auto base = reinterpret_cast<std::uintptr_t>(image);
    alignas(16) std::array<std::byte, 0xB90> weather{};
    const auto put = [](std::byte* at, const auto& value) { std::memcpy(at, &value, sizeof value); };
    const auto amount = [&](float value) {
        put(weather.data() + 0x1FC, value);
        return decima::rain::Amount(base);
    };

    Check(!decima::rain::Amount(0) && !decima::rain::Amount(base), "no rain is told before a world is there");
    put(image + kWeather, weather.data());
    Check(!amount(.5f), "something else at that place is not the weather");
    put(weather.data(), base + 0x33A6D48);
    Check(amount(.5f) == .5f && amount(0) == 0.f, "the weather's own number is told");
    Check(!amount(std::numeric_limits<float>::quiet_NaN()), "and never one that is none");
    Check(!decima::rain::Falls(), "no rain falls in a program without a game");
}
