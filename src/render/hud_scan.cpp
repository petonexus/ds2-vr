#include "render/hud_scan.h"

#include <algorithm>
#include <bit>
#include <emmintrin.h>

namespace render {
using core::PixelRect;

namespace {

bool LitPixel(const std::uint8_t* p) {
    return p[0] > kTextThreshold || p[1] > kTextThreshold || p[2] > kTextThreshold || p[3] > kTextThreshold;
}

// Only single-pixel runs need this check. A thin stroke or a dot two pixels from an icon has a neighbour.
bool HasNeighbour(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t pitch,
                  std::uint32_t x, std::uint32_t y) {
    const auto left = x - std::min(x, 2u), right = x + std::min(width - x, 3u);
    const auto top = y - std::min(y, 2u), bottom = y + std::min(height - y, 3u);
    for (auto row = top; row < bottom; ++row) {
        const auto* line = pixels + static_cast<std::size_t>(row) * pitch;
        for (auto col = left; col < right; ++col)
            if ((row != y || col != x) && LitPixel(line + 4 * col)) return true;
    }
    return false;
}

// The button occupies about a square and has a gap before the lettering. Ignore the thin rule and its edges.
bool SeparateButton(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t pitch,
                    std::uint32_t row, PixelRect box) {
    const auto lit = [&](std::uint32_t x, std::uint32_t y) {
        return LitPixel(pixels + static_cast<std::size_t>(y) * pitch + 4 * x);
    };
    const auto tail = width / 2 + width / 5;
    auto top = row, end = row + 1;
    while (top && lit(tail, top - 1)) --top;
    while (end < height && lit(tail, end)) ++end;
    if (end - top > height / 24) return false;
    const auto edge = std::max(1u, height / 64);
    const auto ink = [&](std::uint32_t x) {
        for (auto y = box.top; y < box.top + box.height; ++y)
            if ((y + edge < top || y >= end + edge) && lit(x, y)) return true;
        return false;
    };
    const auto right = box.left + box.width;
    auto first = box.left;
    while (first < right && !ink(first)) ++first;
    auto last = first;
    while (last < right && ink(last)) ++last;
    auto text = last;
    while (text < right && !ink(text)) ++text;
    return text < right && first >= width / 2 - width / 32 && first <= width / 2 + width / 32 &&
           last - first >= std::max(height / 16, box.height / 2) && last - first <= box.height * 3 / 2 &&
           text - last >= box.height / 5 && text - last <= box.height;
}

// Most prompt and subtitle reads contain no overlay. Test a full 256-byte
// span for any lit channel before computing a separate mask per pixel.
bool Dark64(const std::uint8_t* pixels) {
    const auto* p = reinterpret_cast<const __m128i*>(pixels);
    auto a = _mm_loadu_si128(p), b = _mm_loadu_si128(p + 1);
    auto c = _mm_loadu_si128(p + 2), d = _mm_loadu_si128(p + 3);
    for (unsigned i = 4; i < 16; i += 4) {
        a = _mm_max_epu8(a, _mm_loadu_si128(p + i));
        b = _mm_max_epu8(b, _mm_loadu_si128(p + i + 1));
        c = _mm_max_epu8(c, _mm_loadu_si128(p + i + 2));
        d = _mm_max_epu8(d, _mm_loadu_si128(p + i + 3));
    }
    const auto peak = _mm_max_epu8(_mm_max_epu8(a, b), _mm_max_epu8(c, d));
    const auto held = _mm_min_epu8(peak, _mm_set1_epi8(kTextThreshold));
    return _mm_movemask_epi8(_mm_cmpeq_epi8(held, peak)) == 0xffff;
}
}  // namespace

// Four unsigned channels per pixel. SSE2 is part of x64. Subtract with saturation
// so a pixel is dark exactly when its four bytes became zero.
unsigned LitMask16(const std::uint8_t* pixels) {
    const auto threshold = _mm_set1_epi8(kTextThreshold);
    const auto* p = reinterpret_cast<const __m128i*>(pixels);
    const auto a = _mm_loadu_si128(p), b = _mm_loadu_si128(p + 1), c = _mm_loadu_si128(p + 2), d = _mm_loadu_si128(p + 3);
    const auto peak = _mm_max_epu8(_mm_max_epu8(a, b), _mm_max_epu8(c, d));
    if (_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_min_epu8(peak, threshold), peak)) == 0xffff) return 0;
    const auto dark = [threshold](__m128i four) {
        return _mm_cmpeq_epi32(_mm_subs_epu8(four, threshold), _mm_setzero_si128());
    };
    const auto first = _mm_packs_epi32(dark(a), dark(b));
    const auto last = _mm_packs_epi32(dark(c), dark(d));
    return static_cast<unsigned>(_mm_movemask_epi8(_mm_packs_epi16(first, last))) ^ 0xffffu;
}

