#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <vector>

#include "decima/scan.h"
#include "decima/render_trial.h"
#include "decima/stereo_sites.h"

namespace {
using namespace decima::stereo;
using Bytes = std::vector<std::uint8_t>;

void Check(bool pass, const char* what) {
    if (pass) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    std::exit(1);
}

void Expect(SiteVerification got, SiteStatus status, std::size_t index, const char* what) {
    if (got.status != status || got.site != index) {
        std::fprintf(stderr, "status %d at site %zu (expected %d at site %zu)\n",
                     static_cast<int>(got.status), got.site, static_cast<int>(status), index);
        Check(false, what);
    }
}

template <class T>
void Put(Bytes& image, std::size_t at, T value) {
    std::memcpy(image.data() + at, &value, sizeof value);
}

constexpr std::uint32_t kNT = 0x80, kOptionalSize = 0xF0, kTable = kNT + 24 + kOptionalSize;
constexpr auto kFirst = *std::min_element(kAdjustments.begin(), kAdjustments.end(), [](auto& a, auto& b) {
    return a.signature_rva < b.signature_rva;
});
constexpr auto kText = kFirst.signature_rva & ~0xFFFu;
constexpr auto kEnd = (kReadOnlySiteRvas[1] + 0x2000u) & ~0xFFFu;
constexpr auto kSpare = kEnd - 0x80;

Bytes Fixture() {
    Bytes image(kEnd, 0);
    std::fill(image.begin() + kText, image.end(), std::uint8_t{0xCC});
    Put<std::uint16_t>(image, 0, 0x5A4D);
    Put(image, 0x3C, kNT);
    Put<std::uint32_t>(image, kNT, 0x4550);
    Put<std::uint16_t>(image, kNT + 4, 0x8664);
    Put<std::uint16_t>(image, kNT + 6, 1);
    Put<std::uint16_t>(image, kNT + 20, kOptionalSize);
    Put<std::uint16_t>(image, kNT + 24, 0x20B);
    std::memcpy(image.data() + kTable, ".text", 5);
    Put(image, kTable + 8, kEnd - kText);
    Put(image, kTable + 12, kText);
    Put(image, kTable + 16, kEnd - kText);
    for (std::size_t i = 0; i < kSiteCount; ++i) {
        const auto parsed = decima::ParsePattern(kSignatures[i].pattern);
        Check(parsed.has_value(), "each existing signature is valid");
        const auto rva = SignatureRva(i);
        Check(rva >= kText && rva + parsed->bytes.size() <= kSpare, "the fixture contains every site");
        std::ranges::copy(parsed->bytes, image.begin() + rva);
    }
    return image;
}

void SyntheticImages() {
    Bytes image = Fixture();
    Expect(VerifySites(image), SiteStatus::Verified, kSiteCount, "all 44 clean sites pass");
    Expect(VerifySites(std::span<const std::uint8_t>(image).first(kText)), SiteStatus::InvalidImage, kSiteCount,
           "a truncated PE fails without reading outside the span");
    Put(image, kTable + 8, kReadOnlySiteRvas[1] - kText + 1);
    Expect(VerifySites(image), SiteStatus::OutsideText, 1,
           "the complete signature must lie inside the declared text section");
    Put(image, kTable + 8, kEnd - kText);

    for (std::size_t i = 0; i < kReadOnlySiteRvas.size(); ++i) {
        const auto rva = SignatureRva(i);
        image[rva] ^= 1;
        Expect(VerifySites(image), SiteStatus::SignatureDiffers, i, "each unchanged site is checked");
        image[rva] ^= 1;
    }

    for (std::size_t i = 0; i < kAdjustments.size(); ++i) {
        const auto& site = kAdjustments[i];
        const auto where = image.begin() + site.signature_rva + site.offset;
        std::copy_n(site.replacement.begin(), site.size, where);
        Expect(VerifySites(image), SiteStatus::OriginalBytesDiffer, i + kReadOnlySiteRvas.size(),
               "one applied adjustment is enough to fail");
        std::copy_n(site.original.begin(), site.size, where);
    }
    const auto& first = kAdjustments.front();
    const auto& last = kAdjustments.back();
    const auto where = image.begin() + last.signature_rva + last.offset;
    *where ^= 1;
    Expect(VerifySites(image), SiteStatus::OriginalBytesDiffer, kSiteCount - 1,
           "an unknown alteration also fails");
    *where ^= 1;

    const auto signature = decima::ParsePattern(kSignatures[kReadOnlySiteRvas.size()].pattern);
    std::ranges::copy(signature->bytes, image.begin() + kSpare);
    Expect(VerifySites(image), SiteStatus::AmbiguousSignature, kReadOnlySiteRvas.size(),
           "a second occurrence cannot pass even when the known RVA matches");
    const auto context = first.signature_rva + first.offset + first.size;
    image[context] ^= 1;
    Expect(VerifySites(image), SiteStatus::SignatureDiffers, kReadOnlySiteRvas.size(),
           "an occurrence elsewhere cannot replace the known site");
    image[context] ^= 1;
    std::fill_n(image.begin() + kSpare, signature->bytes.size(), std::uint8_t{0xCC});
    Expect(VerifySites(image), SiteStatus::Verified, kSiteCount, "the restored synthetic image passes again");
    Check(!CheckRenderTrial(image), "without startup signatures a trial must be refused");
    struct Pages {
        bool opened = false;
        bool closed = false;
        bool fail_open = false;
        int fail_flush = 0;
        bool fail_close = false;
        bool Open() { opened = true; return !fail_open; }
        bool Flush() { return fail_flush-- <= 0; }
        bool Close() { closed = true; return !fail_close; }
    };
    Pages missing;
    Check(PrepareTrial(image, missing) == TrialResult::Original && !missing.opened,
          "no changes when even one component of preflight is absent");
    auto pos = kText + 0x100u;
    for (const auto& site : decima::kSignatures) {
        const auto pattern = decima::ParsePattern(site.pattern);
        Check(pattern.has_value(), "startup pattern parses");
        std::ranges::copy(pattern->bytes, image.begin() + pos);
        pos += 0x200;
    }
    Check(CheckRenderTrial(image) && QualityMatches(image, false), "accept a complete clean renderer fixture");
    Check(!QualityMatches(image, true), "clean renderer is not a dual-view renderer");
    Pages denied;
    denied.fail_open = true;
    Check(PrepareTrial(image, denied) == TrialResult::Original && denied.closed && QualityMatches(image, false),
          "failure to prepare every page must leave the renderer untouched");
    Pages retry;
    retry.fail_flush = 1;
    Check(PrepareTrial(image, retry) == TrialResult::Original && retry.closed && QualityMatches(image, false),
          "restore all forty original ranges if the renderer cannot be published");
    Pages twice;
    twice.fail_flush = 2;
    Check(PrepareTrial(image, twice) == TrialResult::Unsafe && twice.closed && QualityMatches(image, false),
          "reject the process if retirement of the original bytes cannot be verified");
    Pages normal;
    auto copy = image;
    Check(PrepareTrial(copy, normal) == TrialResult::Paired && normal.closed && QualityMatches(copy, true),
          "complete static preparation before returning to the game");
    constexpr auto draw = 0x2542FFAu;
    Check(kReadOnlySiteRvas.size() == 5 && kReadOnlySiteRvas.back() == draw &&
          std::equal(image.begin() + draw, image.begin() + draw + 4, copy.begin() + draw),
          "keep the native instance draw mode in the second eye");
    copy[draw] ^= 1;
    Check(!QualityMatches(copy, true), "a changed view selection cannot pass for the paired renderer");
    copy[draw] ^= 1;
    Pages unprotected;
    unprotected.fail_close = true;
    copy = image;
    Check(PrepareTrial(copy, unprotected) == TrialResult::Unsafe, "failed protection cleanup cannot enter gameplay");
    for (const auto& edit : kAdjustments) {
        const auto rva = edit.signature_rva + edit.offset;
        std::copy_n(edit.replacement.begin(), edit.size, image.begin() + rva);
        Check(!QualityMatches(image, false), "a partial renderer cannot pass for the original");
        if (&edit != &kAdjustments.back()) Check(!QualityMatches(image, true), "partial quality support is never ready");
    }
    Check(!CheckRenderTrial(image) && QualityMatches(image, true), "recognize a complete secondary renderer once");
    Check(!QualityMatches({}, true), "truncated image fails the quality check");
}

void ReadLabImage(const wchar_t* path) {
    // SEC_IMAGE_NO_EXECUTE maps a local PE for reading in this verification utility.
    const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                                    nullptr);
    Check(file != INVALID_HANDLE_VALUE, "open the supplied lab PE read-only");
    const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, nullptr);
    Check(mapping != nullptr, "map the supplied PE without executable pages");
    const auto* image = static_cast<const std::uint8_t*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    Check(image != nullptr, "view the lab PE as a mapped image");
    MEMORY_BASIC_INFORMATION headers{};
    Check(VirtualQuery(image, &headers, sizeof(headers)) != 0 && headers.BaseAddress == image &&
              headers.RegionSize >= sizeof(IMAGE_NT_HEADERS64),
          "the mapped image has room for its headers");
    IMAGE_DOS_HEADER dos{};
    std::memcpy(&dos, image, sizeof(dos));
    Check(dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew >= 0 &&
              static_cast<std::size_t>(dos.e_lfanew) <= headers.RegionSize - sizeof(IMAGE_NT_HEADERS64),
          "the DOS header points inside the mapped headers");
    IMAGE_NT_HEADERS64 nt{};
    std::memcpy(&nt, image + dos.e_lfanew, sizeof(nt));
    Check(nt.Signature == IMAGE_NT_SIGNATURE && nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC,
          "the mapped file has a 64-bit PE header");
    const auto result = VerifySites({image, nt.OptionalHeader.SizeOfImage});
    Check(CheckRenderTrial({image, nt.OptionalHeader.SizeOfImage}), "the static host and stereo prerequisites agree");
    UnmapViewOfFile(image);
    CloseHandle(mapping);
    CloseHandle(file);
    Expect(result, SiteStatus::Verified, kSiteCount, "the supplied lab PE has all 44 original sites");
    std::puts("Verified 44 unique original sites, including 40 exact write ranges, in the read-only lab PE.");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 1 || argc == 2, "usage: stereo_sites_tests [lab copy of DS2.exe]");
    if (argc == 1) SyntheticImages();
    else ReadLabImage(argv[1]);
}
