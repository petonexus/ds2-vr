#include "decima/graphics_options.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <vector>

#include "decima/scan.h"

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

template <class T>
void Put(auto& bytes, std::size_t at, T value) {
    std::memcpy(bytes.data() + at, &value, sizeof value);
}

void StereoBudget() {
    for (std::uint32_t value : {0u, 1u, 2u, 3u, 4u, 5u, 6u}) {
        std::array<std::byte, decima::kGraphicsOptionsBytes> options{};
        for (const auto field : {0x60, 0x64, 0x7C, 0xA4, 0xAC}) Put(options, field, value);
        // Contact shadows, lighting and the settings on either side of clouds must survive the desktop load.
        for (const auto field : {0x90, 0x94, 0xA8, 0xB0}) Put(options, field, value);
        auto expected = options;
        if (value > 2 && value <= 5) Put<std::uint32_t>(expected, 0x60, 2);
        if (value > 3 && value <= 5) Put<std::uint32_t>(expected, 0x64, 3);
        if (value == 4) Put<std::uint32_t>(expected, 0x7C, 3);
        if (value == 3) Put<std::uint32_t>(expected, 0xAC, 2);
        const auto before = options;
        Check(!decima::ApplyGraphicsOff(options, 1, true) && options == before, "no cloud cap for another profile");
        Check(!decima::ApplyGraphicsOff(options, 0, false) && options == before, "no cloud cap on a failed load");
        Check(decima::ApplyGraphicsOff(options, 0, true).has_value() && options == expected,
              "bound shadow, object and cloud costs without raising low settings or reducing terrain detail");
    }
    for (std::uint32_t ao : {0u, 1u, 2u, 3u, 4u}) {
        for (std::uint32_t reflections : {0u, 1u, 2u, 3u, 4u, 5u, 6u}) {
            std::array<std::byte, decima::kGraphicsOptionsBytes> options{};
            Put(options, 0x6C, ao);
            Put(options, 0x88, reflections);
            Put<std::uint32_t>(options, 0x58, 3);  // texture quality
            Put<std::uint32_t>(options, 0x5C, 4);  // texture filtering
            auto expected = options;
            if (ao == 3) Put<std::uint32_t>(expected, 0x6C, 2);
            if (reflections == 4 || reflections == 5) Put<std::uint32_t>(expected, 0x88, 2);
            const auto original = options;
            Check(!decima::ApplyGraphicsOff(options, 0, false) && options == original, "no override if loading fails");
            Check(!decima::ApplyGraphicsOff(options, 1, true) && options == original, "other graphics profiles stay intact");
            Check(decima::ApplyGraphicsOff(options, 0, true).has_value() && options == expected,
                  "only known ray tracing modes change, without losing texture detail");
        }
    }
}

