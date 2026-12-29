#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "decima/locate.h"
#include "decima/scan.h"
#include "decima/signatures.h"
#include "decima/stereo.h"

namespace {

using decima::Found;
using Bytes = std::vector<std::uint8_t>;

int failures = 0;

void Check(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what.c_str());
        ++failures;
    }
}

// A heap block of exactly the size asked for, so that AddressSanitizer stops any read past either end.
class Exact {
public:
    explicit Exact(std::size_t size) : data_(std::make_unique<std::uint8_t[]>(size)), size_(size) {}
    Exact(const Bytes& from) : Exact(from.size()) { std::memcpy(data_.get(), from.data(), from.size()); }
    std::uint8_t& operator[](std::size_t index) { return data_[index]; }
    std::span<const std::uint8_t> view() const { return {data_.get(), size_}; }

private:
    std::unique_ptr<std::uint8_t[]> data_;
    std::size_t size_;
};

decima::Pattern Parse(const std::string& text) {
    auto pattern = decima::ParsePattern(text);
    Check(pattern.has_value(), "'" + text + "' is a valid pattern");
    return pattern.value_or(decima::Pattern{});
}

using Offsets = std::vector<std::size_t>;

void PatternsKeepBytesAndWildcards() {
    const auto pattern = Parse("48 8b ?? 5C");
    Check(pattern.bytes == Bytes{0x48, 0x8B, 0x00, 0x5C}, "the digits are read in either case");
    Check(pattern.mask == Bytes{0xFF, 0xFF, 0x00, 0xFF}, "only ?? is a wildcard");
    Check(Parse("90").bytes == Bytes{0x90}, "a single exact byte is allowed");
}

void MalformedPatternsAreRefused() {
    const char* const bad[] = {
        "",         " ",       "4",        "489",      "48 8",     "48  89",   " 48 89",   "48 89 ",  "48-89",
        "48,89",    "4G 89",   "?",        "???",      "48 ??? 89", "4? 89",    "?4 89",    "0x48 0x89", "\t48 89",
        "?? 48 89", "48 89 ??", "??",       "?? ?? ??", "?? 48 ??",
    };
    for (const char* text : bad) Check(!decima::ParsePattern(text).has_value(), std::string("refused: '") + text + "'");
}

void WildcardsMatchAnyByte() {
    const Exact data(Bytes{0x10, 0x11, 0x33, 0x10, 0x99, 0x33});
    Check(decima::FindAll(data.view(), Parse("10 ?? 33")) == Offsets{0, 3}, "?? matches any byte, and only one");
    Check(decima::FindAll(data.view(), Parse("10 ?? ?? 10")) == Offsets{0}, "two wildcards in a row");
    Check(decima::FindAll(data.view(), Parse("10 ?? 34")).empty(), "a wildcard does not loosen the bytes around it");
}

void MatchesAtBothEnds() {
    constexpr std::size_t kSize = 4096;
    const Bytes marker{0xA1, 0xB2, 0xC3};
    for (std::size_t at : {std::size_t{0}, std::size_t{1}, kSize / 2, kSize - 4, kSize - marker.size()}) {
        Exact data(kSize);
        std::memcpy(&data[at], marker.data(), marker.size());
        const auto one = decima::FindExactlyOne(data.view(), Parse("A1 B2 C3"));
        Check(one.found == Found::kOne && one.offset == at, "found at " + std::to_string(at));
    }
    Exact cut(kSize);
    cut[kSize - 2] = 0xA1;
    cut[kSize - 1] = 0xB2;
    Check(decima::FindExactlyOne(cut.view(), Parse("A1 B2 C3")).found == Found::kNone, "no match half past the end");

    Exact whole(Bytes{0xA1, 0xB2, 0xC3});
    Check(decima::FindAll(whole.view(), Parse("A1 B2 C3")) == Offsets{0}, "data that is the pattern");
    Check(decima::FindAll(Exact(Bytes{0xA1, 0xB2}).view(), Parse("A1 B2 C3")).empty(), "data shorter than the pattern");
    Check(decima::FindAll(Exact(0).view(), Parse("A1")).empty(), "no data");
    Check(decima::FindAll(whole.view(), decima::Pattern{}).empty(), "an empty pattern finds nothing");
}