std::uint32_t NextDim(const std::uint8_t* row, std::uint32_t x, std::uint32_t width) {
    if (x >= width) return width;
    // Most letter strokes are short. Test their first few pixels as scalars.
    const auto run = std::min(16u, width - x);
    for (unsigned i = 0; i < run; ++i, ++x) if (!LitPixel(row + 4 * x)) return x;
    while (width - x >= 16) {
        const auto mask = LitMask16(row + 4 * x);
        if (mask != 0xffff) return x + std::countr_one(mask);
        x += 16;
    }
    while (x < width && LitPixel(row + 4 * x)) ++x;
    return x;
}

std::uint32_t NextLit(const std::uint8_t* row, std::uint32_t x, std::uint32_t width) {
    if (x >= width) return width;
    if (!x) while (width - x >= 64 && Dark64(row + 4 * x)) x += 64;
    while (width - x >= 16) {
        if (const auto mask = LitMask16(row + 4 * x)) return x + std::countr_zero(mask);
        x += 16;
    }
    while (x < width && !LitPixel(row + 4 * x)) ++x;
    return x;
}

bool HoldsText(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t row_pitch) {
    if (!width || width > row_pitch / 4) return false;
    std::uint32_t seen = 0;
    for (std::uint32_t row = 0; pixels && row < height; ++row) {
        const auto* line = pixels + static_cast<std::size_t>(row) * row_pitch;
        std::uint32_t x = 0;
        while (width - x >= 64 && Dark64(line + 4 * x)) x += 64;
        for (; width - x >= 16; x += 16) {
            if (const auto mask = LitMask16(line + 4 * x)) {
                seen += std::popcount(mask);
                if (seen >= kTextPixels) return true;
            }
        }
        for (; x < width; ++x)
            if (LitPixel(line + 4 * x) && ++seen >= kTextPixels) return true;
    }
    return false;
}