void Options() {
    std::array<std::byte, decima::kGraphicsOptionsBytes> options;
    options.fill(std::byte{0xA7});
    Put<std::uint32_t>(options, 0x8C, 4);
    Put<std::uint32_t>(options, 0xC4, 2);
    Put<std::uint32_t>(options, 0xC8, 1);
    Put<std::uint32_t>(options, 0x100, 1);
    Put(options, 0x70, 0.5f);
    Put<std::uint8_t>(options, 0x85, 1);
    const auto before = options;
    auto expected = before;
    Put<std::uint32_t>(expected, 0x8C, 0);
    Put<std::uint32_t>(expected, 0xC4, 0);
    Put<std::uint32_t>(expected, 0x100, 0);
    Put(expected, 0x70, 0.0f);
    Put<std::uint8_t>(expected, 0x85, 0);

    Check(!decima::ApplyGraphicsOff(options, 1, true) && options == before, "a different profile stays untouched");
    Check(!decima::ApplyGraphicsOff(options, 0, false) && options == before, "failed native load stays untouched");
    Check(!decima::ApplyGraphicsOff(std::span(options).first(options.size() - 1), 0, true) && options == before,
          "an incomplete options block stays untouched");
    Check(decima::ApplyGraphicsOff(options, 0, true) == decima::GraphicsOptions{4, 2, 1, 0.5f, 1},
          "the override returns the five original values");
    Check(options == expected, "only AA, upscaling method, frame generation, motion blur and lens flares are changed");
    Check(decima::ApplyGraphicsOff(options, 0, true) == decima::GraphicsOptions{}, "a native load already off is valid");

    auto saved = before;
    for (const auto field : {0x60, 0x64, 0x7C, 0x88}) Put<std::uint32_t>(saved, field, 4);
    for (const auto field : {0x6C, 0xAC}) Put<std::uint32_t>(saved, field, 3);
    auto advanced = expected;
    for (const auto field : {0x60, 0x64, 0x7C, 0x88}) Put<std::uint32_t>(advanced, field, 4);
    for (const auto field : {0x6C, 0xAC}) Put<std::uint32_t>(advanced, field, 3);
    Check(decima::ApplyGraphicsOff(saved, 0, true, true).has_value() && saved == advanced,
          "advanced graphics keeps saved shadows, detail, clouds and ray tracing with stereo startup settings");

    for (const auto field : {0x8C, 0xC4, 0x100, 0x70}) {
        options = before;
        Put<std::uint32_t>(options, field, field == 0x70 ? 0xBF800000u : 99u);
        const auto invalid = options;
        Check(!decima::ApplyGraphicsOff(options, 0, true) && options == invalid, "an unknown value prevents all writes");
    }
    // The game draws flares for any value but 0 (0x2219639), so any value is turned off and the rest still applies.
    options = before;
    Put<std::uint8_t>(options, 0x85, 2);
    Check(decima::ApplyGraphicsOff(options, 0, true) == decima::GraphicsOptions{4, 2, 1, 0.5f, 2} && options == expected,
          "any lens flare value is turned off with the rest");
}

void Sites() {
    constexpr auto known = decima::kGraphicsOptionsSites;
    constexpr auto text = known.load - 0x40;
    constexpr auto end = known.save + 0x80;
    std::vector<std::uint8_t> image(end, 0);
    constexpr std::uint32_t nt = 0x80, optional_size = 0xF0, table = nt + 24 + optional_size;
    Put<std::uint16_t>(image, 0, 0x5A4D);
    Put<std::uint32_t>(image, 0x3C, nt);
    Put<std::uint32_t>(image, nt, 0x4550);
    Put<std::uint16_t>(image, nt + 4, 0x8664);
    Put<std::uint16_t>(image, nt + 6, 1);
    Put<std::uint16_t>(image, nt + 20, optional_size);
    Put<std::uint16_t>(image, nt + 24, 0x20B);
    std::memcpy(image.data() + table, ".text", 5);
    Put<std::uint32_t>(image, table + 8, end - text);
    Put<std::uint32_t>(image, table + 12, text);
    const auto load = decima::ParsePattern(decima::kGraphicsOptionSignatures[0].pattern);
    const auto save = decima::ParsePattern(decima::kGraphicsOptionSignatures[1].pattern);
    Check(load && save, "both startup signatures parse");
    if (!load || !save) return;
    std::ranges::copy(load->bytes, image.begin() + known.load);
    std::ranges::copy(save->bytes, image.begin() + known.save);
    std::string problem;
    Check(decima::LocateGraphicsOptions(image, problem) == known && problem.empty(), "both startup sites must be identified");
    image[known.save] = 0;
    Check(!decima::LocateGraphicsOptions(image, problem) && !problem.empty(), "a missing writer blocks the reader too");
    std::ranges::copy(save->bytes, image.begin() + known.save + 0x40);
    Check(!decima::LocateGraphicsOptions(image, problem) && !problem.empty(), "the signature at a different RVA is refused");
    std::ranges::copy(save->bytes, image.begin() + known.save);
    Check(!decima::LocateGraphicsOptions(image, problem) && !problem.empty(), "a duplicate writer is refused");
}

}  // namespace

int main() {
    Options();
    StereoBudget();
    Sites();
    return failures == 0 ? 0 : 1;
}