void OverlappingMatchesAreCounted() {
    const Exact aaaaa(Bytes{0xAA, 0xAA, 0xAA, 0xAA, 0xAA});
    Check(decima::FindAll(aaaaa.view(), Parse("AA AA")) == Offsets{0, 1, 2, 3}, "AA AA in five AA");
    const Exact period(Bytes{0xAA, 0xBB, 0xAA, 0xBB, 0xAA});
    Check(decima::FindAll(period.view(), Parse("AA BB AA")) == Offsets{0, 2}, "a match starting inside another");
    Check(decima::FindAll(aaaaa.view(), Parse("AA ?? AA")) == Offsets{0, 1, 2}, "overlap with a wildcard");
}

void OneIsToldFromNoneAndSeveral() {
    Bytes bytes{0x01, 0x02, 0x03, 0x01, 0x02, 0x04};
    bytes.insert(bytes.end(), {0x05, 0x05, 0x05});
    const Exact data(bytes);
    const auto none = decima::FindExactlyOne(data.view(), Parse("09 09"));
    Check(none.found == Found::kNone, "no match");
    const auto one = decima::FindExactlyOne(data.view(), Parse("01 02 04"));
    Check(one.found == Found::kOne && one.offset == 3, "one match, and where");
    Check(decima::FindExactlyOne(data.view(), Parse("01 02")).found == Found::kSeveral, "two matches");
    Check(decima::FindExactlyOne(data.view(), Parse("05 05")).found == Found::kSeveral, "two overlapping matches");
    Check(decima::FindExactlyOne(data.view(), Parse("05 05 05")).found == Found::kOne, "one match at the end");
}

// Whichever byte the scan anchors on, the answer is the same: at the very start, in the middle, at the last position,
// and with the pattern sitting just outside the data, where its anchor would be inside the first few bytes.
void EveryAnchorGivesTheSameAnswer() {
    const Bytes wanted{0x11, 0x22, 0x33, 0x44};
    Bytes data(64, 0);
    std::memcpy(&data[0], wanted.data(), wanted.size());
    std::memcpy(&data[30], wanted.data(), wanted.size());
    std::memcpy(&data[data.size() - wanted.size()], wanted.data(), wanted.size());
    const Exact block(data);
    // The two bytes before `inside` and its first two bytes spell the pattern, but the match is not wholly in `inside`.
    Bytes around{0x00, 0x00};
    around.insert(around.end(), wanted.begin(), wanted.end());
    around.insert(around.end(), {0x00, 0x00});
    const std::span<const std::uint8_t> inside = std::span<const std::uint8_t>(around).subspan(4);
    for (std::size_t anchor = 0; anchor < wanted.size(); ++anchor) {
        decima::Pattern pattern = Parse("11 22 33 44");
        pattern.anchor = anchor;
        Check(decima::FindAll(block.view(), pattern) == Offsets{0, 30, 60}, "anchor " + std::to_string(anchor));
        Check(decima::FindAll(inside, pattern).empty(), "no match from outside, anchor " + std::to_string(anchor));
    }
}

void TheSearchAgreesWithAPlainOneOnRandomData() {
    std::mt19937 chance(5);
    const auto pick = [&](unsigned below) { return static_cast<unsigned>(chance() % below); };
    for (int round = 0; round < 500; ++round) {
        Bytes data(pick(40));
        for (auto& byte : data) byte = static_cast<std::uint8_t>(1 + pick(3));
        std::string text;
        std::vector<int> want;  // 1..3, or 0 for a wildcard
        for (unsigned i = 0, length = 1 + pick(4); i < length; ++i) {
            const bool edge = i == 0 || i + 1 == length;
            want.push_back(!edge && pick(3) == 0 ? 0 : static_cast<int>(1 + pick(3)));
            text += (i ? " " : "") + (want.back() ? "0" + std::to_string(want.back()) : std::string("??"));
        }
        Offsets plain;
        for (std::size_t at = 0; at + want.size() <= data.size(); ++at) {
            bool same = true;
            for (std::size_t i = 0; i < want.size(); ++i) same = same && (want[i] == 0 || data[at + i] == want[i]);
            if (same) plain.push_back(at);
        }
        const Exact block(data);
        Check(decima::FindAll(block.view(), Parse(text)) == plain, "random data, pattern '" + text + "'");
    }
}