static PixelRect PromptBoxWithLimit(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t row_pitch,
                                    std::uint32_t longest, bool* holds_text) {
    if (holds_text) *holds_text = false;
    if (!pixels || !width || width > row_pitch / 4) return {};
    std::uint32_t left = width, top = height, right = 0, bottom = 0;
    std::uint32_t seen = 0, kept_pixels = 0;
    for (std::uint32_t row = 0; row < height; ++row) {
        const auto* line = pixels + static_cast<std::size_t>(row) * row_pitch;
        bool kept = false;
        std::uint32_t start = width;
        auto edge = [&](std::uint32_t column) {
            if (start == width) {
                start = column;
                return;
            }
            const auto run = column - start;
            seen += run;
            if (run <= longest && (run > 1 || HasNeighbour(pixels, width, height, row_pitch, start, row))) {
                kept_pixels += run;
                left = std::min(left, start);
                right = std::max(right, column);
                kept = true;
            }
            start = width;
        };
        // One bit per boundary, including a transition from the previous block.
        // Preserve long runs across block boundaries so a horizontal rule
        // never turns into multiple short strokes.
        unsigned prior = 0;
        std::uint32_t x = 0;
        while (width - x >= 64 && Dark64(line + 4 * x)) x += 64;
        for (; width - x >= 16; x += 16) {
            const unsigned mask = LitMask16(line + 4 * x);
            auto changes = (mask ^ ((mask << 1) | prior)) & 0xffffu;
            prior = mask >> 15;
            while (changes) {
                edge(x + std::countr_zero(changes));
                changes &= changes - 1;
            }
        }
        for (; x < width; ++x) {
            const unsigned bit = LitPixel(line + 4 * x);
            if (bit != prior) edge(x);
            prior = bit;
        }
        if (prior) edge(width);
        if (kept) {
            top = std::min(top, row);
            bottom = row + 1;
        }
    }
    if (holds_text) *holds_text = seen >= kTextPixels;
    if (kept_pixels < kTextPixels) return {};
    const std::uint32_t margin = (bottom - top) / 12;
    const std::uint32_t first = left > margin ? left - margin : 0, last = std::min(width, right + margin);
    const std::uint32_t upper = top > margin ? top - margin : 0, lower = std::min(height, bottom + margin);
    return {first, upper, last - first, lower - upper};
}

PixelRect PromptBox(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t row_pitch,
                    bool* holds_text) {
    // A longer stroke is the line through the prompt, not a letter.
    return PromptBoxWithLimit(pixels, width, height, row_pitch, height / 2, holds_text);
}

ChoiceMarks ScanChoice(const std::uint8_t* rows, std::uint32_t columns, std::uint32_t row_pitch,
                       const PixelRect& strip, std::uint32_t width) {
    const auto height = strip.height;
    const bool full = columns == width;
    if (!rows || (!full && columns != strip.width) || columns > row_pitch / 4 || height < 48 || height > width / 3 ||
        !strip.width || strip.left > width || strip.width > width - strip.left) return {};
    // Search one band-height around the screen centre. A regular prompt runs from its icon into a name.
    // Here we need an isolated, roughly square button with space on both sides.
    const auto first = (width - height) / 2, last = first + height;
    if (first < strip.left || last > strip.left + strip.width) return {};
    const auto scan = [&](std::uint32_t x, std::uint32_t n) { return PromptBox(rows + 4 * x, n, height, row_pitch); };
    const auto column = full ? first : first - strip.left;
    auto icon = scan(column, height);
    if (icon.height > height * 3 / 4) {
        // Top and bottom answers can also land in the band. Only accept a button separated from them by clear rows.
        const auto skip = height / 4, middle = height - 2 * skip;
        // Cropping out the other answers does not make the button smaller. Keep the original threshold for a horizontal rule.
        icon = PromptBoxWithLimit(rows + std::size_t{skip} * row_pitch + 4 * column, height, middle, row_pitch, height / 2, nullptr);
        if (!icon.top || icon.top + icon.height >= middle) return {};
        icon.top += skip;
    }
    const auto centre = icon.left + icon.width / 2;
    if (icon.height < height / 8 || icon.height > height * 3 / 4 ||
        icon.width * 3 < 2 * icon.height || 2 * icon.width > 3 * icon.height ||
        centre < height / 2 - height / 10 || centre > height / 2 + height / 10) return {};
    if (!full) return {true};
    // Both labels must span the button's row. Ignore credits, a single nearby action, unrelated notices and
    // horizontal rules. One whole label must lie beyond the crop. A complete row is already legible in stereo.
    const auto row = icon.top + icon.height / 2;
    const auto aligned = [row, height](PixelRect words) {
        return words.width >= height / 6 && words.height >= height / 18 && words.height <= height / 2 &&
               words.top <= row + height / 24 && row <= words.top + words.height + height / 24;
    };
    const auto left = scan(0, first);
    if (!aligned(left)) return {true};
    const auto right = scan(last, width - last);
    return {true, aligned(right) && (left.left + left.width <= strip.left || last + right.left >= strip.left + strip.width)};
}

