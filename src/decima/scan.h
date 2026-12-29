// Finds byte patterns in code. It reads memory only through the spans it is given and never past their ends, so it can
// run on the game's own `.text` once the mod is loaded.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace decima {

// A signature in memory form. Only ParsePattern makes valid ones.
struct Pattern {
    std::vector<std::uint8_t> bytes;  // What to find. Wildcard places hold 0.
    std::vector<std::uint8_t> mask;   // 0xFF where `bytes` must match, 0x00 for a wildcard.
    std::size_t anchor = 0;           // Index of an exact byte; the scan looks for it first.
};

// Text such as "48 89 ?? 5C": two hex digits (either case) or ?? for any byte, one space between, nothing around. The
// first and last byte must be exact, so a match starts and ends on a byte that is known; that also refuses a pattern
// made only of wildcards. Returns nothing for anything else: empty, odd digits, other separators, half wildcards.
std::optional<Pattern> ParsePattern(std::string_view text);

// Every place `pattern` matches in `data`, in increasing order, as offsets from the start of `data`. Matches may
// overlap, and each one counts.
std::vector<std::size_t> FindAll(std::span<const std::uint8_t> data, const Pattern& pattern);

enum class Found { kNone, kOne, kSeveral };

struct Single {
    Found found = Found::kNone;
    std::size_t offset = 0;  // Where the only match is; meaningful only for kOne.
};

// Tells no match from one from several. Stops at the second match, so a pattern that is far too common is still cheap.
Single FindExactlyOne(std::span<const std::uint8_t> data, const Pattern& pattern);
// The same scan over a fixed pattern. No owned storage is needed.
Single FindExactlyOne(std::span<const std::uint8_t> data, std::span<const std::uint8_t> bytes,
                      std::span<const std::uint8_t> mask) noexcept;

// The `.text` section of a 64-bit PE image laid out as Windows maps it: `image` starts at the module's base address
// and covers the whole mapped image. Only what the headers promise and `image` really holds is accepted; anything
// else (truncated, corrupt, 32-bit, no `.text`, a section that leaves `image`) gives nothing.
struct Section {
    std::uint32_t rva = 0;                // From the base of the module to the first byte of `bytes`.
    std::span<const std::uint8_t> bytes;  // Inside `image`.
};
std::optional<Section> TextSection(std::span<const std::uint8_t> image);

}  // namespace decima
