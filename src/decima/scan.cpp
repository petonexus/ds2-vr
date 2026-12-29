#include "decima/scan.h"

#include <algorithm>
#include <cstring>

namespace decima {

namespace {

int HexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// Bytes that fill x64 code. memchr stops at each of them, so a pattern anchors on another byte when it has one.
constexpr std::uint8_t kCommon[] = {0x00, 0x01, 0x0F, 0x10, 0x24, 0x41, 0x48, 0x4C,
                                    0x83, 0x89, 0x8B, 0x8D, 0xCC, 0xE8, 0xFF};

// An exact byte, the first one that is not common; failing that, the first byte, which a valid pattern makes exact.
std::size_t ChooseAnchor(std::span<const std::uint8_t> bytes, std::span<const std::uint8_t> mask) {
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        const bool common = std::find(std::begin(kCommon), std::end(kCommon), bytes[i]) != std::end(kCommon);
        if (mask[i] == 0xFF && !common) return i;
    }
    return 0;
}

struct PatternView {
    std::span<const std::uint8_t> bytes, mask;
    std::size_t anchor;
};

// True when the n bytes at `at` equal the pattern everywhere but under a wildcard. The caller keeps `at` + n inside
// the data.
bool Matches(const std::uint8_t* at, PatternView pattern) {
    std::uint8_t different = 0;
    for (std::size_t i = 0; i < pattern.bytes.size(); ++i) {
        different |= static_cast<std::uint8_t>((at[i] ^ pattern.bytes[i]) & pattern.mask[i]);
    }
    return different == 0;
}

// Calls on_match(offset) for each match, overlapping ones included, until it returns false. The anchor byte is looked
// for with memchr, which is much faster than comparing the whole pattern at every position.
template <class OnMatch>
void ForEachMatch(std::span<const std::uint8_t> data, PatternView pattern, OnMatch on_match) {
    const std::size_t length = pattern.bytes.size();
    if (data.size() < length || pattern.mask.size() != length || pattern.anchor >= length ||
        pattern.mask[pattern.anchor] != 0xFF) {
        return;
    }
    const std::uint8_t* const first = data.data();
    // The anchor can sit anywhere from index `anchor` to the last position at which the pattern still fits.
    const std::uint8_t* at = first + pattern.anchor;
    const std::uint8_t* const end = first + (data.size() - length) + pattern.anchor + 1;
    while (at < end) {
        at = static_cast<const std::uint8_t*>(
            std::memchr(at, pattern.bytes[pattern.anchor], static_cast<std::size_t>(end - at)));
        if (at == nullptr) return;
        const auto start = static_cast<std::size_t>(at - first) - pattern.anchor;
        if (Matches(first + start, pattern) && !on_match(start)) return;
        ++at;
    }
}

Single FindOne(std::span<const std::uint8_t> data, PatternView pattern) {
    Single result;
    ForEachMatch(data, pattern, [&](std::size_t offset) {
        if (result.found == Found::kNone) {
            result = {Found::kOne, offset};
            return true;
        }
        result.found = Found::kSeveral;
        return false;
    });
    return result;
}

// Reads little-endian numbers from the image and refuses to look past its end.
class Image {
public:
    explicit Image(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    bool Holds(std::uint64_t at, std::uint64_t count) const {
        return at <= bytes_.size() && count <= bytes_.size() - at;
    }

    template <class T>
    bool Read(std::uint64_t at, T& value) const {
        if (!Holds(at, sizeof(T))) return false;
        std::memcpy(&value, bytes_.data() + at, sizeof(T));  // The PE format is little-endian, like x64.
        return true;
    }

    std::span<const std::uint8_t> bytes() const { return bytes_; }

private:
    std::span<const std::uint8_t> bytes_;
};

constexpr std::uint16_t kDosMagic = 0x5A4D;       // "MZ"
constexpr std::uint32_t kNtSignature = 0x4550;    // "PE\0\0"
constexpr std::uint16_t kMachineX64 = 0x8664;
constexpr std::uint16_t kOptionalMagic64 = 0x20B;
constexpr std::uint64_t kFileHeaderSize = 20;
constexpr std::uint64_t kSectionHeaderSize = 40;
constexpr char kTextName[8] = {'.', 't', 'e', 'x', 't', 0, 0, 0};

}  // namespace

std::optional<Pattern> ParsePattern(std::string_view text) {
    Pattern pattern;
    std::size_t at = 0;
    for (;;) {
        if (text.size() - at < 2) return std::nullopt;  // Empty, a lone digit or a trailing space.
        const char high = text[at], low = text[at + 1];
        if (high == '?' && low == '?') {
            pattern.bytes.push_back(0);
            pattern.mask.push_back(0x00);
        } else {
            const int high_value = HexValue(high), low_value = HexValue(low);
            if (high_value < 0 || low_value < 0) return std::nullopt;
            pattern.bytes.push_back(static_cast<std::uint8_t>(high_value * 16 + low_value));
            pattern.mask.push_back(0xFF);
        }
        at += 2;
        if (at == text.size()) break;
        if (text[at] != ' ') return std::nullopt;  // Three digits, or any other separator.
        ++at;
    }
    if (pattern.mask.front() == 0x00 || pattern.mask.back() == 0x00) return std::nullopt;
    pattern.anchor = ChooseAnchor(pattern.bytes, pattern.mask);
    return pattern;
}

std::vector<std::size_t> FindAll(std::span<const std::uint8_t> data, const Pattern& pattern) {
    std::vector<std::size_t> offsets;
    ForEachMatch(data, {pattern.bytes, pattern.mask, pattern.anchor}, [&](std::size_t offset) {
        offsets.push_back(offset);
        return true;
    });
    return offsets;
}

Single FindExactlyOne(std::span<const std::uint8_t> data, const Pattern& pattern) {
    return FindOne(data, {pattern.bytes, pattern.mask, pattern.anchor});
}

Single FindExactlyOne(std::span<const std::uint8_t> data, std::span<const std::uint8_t> bytes,
                      std::span<const std::uint8_t> mask) noexcept {
    if (bytes.empty() || mask.size() != bytes.size() || mask.front() != 0xFF) return {};
    return FindOne(data, {bytes, mask, ChooseAnchor(bytes, mask)});
}

std::optional<Section> TextSection(std::span<const std::uint8_t> image_bytes) {
    const Image image(image_bytes);
    std::uint16_t dos_magic = 0;
    std::uint32_t nt_offset = 0;
    if (!image.Read(0, dos_magic) || dos_magic != kDosMagic || !image.Read(0x3C, nt_offset)) return std::nullopt;

    std::uint32_t signature = 0;
    std::uint16_t machine = 0, section_count = 0, optional_size = 0;
    const std::uint64_t file_header = std::uint64_t{nt_offset} + 4;
    if (!image.Read(nt_offset, signature) || signature != kNtSignature) return std::nullopt;
    if (!image.Read(file_header, machine) || machine != kMachineX64) return std::nullopt;
    if (!image.Read(file_header + 2, section_count) || !image.Read(file_header + 16, optional_size)) {
        return std::nullopt;
    }

    const std::uint64_t optional_header = file_header + kFileHeaderSize;
    std::uint16_t optional_magic = 0;
    if (!image.Read(optional_header, optional_magic) || optional_magic != kOptionalMagic64) return std::nullopt;
    if (!image.Holds(optional_header, optional_size)) return std::nullopt;

    const std::uint64_t table = optional_header + optional_size;
    if (!image.Holds(table, std::uint64_t{section_count} * kSectionHeaderSize)) return std::nullopt;

    for (std::uint64_t index = 0; index < section_count; ++index) {
        const std::uint64_t header = table + index * kSectionHeaderSize;
        char name[8] = {};
        std::uint32_t virtual_size = 0, rva = 0, raw_size = 0;
        if (!image.Read(header, name) || !image.Read(header + 8, virtual_size) || !image.Read(header + 12, rva) ||
            !image.Read(header + 16, raw_size)) {
            return std::nullopt;
        }
        if (std::memcmp(name, kTextName, sizeof(name)) != 0) continue;
        // The loader maps VirtualSize bytes; old linkers left it 0 and meant the size in the file.
        const std::uint64_t size = virtual_size != 0 ? virtual_size : raw_size;
        if (size == 0 || !image.Holds(rva, size)) return std::nullopt;
        return Section{rva, image.bytes().subspan(rva, static_cast<std::size_t>(size))};
    }
    return std::nullopt;
}

}  // namespace decima