// memchr looks for the anchor, so it has to be a byte the pattern really fixes, never a wildcard.
void TheAnchorIsAnExactByte() {
    for (const char* text : {"48", "48 ?? 5C", "00 00 ?? ?? 7F", "48 ?? ?? 48"}) {
        const auto pattern = decima::ParsePattern(text);
        Check(pattern && pattern->mask[pattern->anchor] == 0xFF, std::string("exact anchor in '") + text + "'");
    }
    for (const auto& signature : decima::kSignatures) {
        const auto pattern = decima::ParsePattern(signature.pattern);
        Check(pattern && pattern->mask[pattern->anchor] == 0xFF, "exact anchor in " + std::string(signature.name));
    }
}

void TheTableIsMadeOfValidPatterns() {
    std::set<std::string_view> names;
    for (const auto& signature : decima::kSignatures) {
        const std::string name(signature.name);
        Check(!signature.name.empty() && names.insert(signature.name).second, "unique name: " + name);
        Check(decima::ParsePattern(signature.pattern).has_value(), "valid pattern: " + name);
    }
    Check(!names.empty(), "the table is not empty");
}

// --- PE images -------------------------------------------------------------------------------------------------

constexpr std::uint32_t kNt = 0x80, kOptionalSize = 0xF0;
constexpr std::uint32_t kOptional = kNt + 24, kTable = kOptional + kOptionalSize, kHeadersEnd = kTable + 2 * 40;
constexpr std::uint32_t kTextRva = 0x1000, kTextSize = 0x100, kDataRva = 0x1100, kDataSize = 0x40;
constexpr std::uint32_t kImageSize = kDataRva + kDataSize;

template <class T>
void Put(Bytes& image, std::size_t at, T value) {
    std::memcpy(&image[at], &value, sizeof(T));
}

void PutSection(Bytes& image, std::size_t at, const char* name, std::uint32_t size, std::uint32_t rva) {
    std::memcpy(&image[at], name, std::strlen(name));
    Put<std::uint32_t>(image, at + 8, size);
    Put<std::uint32_t>(image, at + 12, rva);
    Put<std::uint32_t>(image, at + 16, size);
}

// A small image as Windows maps it. The `.data` section comes first in the table, so `.text` is not the first one.
Bytes GoodImage() {
    Bytes image(kImageSize, 0);
    Put<std::uint16_t>(image, 0, 0x5A4D);
    Put<std::uint32_t>(image, 0x3C, kNt);
    Put<std::uint32_t>(image, kNt, 0x4550);
    Put<std::uint16_t>(image, kNt + 4, 0x8664);
    Put<std::uint16_t>(image, kNt + 6, 2);
    Put<std::uint16_t>(image, kNt + 20, kOptionalSize);
    Put<std::uint16_t>(image, kOptional, 0x20B);
    PutSection(image, kTable, ".data", kDataSize, kDataRva);
    PutSection(image, kTable + 40, ".text", kTextSize, kTextRva);
    for (std::uint32_t i = 0; i < kTextSize; ++i) image[kTextRva + i] = static_cast<std::uint8_t>(i * 7 + 3);
    return image;
}

bool Inside(std::span<const std::uint8_t> inner, std::span<const std::uint8_t> outer) {
    const auto a = reinterpret_cast<std::uintptr_t>(inner.data()), b = reinterpret_cast<std::uintptr_t>(outer.data());
    return a >= b && a + inner.size() <= b + outer.size();
}

void TheTextSectionIsFoundFromTheHeaders() {
    Bytes image = GoodImage();
    const Bytes marker{0xDE, 0xAD, 0xBE, 0xEF};
    std::memcpy(&image[kTextRva + 0x20], marker.data(), marker.size());
    const Exact block(image);
    const auto text = decima::TextSection(block.view());
    Check(text.has_value(), "a good image has a .text");
    if (!text) return;
    Check(text->rva == kTextRva && text->bytes.size() == kTextSize, "where .text is and how long");
    Check(Inside(text->bytes, block.view()) && text->bytes.data() == block.view().data() + kTextRva,
          "inside the image, where the header says");
    const auto found = decima::FindExactlyOne(text->bytes, Parse("DE AD BE EF"));
    Check(found.found == Found::kOne && text->rva + found.offset == kTextRva + 0x20, "a match turns into an RVA");
}