PixelRect LowerPromptBox(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t row_pitch) {
    if (!pixels || height < 32 || width < 64 || width > row_pitch / 4) return {};
    // At 19:35.2 the X and the text straddle a horizontal rule at 89.4% of the frame, near the middle
    // of the 81–99% band. First sample a narrow strip. A line of dialogue alone needs no second scan.
    const auto middle = width / 2;
    for (auto row = height / 2 - height / 12; row <= height / 2 + height / 12; ++row) {
        const auto* line = pixels + static_cast<std::size_t>(row) * row_pitch;
        if (!LitPixel(line + 4 * middle) || !LitPixel(line + 4 * (middle + width / 5))) continue;
        auto first = middle;
        while (first && LitPixel(line + 4 * (first - 1))) --first;
        const auto last = NextDim(line, middle, width);
        if (last - first < width / 4) continue;
        const auto box = PromptBox(pixels, width, height, row_pitch);
        if (box.width < height / 2 || box.width / 2 > height || box.height < height / 16 || box.height > height / 4 ||
            box.left < middle - width / 12 || box.left > middle + width / 12 ||
            first >= box.left || last <= box.left + box.width || row < box.top + box.height / 4 ||
            row >= box.top + box.height - box.height / 4) return {};
        return SeparateButton(pixels, width, height, row_pitch, row, box) ? box : PixelRect{};
    }
    return {};
}

bool WristObjectiveAreaVisible(const std::uint8_t* pixels, std::uint32_t width, std::uint32_t height, std::uint32_t row_pitch) {
    if (!pixels || !width || width > row_pitch / 4) return false;
    // The original 24 marks at quarter sampling represent 96 actual pixels. Read every stroke, regardless of alignment.
    // A mark needs three channels of at least 96, one of at least 160. Alpha never counts, even when it is opaque.
    constexpr unsigned kFloor = 96, kBright = 160, kMarks = 96;
    const auto zero = _mm_setzero_si128();
    const auto floor = _mm_set1_epi32(kFloor * 0x010101);
    const auto limit = _mm_set1_epi32(static_cast<int>(0xff000000u | ((kBright - 1) * 0x010101u)));
    const auto matches = [=](__m128i four) {
        const auto dull = _mm_cmpeq_epi32(_mm_subs_epu8(four, limit), zero);
        const auto enough = _mm_cmpeq_epi32(_mm_subs_epu8(floor, four), zero);
        return _mm_andnot_si128(dull, enough);
    };
    unsigned marks = 0;
    for (std::size_t y = 0; y < height; ++y) {
        const auto* row = pixels + y * row_pitch;
        std::uint32_t x = 0;
        for (; width - x >= 16; x += 16) {
            const auto* p = reinterpret_cast<const __m128i*>(row + 4 * x);
            const auto a = _mm_loadu_si128(p), b = _mm_loadu_si128(p + 1);
            const auto c = _mm_loadu_si128(p + 2), d = _mm_loadu_si128(p + 3);
            const auto peak = _mm_max_epu8(_mm_max_epu8(a, b), _mm_max_epu8(c, d));
            if (!_mm_movemask_epi8(matches(peak))) continue;
            const auto lo = _mm_packs_epi32(matches(a), matches(b));
            const auto hi = _mm_packs_epi32(matches(c), matches(d));
            marks += std::popcount(static_cast<unsigned>(_mm_movemask_epi8(_mm_packs_epi16(lo, hi))));
            if (marks >= kMarks) return true;
        }
        for (; x < width; ++x) {
            const auto* pixel = row + 4 * x;
            const auto [low, high] = std::minmax({pixel[0], pixel[1], pixel[2]});
            if (low >= kFloor && high >= kBright && ++marks >= kMarks) return true;
        }
    }
    return false;
}

}  // namespace render
