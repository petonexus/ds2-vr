#include "decima/stereo_sites.h"

#include <algorithm>

#include "decima/scan.h"

namespace decima::stereo {
namespace {

constexpr std::size_t kMaxSignatureSize = [] {
    std::size_t longest = 0;
    for (const auto& site : kSignatures) longest = std::max(longest, site.pattern.size());
    for (const auto& site : decima::kSignatures) longest = std::max(longest, site.pattern.size());
    return (longest + 1) / 3;
}();

struct FixedPattern {
    std::array<std::uint8_t, kMaxSignatureSize> bytes{}, mask{};
    std::size_t size = 0;

    Single Find(std::span<const std::uint8_t> data) const noexcept {
        return FindExactlyOne(data, std::span(bytes).first(size), std::span(mask).first(size));
    }
};

constexpr int HexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

constexpr FixedPattern Compile(std::string_view text) {
    FixedPattern pattern;
    if (text.empty() || text.size() % 3 != 2) return {};
    for (std::size_t at = 0; at < text.size(); at += 3) {
        if (at != 0 && text[at - 1] != ' ') return {};
        const std::size_t i = pattern.size++;
        if (text[at] == '?' && text[at + 1] == '?') continue;
        const int hi = HexDigit(text[at]), lo = HexDigit(text[at + 1]);
        if (hi < 0 || lo < 0) return {};
        pattern.bytes[i] = static_cast<std::uint8_t>(hi * 16 + lo);
        pattern.mask[i] = 0xFF;
    }
    if (pattern.mask[0] == 0 || pattern.mask[pattern.size - 1] == 0) return {};
    return pattern;
}

constexpr auto kPatterns = [] {
    std::array<FixedPattern, kSiteCount> patterns{};
    for (std::size_t i = 0; i < kSiteCount; ++i) patterns[i] = Compile(kSignatures[i].pattern);
    return patterns;
}();

constexpr bool SitesAgree() {
    constexpr auto first_adjustment = kReadOnlySiteRvas.size();
    for (std::size_t i = 0; i < kSiteCount; ++i) {
        const auto& pattern = kPatterns[i];
        if (pattern.size == 0) return false;
        for (std::size_t other = 0; other < i; ++other) {
            const auto a = SignatureRva(i), b = SignatureRva(other);
            if (a < b + kPatterns[other].size && b < a + pattern.size) return false;
        }
        if (i < first_adjustment) continue;
        const auto& adjustment = kAdjustments[i - first_adjustment];
        if (adjustment.name != kSignatures[i].name || adjustment.size == 0 ||
            adjustment.size > kMaxAdjustmentSize || adjustment.offset + adjustment.size > pattern.size) {
            return false;
        }
        bool changes = false;
        for (std::size_t byte = 0; byte < adjustment.size; ++byte) {
            const auto at = adjustment.offset + byte;
            if (pattern.mask[at] != 0xFF || pattern.bytes[at] != adjustment.original[byte]) return false;
            changes |= adjustment.original[byte] != adjustment.replacement[byte];
        }
        if (!changes) return false;
    }
    return true;
}

static_assert(kReadOnlySiteRvas.size() + kAdjustments.size() == kSiteCount);
static_assert(kSignatures[0].name == "SourceSetConsumer" && kSignatures[1].name == "CameraStateSetFromFrustum" &&
              kSignatures[2].name == "RecordFromCamera" && kSignatures[3].name == "ViewModeArrayRead" &&
              kSignatures[4].name == "ForwardMode");
static_assert(SitesAgree());

}  // namespace

SiteVerification VerifySites(std::span<const std::uint8_t> image) noexcept {
    const auto text = TextSection(image);
    if (!text) return {SiteStatus::InvalidImage};

    // Check all expected locations before scanning the full section for duplicates.
    for (std::size_t i = 0; i < kSiteCount; ++i) {
        const auto rva = SignatureRva(i);
        if (rva < text->rva) return {SiteStatus::OutsideText, i};
        const std::size_t at = rva - text->rva;
        const auto& pattern = kPatterns[i];
        if (at > text->bytes.size() || pattern.size > text->bytes.size() - at) return {SiteStatus::OutsideText, i};
        const auto site = text->bytes.subspan(at, pattern.size);
        if (i >= kReadOnlySiteRvas.size()) {
            const auto& adjustment = kAdjustments[i - kReadOnlySiteRvas.size()];
            if (!std::ranges::equal(site.subspan(adjustment.offset, adjustment.size),
                                    std::span(adjustment.original).first(adjustment.size))) {
                return {SiteStatus::OriginalBytesDiffer, i};
            }
        }
        if (pattern.Find(site).found != Found::kOne) return {SiteStatus::SignatureDiffers, i};
    }
    for (std::size_t i = 0; i < kSiteCount; ++i) {
        if (kPatterns[i].Find(text->bytes).found != Found::kOne) return {SiteStatus::AmbiguousSignature, i};
    }
    return {SiteStatus::Verified};
}

bool CheckRenderTrial(std::span<const std::uint8_t> image) noexcept {
    const auto text = TextSection(image);
    if (!text || VerifySites(image).status != SiteStatus::Verified) return false;
    for (const auto& site : decima::kSignatures) {
        const auto pattern = Compile(site.pattern);
        if (!pattern.size || pattern.Find(text->bytes).found != Found::kOne) return false;
    }
    return true;
}

bool QualityMatches(std::span<const std::uint8_t> image, bool both_eyes) noexcept {
    // The paired renderer also depends on the original view selection remaining intact.
    constexpr auto draw = kReadOnlySiteRvas[4];
    const auto& mode = kPatterns[4];
    if (draw > image.size() || mode.size > image.size() - draw ||
        mode.Find(image.subspan(draw, mode.size)).found != Found::kOne) return false;
    for (const auto& edit : kAdjustments) {
        const std::size_t offset = edit.signature_rva + edit.offset;
        if (offset > image.size() || edit.size > image.size() - offset) return false;
        const auto& expected = both_eyes ? edit.replacement : edit.original;
        if (!std::ranges::equal(image.subspan(offset, edit.size), std::span(expected).first(edit.size))) return false;
    }
    return true;
}

}  // namespace decima::stereo