void StereoRequiresEverySiteExactlyOnce() {
    using decima::stereo::kSignatures;
    constexpr std::uint32_t length = 4096;
    Bytes image = GoodImage();
    image.resize(kTextRva + length + kDataSize);
    PutSection(image, kTable, ".data", kDataSize, kTextRva + length);
    PutSection(image, kTable + 40, ".text", length, kTextRva);
    std::vector<std::uint32_t> expected;
    std::uint32_t next = kTextRva;
    for (const auto& site : kSignatures) {
        const Bytes bytes = Parse(std::string(site.pattern)).bytes;
        if (bytes.empty() || bytes.size() > 64 || next + 128 > image.size()) {
            Check(false, "stereo fixture is too small");
            return;
        }
        expected.push_back(next);
        std::memcpy(&image[next], bytes.data(), bytes.size());
        next += 64;
    }
    std::string why;
    const auto scan = [&] { return decima::LocateAll(image, kSignatures, why); };
    Check(expected.size() == 44 && scan() == expected, "all stereo sites in order");
    for (auto at : expected) {
        image[at] ^= 1;
        Check(scan().empty() && !why.empty(), "a missing stereo site withholds the entire set");
        image[at] ^= 1;
        std::memcpy(&image[next], &image[at], 64);
        Check(scan().empty() && !why.empty(), "an ambiguous stereo site withholds the entire set");
        std::memset(&image[next], 0, 64);
    }
    Check(scan() == expected && why.empty(), "a clean image still passes");
}

void PlacesAreGivenAllTogetherOrNotAtAll() {
    Bytes image = GoodImage();
    const Bytes first{0xDE, 0xAD, 0xBE, 0xEF}, second{0xCA, 0xFE, 0xCA, 0xFE, 0x01};
    std::memcpy(&image[kTextRva + 0x20], first.data(), first.size());
    std::memcpy(&image[kTextRva + 0x80], second.data(), second.size());
    const decima::Signature table[] = {{"second", "CA FE CA FE 01"}, {"first", "DE AD ?? EF"}};
    std::string problem = "left from before";
    const std::vector<std::uint32_t> both{kTextRva + 0x80, kTextRva + 0x20};
    Check(decima::LocateAll(image, table, problem) == both && problem.empty(), "every place, in the table's order");

    image[kTextRva + 0x80] = 0;
    Check(decima::LocateAll(image, table, problem).empty() && problem == "second is not there",
          "one missing place withholds the others: " + problem);
    std::memcpy(&image[kTextRva + 0x40], first.data(), first.size());
    Check(decima::LocateAll(image, table, problem).empty() &&
              problem == "second is not there; first is there more than once",
          "every reason is given: " + problem);
    const decima::Signature broken[] = {{"broken", "DE A"}};
    Check(decima::LocateAll(image, broken, problem).empty() && !problem.empty(), "a malformed signature finds nothing");
    image[0] = 0;
    Check(decima::LocateAll(image, table, problem).empty() && !problem.empty(), "an unreadable image gives nothing");
}

void AnOldLinkersZeroVirtualSizeMeansTheSizeInTheFile() {
    Bytes image = GoodImage();
    Put<std::uint32_t>(image, kTable + 40 + 8, 0);
    Put<std::uint32_t>(image, kTable + 40 + 16, 0x80);
    const auto text = decima::TextSection(Exact(image).view());
    Check(text.has_value() && text->bytes.size() == 0x80, "VirtualSize 0 falls back to SizeOfRawData");
}

void ImagesThatAreNotAGoodPeAreRefused() {
    struct Case {
        const char* what;
        void (*corrupt)(Bytes&);
    };
    const Case cases[] = {
        {"not MZ", [](Bytes& i) { Put<std::uint16_t>(i, 0, 0x4D4D); }},
        {"e_lfanew past the end", [](Bytes& i) { Put<std::uint32_t>(i, 0x3C, kImageSize); }},
        {"e_lfanew near 4 GB", [](Bytes& i) { Put<std::uint32_t>(i, 0x3C, 0xFFFFFFFF); }},
        {"signature half outside", [](Bytes& i) { Put<std::uint32_t>(i, 0x3C, kImageSize - 2); }},
        {"not PE", [](Bytes& i) { Put<std::uint32_t>(i, kNt, 0x4550 + 1); }},
        {"32-bit machine", [](Bytes& i) { Put<std::uint16_t>(i, kNt + 4, 0x014C); }},
        {"32-bit optional header", [](Bytes& i) { Put<std::uint16_t>(i, kOptional, 0x10B); }},
        {"no sections", [](Bytes& i) { Put<std::uint16_t>(i, kNt + 6, 0); }},
        {"section table past the end", [](Bytes& i) { Put<std::uint16_t>(i, kNt + 6, 0xFFFF); }},
        {"optional header past the end", [](Bytes& i) { Put<std::uint16_t>(i, kNt + 20, 0xFFFF); }},
        {"no .text", [](Bytes& i) { i[kTable + 40 + 1] = 'T'; }},
        {"empty .text",
         [](Bytes& i) {
             Put<std::uint32_t>(i, kTable + 40 + 8, 0);
             Put<std::uint32_t>(i, kTable + 40 + 16, 0);
         }},
        {".text starts past the end", [](Bytes& i) { Put<std::uint32_t>(i, kTable + 40 + 12, kImageSize); }},
        {".text ends past the end", [](Bytes& i) { Put<std::uint32_t>(i, kTable + 40 + 12, kImageSize - 0x10); }},
        {".text as long as 4 GB", [](Bytes& i) { Put<std::uint32_t>(i, kTable + 40 + 8, 0xFFFFFFFF); }},
        {".text where adding wraps", [](Bytes& i) { Put<std::uint32_t>(i, kTable + 40 + 12, 0xFFFFFFF0); }},
    };
    for (const auto& item : cases) {
        Bytes image = GoodImage();
        item.corrupt(image);
        Check(!decima::TextSection(Exact(image).view()).has_value(), std::string("refused: ") + item.what);
    }
}

// A file cut short, and a header with any one byte spoiled, give nothing or a section that is wholly inside the image.
// The blocks are exact, so AddressSanitizer reports a read outside them.
void TruncatedAndCorruptHeadersNeverLeaveTheImage() {
    const Bytes good = GoodImage();
    for (std::size_t length = 0; length <= good.size(); ++length) {
        const Exact cut(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(length)));
        const auto text = decima::TextSection(cut.view());
        const bool whole = length >= kTextRva + kTextSize;
        Check(text.has_value() == whole, "cut at " + std::to_string(length));
        Check(!text || Inside(text->bytes, cut.view()), "inside after a cut at " + std::to_string(length));
    }
    for (std::size_t at = 0; at < kHeadersEnd; ++at) {
        for (int value : {0x00, 0x01, 0x7F, 0x80, 0xFF}) {
            Bytes image = good;
            image[at] = static_cast<std::uint8_t>(value);
            const Exact block(image);
            const auto text = decima::TextSection(block.view());
            Check(!text || Inside(text->bytes, block.view()),
                  "inside after byte " + std::to_string(at) + " = " + std::to_string(value));
        }
    }
}

}  // namespace

int main() {
    PatternsKeepBytesAndWildcards();
    MalformedPatternsAreRefused();
    WildcardsMatchAnyByte();
    MatchesAtBothEnds();
    OverlappingMatchesAreCounted();
    OneIsToldFromNoneAndSeveral();
    EveryAnchorGivesTheSameAnswer();
    TheSearchAgreesWithAPlainOneOnRandomData();
    TheAnchorIsAnExactByte();
    TheTableIsMadeOfValidPatterns();
    TheTextSectionIsFoundFromTheHeaders();
    PlacesAreGivenAllTogetherOrNotAtAll();
    StereoRequiresEverySiteExactlyOnce();
    AnOldLinkersZeroVirtualSizeMeansTheSizeInTheFile();
    ImagesThatAreNotAGoodPeAreRefused();
    TruncatedAndCorruptHeadersNeverLeaveTheImage();
    if (failures == 0) std::printf("scan: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
