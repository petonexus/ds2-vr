// Pixel decisions on the mapped interface, including unaligned rows and bright padding.
#include "render/hud_scan.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

#include "core/prompt.h"
#include "../../scene_choice_image.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "HUD scan: %s\n", why);
    std::exit(1);
}

void LongStrokes() {
    // Dense fades and a line crossing block boundaries. The padding can have
    // the opposite colour from the last pixel in the row.
    std::array<std::uint8_t, 16 + 4 * 272> bytes;
    for (unsigned width : {1u, 15u, 16u, 17u, 63u, 64u, 65u, 127u, 128u, 129u, 257u}) {
        for (unsigned start = 0; start <= 15; ++start) {
            auto* p = bytes.data() + start;
            std::fill(bytes.begin(), bytes.end(), 0);
            for (unsigned i = 0; i < width; ++i) p[4 * i + i % 4] = render::kTextThreshold + 1;
            Check(render::NextDim(p, 0, width) == width, "a bright line can end at the edge");
            for (unsigned end = 0; end < width; ++end) {
                p[4 * end + end % 4] = render::kTextThreshold;
                Check(render::NextDim(p, end / 3, width) == end, "a one-pixel gap ends a long rule");
                p[4 * end + end % 4] = render::kTextThreshold + 1;
            }
            for (unsigned end = 0; end < width; ++end) {
                std::fill(p, p + 4 * width, render::kTextThreshold);
                p[4 * end + end % 4] = render::kTextThreshold + 1;
                Check(render::NextLit(p, 0, width) == end, "one lit pixel in any channel ends the empty run");
            }
        }
    }
}

void LitGroups() {
    // Pixels straddle byte alignments. ORing adjacent dark channels can exceed the threshold.
    std::array<std::uint8_t, 80> bytes{};
    for (unsigned offset = 0; offset < 16; ++offset) {
        auto* row = bytes.data() + offset;
        for (unsigned i = 0; i < 64; ++i) row[i] = (i & 8) ? 24 : 7;
        Check(!render::LitMask16(row), "different dark colours do not form a bright pixel");
        for (unsigned i = 0; i < 64; ++i) {
            const auto old = row[i];
            row[i] = 25;
            Check(render::LitMask16(row) == (1u << (i / 4)), "each lit channel maps to its own pixel");
            row[i] = old;
        }
        for (unsigned i = 0; i < 16; ++i) row[4 * i + (i % 4)] = 255;
        Check(render::LitMask16(row) == 0xffffu, "all sixteen pixels count once");
    }
}

void FirstLit() {
    // Deliberately misaligned. A bright tail and bright padding cannot count toward the row.
    std::vector<std::uint8_t> storage(4 * 64 + 16, 255);
    for (std::uint32_t width = 1; width <= 48; ++width) {
        auto* row = storage.data() + width % 16;
        std::fill_n(row, 4 * width, std::uint8_t{24});
        std::fill_n(row + 4 * width, 4 * 12, std::uint8_t{255});
        Check(render::NextLit(row, 0, width) == width && render::NextLit(row, width + 1, width) == width,
              "the first lit pixel cannot be in padding even when the starting column is past the row");
        for (std::uint32_t at = 0; at < width; ++at) {
            auto& channel = row[4 * at + (at + width) % 4];
            channel = 25;
            Check(render::NextLit(row, 0, width) == at && render::NextLit(row, at, width) == at &&
                  render::NextLit(row, at + 1, width) == width, "each channel counts in a full block and its tail");
            channel = 24;
        }
    }
}

void Text() {
    std::vector<std::uint8_t> short_row(200, 255);
    Check(!render::HoldsText(short_row.data(), 50, 1, 199), "a row shorter than its pixels is not read");
    constexpr std::uint32_t width = 400, height = 60, pitch = width * 4 + 64;
    std::vector<std::uint8_t> pixels(pitch * height);
    const auto paint = [&](std::uint32_t count, std::uint8_t alpha) {
        for (std::uint32_t i = 0; i < count; ++i) pixels[(30 + i / 200) * pitch + (100 + i % 200) * 4 + 3] = alpha;
    };
    Check(!render::HoldsText(pixels.data(), width, height, pitch), "nothing where all is see-through");
    paint(20, 255);
    Check(!render::HoldsText(pixels.data(), width, height, pitch), "nor in a speck");
    paint(300, 12);
    Check(!render::HoldsText(pixels.data(), width, height, pitch), "nor in a haze too faint to read");
    paint(300, 200);
    Check(render::HoldsText(pixels.data(), width, height, pitch), "a line of letters is something");
    std::fill(pixels.begin(), pixels.end(), std::uint8_t{0});
    for (std::uint32_t i = 0; i < 300; ++i) pixels[(30 + i / 200) * pitch + (100 + i % 200) * 4] = 200;  // bright, alpha clear
    Check(render::HoldsText(pixels.data(), width, height, pitch), "a line drawn in the colour alone counts, as the game's interface does");
    Check(!render::HoldsText(nullptr, width, height, pitch), "and no picture is nothing");
}

constexpr std::uint32_t kBandWidth = 1966, kBandHeight = 368, kPitch = kBandWidth * 4 + 64;  // core::PromptRect(4096, 2304)

// The game's interface draws in the colour alone: three channels, the alpha left clear.
void Paint(std::vector<std::uint8_t>& pixels, std::uint32_t left, std::uint32_t top, std::uint32_t width, std::uint32_t height,
           std::uint8_t value) {
    for (std::uint32_t y = top; y < top + height; ++y) {
        for (std::uint32_t x = left; x < left + width; ++x) {
            for (int channel = 0; channel < 3; ++channel) pixels[y * kPitch + x * 4 + channel] = value;
        }
    }
}

// The prompt of run S025 (004) in that band: the button's icon 72 pixels across and down, the action's name 41
// pixels tall beside it, the line the game draws through both 958 pixels long, and one stray pixel under the icon.
std::vector<std::uint8_t> Prompt(bool line) {
    std::vector<std::uint8_t> pixels(kPitch * kBandHeight);
    Paint(pixels, 235, 269, 72, 72, 200);
    Paint(pixels, 319, 284, 126, 41, 200);
    Paint(pixels, 451, 284, 181, 41, 200);
    if (line) Paint(pixels, 126, 302, 958, 7, 120);
    pixels[342 * kPitch + 275 * 4] = 25;
    return pixels;
}

void Detached() {
    using Image = fixture::SceneChoiceImage;
    for (auto [w, h] : {std::pair{1280u, 720u}, {1600u, 900u}, {1920u, 1080u}, {2049u, 1153u}, {2560u, 1440u}, {3440u, 1440u}, {4096u, 2304u}}) {
        const auto strip = core::PromptRect(w, h);
        const unsigned pitch = w * 4 + 61;
        std::vector<std::uint8_t> rows(pitch * strip.height, 255);
        Image image(w, h);
        const auto detect = [&] {
            for (unsigned i = 0; i < strip.height; ++i) {
                auto first = reinterpret_cast<const std::uint8_t*>(image.pixels.data() + (strip.top + i) * w);
                std::copy_n(first, w * 4, rows.data() + pitch * i);
            }
            const auto narrow = render::ScanChoice(rows.data() + 4 * strip.left, strip.width, pitch, strip, w);
            const auto full = render::ScanChoice(rows.data(), w, pitch, strip, w);
            Check(narrow.button == full.button && !narrow.detached, "the same button test applies before extending the sample");
            return full.detached;
        };
        const auto box = [&] { return render::PromptBox(rows.data() + 4 * strip.left, strip.width, strip.height, pitch); };
        const auto x = image.x, y = image.y, u = image.unit;
        image.Pad();
        Check(!detect(), "a lone button has no answers beside it");
        const auto middle = box();
        Check(middle.width && middle.left && middle.left + middle.width < strip.width, "the button reaches neither edge of the crop");
        image.Four();
        const bool separated = detect();
        Check(box() == middle, "the usual crop cannot tell a four-way choice from a lone D-pad");
        Check(separated, "an isolated central button has readable labels beyond both edges of the strip");
        image.Label(x, y - 6 * u, Image::kUp);
        image.Label(x, y + 6 * u, Image::kDown);
        Check(detect(), "closer labels above and below the D-pad also fall inside the strip");
        // A cross can be one pixel wider than half the middle rows. Cropping away the top and bottom answers
        // must not make its horizontal arm look like a divider.
        const auto middle_rows = strip.height - 2 * (strip.height / 4), arm = middle_rows / 2 + 1;
        image.Fill(x - arm / 2, y - u / 2, arm, u, Image::kWhite);
        Check(detect(), "the horizontal arm of a four-way button survives the second pass");
        image.Fill(0, y, w, 1, 0x000000ab);
        for (auto& p : image.pixels) p &= 0x00ffffff;
        Check(detect(), "a thin rule and zero alpha preserve the choices in the colour channels");
        image = Image(w, h);
        image.Pad();
        image.Label(w / 4, y, Image::kLeft);
        Check(!detect(), "a single notice on the left cannot change a scene");
        image.Label(w * 68 / 100, y, Image::kRight);
        Check(detect(), "one label can still lie within the strip while the other one is outside");
        image = Image(w, h);
        image.Pad();
        image.Label(w * 41 / 100, y, Image::kLeft);
        image.Label(w * 65 / 100, y, Image::kRight);
        Check(!detect(), "a complete row of three items needs no change");
        image = Image(w, h);
        image.Label(w / 4, y, Image::kLeft);
        image.Label(w * 89 / 100, y, Image::kRight);
        Check(!detect(), "two groups of credits alone are not a choice");
        image.Label(x, y, Image::kWhite);
        Check(!detect(), "a credit in the middle is not a button");
        image.Label(x, y - 6 * u, Image::kUp);
        image.Label(x, y + 6 * u, Image::kDown);
        Check(!detect(), "several consecutive credit lines do not make a central button");
        image = Image(w, h);
        image.Fill(x - 2 * u, y - 7 * u, 4 * u, 14 * u, Image::kWhite);
        image.Label(w / 4, y, Image::kLeft);
        image.Label(w * 89 / 100, y, Image::kRight);
        Check(!detect(), "a tall central bar cannot be trimmed into a button");
        image = Image(w, h);
        image.Pad();
        image.Label(w / 4, y - 6 * u, Image::kLeft);
        image.Label(w * 89 / 100, y, Image::kRight);
        Check(!detect(), "a different row on the left is not a label of this button");
        image = Image(w, h);
        image.Fill(x + 3 * u, y, 2 * u, 2 * u, Image::kWhite);
        image.Label(x + 12 * u, y, Image::kWhite);
        image.Fill(0, y, w, 1, Image::kWhite);
        Check(!detect(), "the action name, its button and rule need the regular prompt layer");
        Check(!render::ScanChoice(nullptr, w, pitch, strip, w).button && !render::ScanChoice(rows.data(), w, w * 4 - 1, strip, w).button &&
              !render::ScanChoice(rows.data(), w, pitch, {w, 0, 1, strip.height}, w).button &&
              !render::ScanChoice(rows.data(), w, pitch, {1, 0, w - 1, 0}, w).button &&
              !render::ScanChoice(rows.data(), strip.width - 1, pitch, strip, w).button, "invalid views never read the rows");
    }
}

void Box() {
    const auto with_line = Prompt(true), without = Prompt(false);
    const core::PixelRect measured{229, 263, 409, 86};  // 397 by 74 pixels of it, and a twelfth of its height on every side
    Check(render::PromptBox(with_line.data(), kBandWidth, kBandHeight, kPitch) == measured,
          "it is the box of the prompt the game drew, with its margin");
    Check(render::PromptBox(without.data(), kBandWidth, kBandHeight, kPitch) == measured,
          "and the line the game draws through it does not make it wider");
    auto noisy = with_line;
    noisy[0] = 25;  // enough to count as lit, but nowhere near the text
    noisy[(kBandHeight - 1) * kPitch + (kBandWidth - 1) * 4 + 3] = 255;
    Check(render::PromptBox(noisy.data(), kBandWidth, kBandHeight, kPitch) == measured,
          "isolated corner pixels do not shrink the letters, and the pixel two rows below the icon stays");
    auto thin = with_line;
    Paint(thin, 700, 280, 1, 41, 200);
    Check(render::PromptBox(thin.data(), kBandWidth, kBandHeight, kPitch) == core::PixelRect{229, 263, 478, 86},
          "a one-pixel-wide vertical stroke stays in the box");
    std::vector<std::uint8_t> scattered(kPitch * kBandHeight);
    for (unsigned i = 0; i < 48; ++i) scattered[i * 4 * kPitch + i * 4 * 4] = 25;
    bool holds = false;
    Check(render::PromptBox(scattered.data(), kBandWidth, kBandHeight, kPitch, &holds) == core::PixelRect{} && holds,
          "unrelated dots count in the raw text verdict only");

    auto padded = with_line;  // lit bytes between the rows are not part of the picture
    for (std::uint32_t y = 0; y < kBandHeight; ++y) {
        for (std::uint32_t i = kBandWidth * 4; i < kPitch; ++i) padded[y * kPitch + i] = 255;
    }
    Check(render::PromptBox(padded.data(), kBandWidth, kBandHeight, kPitch) == measured, "the row pitch is the picture's, not its width");

    const std::vector<std::uint8_t> empty(kPitch * kBandHeight);
    Check(render::PromptBox(empty.data(), kBandWidth, kBandHeight, kPitch) == core::PixelRect{}, "an empty band has no box");
    auto line_only = empty;
    Paint(line_only, 126, 302, 958, 7, 120);
    Check(render::HoldsText(line_only.data(), kBandWidth, kBandHeight, kPitch) &&
              render::PromptBox(line_only.data(), kBandWidth, kBandHeight, kPitch) == core::PixelRect{},
          "a line alone is nothing to show, though it is something the game drew");

    // What is lit is what render::HoldsText reads: any of the four channels above 24, in the colour or in the alpha.
    auto speck = empty;
    for (unsigned x = 100; x < 147; ++x) speck[100 * kPitch + x * 4 + 3] = 25;
    Check(!render::HoldsText(speck.data(), kBandWidth, kBandHeight, kPitch) &&
              render::PromptBox(speck.data(), kBandWidth, kBandHeight, kPitch) == core::PixelRect{},
          "a speck below the text threshold makes no box");
    speck[100 * kPitch + 147 * 4 + 3] = 25;
    Check(render::PromptBox(speck.data(), kBandWidth, kBandHeight, kPitch) == core::PixelRect{100, 100, 48, 1},
          "48 pixels lit by alpha alone are visible");
    speck[100 * kPitch + 147 * 4 + 3] = 24;
    Check(render::PromptBox(speck.data(), kBandWidth, kBandHeight, kPitch) == core::PixelRect{}, "and one too faint to see is not");
    Check(render::HoldsText(with_line.data(), kBandWidth, kBandHeight, kPitch) &&
              render::PromptBox(with_line.data(), kBandWidth, kBandHeight, kPitch) == measured,
          "a prompt is text, and its box holds it");

    // The margin: a twelfth of the height of what is lit, on every side, and never beyond the band.
    auto corner = empty;
    Paint(corner, 0, 0, 24, 24, 200);
    Check(render::PromptBox(corner.data(), kBandWidth, kBandHeight, kPitch) == core::PixelRect{0, 0, 26, 26},
          "a prompt in the corner of the band keeps its box inside it");
    auto far = empty;
    Paint(far, 1940, 340, 26, 28, 200);
    Check(render::PromptBox(far.data(), kBandWidth, kBandHeight, kPitch) == core::PixelRect{1938, 338, 28, 30},
          "at the other corner as well");

    Check(render::PromptBox(nullptr, kBandWidth, kBandHeight, kPitch) == core::PixelRect{} &&
              render::PromptBox(empty.data(), 0, 0, 0) == core::PixelRect{},
          "no picture is no box");
}

void LowerPrompt() {
    // Flat frame 1175.200 in S101. Usar Veiculo occupied y=509..521 in a 576-high frame.
    // Its rule ran across the X and the letters at y=515. Keep the existing two disjoint copies.
    for (const auto [w, h] : {std::pair{1376u, 576u}, {3440u, 1440u}, {3072u, 1728u}}) {
        const auto speech = core::SubtitleRect(w, h), band = core::PromptRect(w, h);
        Check(509 * h / 576 >= band.top + band.height && 521 * h / 576 < speech.top + speech.height,
              "the lower action is outside the ordinary prompt crop");
        const auto pitch = 4 * speech.width + 32;
        std::vector<std::uint8_t> pixels(pitch * speech.height);
        const auto box = [&] { return render::LowerPromptBox(pixels.data(), speech.width, speech.height, pitch); };
        const auto x = [&](unsigned u) { return w / 2 + u * h / 576 - 25 * h / 576 - speech.left; };
        const auto y = [&](unsigned v) { return v * h / 576 - speech.top; };
        const auto ink = [&](unsigned left, unsigned right, unsigned top, unsigned bottom) {
            for (auto row = y(top); row < y(bottom); ++row)
                for (auto col = x(left); col < x(right); ++col) pixels[row * pitch + 4 * col] = 104;
        };
        Check(!box().width, "blank speech never offers an action");
        ink(0, 218, 514, 516);
        Check(!box().width, "a rule alone is not an offer");
        ink(30, 43, 509, 522);  // icon
        for (unsigned i = 54; i < 126; i += 7) ink(i, i + 4, 511, 520);
        const auto found = box();
        Check(found.width && found.left <= x(30) && found.left + found.width >= x(128) &&
              found.top <= y(509) && found.top + found.height >= y(522) && found.left > x(0),
              "recover the low action with its icon and text but without the long rule's ends");
        for (unsigned i = 4; i < 140; i += 8) ink(i, i + 5, 537, 545);
        Check(!box().width, "another line of dialogue retains the whole subtitle panel");
        std::fill(pixels.begin(), pixels.end(), std::uint8_t{});
        for (unsigned i = 54; i < 126; i += 7) ink(i, i + 4, 511, 520);
        Check(!box().width, "centred letters without the rule remain subtitles");
        ink(0, 218, 514, 516);
        Check(!box().width, "a label and rule with no button are not an action");
        for (unsigned i = 30; i < 53; i += 7) ink(i, i + 4, 509, 522);
        Check(!box().width, "a single run of letters crossing the rule has no separated button");
        std::fill(pixels.begin(), pixels.end(), std::uint8_t{});
        ink(30, 43, 509, 522);
        for (unsigned i = 54; i < 126; i += 7) ink(i, i + 4, 511, 520);
        ink(0, 218, 512, 519);
        Check(!box().width, "a thick bar across a label is not a thin interaction rule");
        Check(!render::LowerPromptBox(pixels.data(), speech.width, speech.height, speech.width * 4 - 1).width,
              "a short row cannot be scanned");
    }
}

void ObjectiveArea() {
    constexpr std::uint32_t width = 32, height = 16, pitch = width * 4 + 8;
    std::array<std::uint8_t, pitch * height> pixels{};
    const auto visible = [&] { return render::WristObjectiveAreaVisible(pixels.data(), width, height, pitch); };
    Check(!visible(), "a clear upper left never opens a HUD image");
    // A one-pixel shift of thin lettering used to move all the strokes off the sampling grid.
    for (unsigned parity = 0; parity < 2; ++parity) {
        pixels.fill(0);
        for (unsigned i = 0; i < 96; ++i) {
            auto* p = pixels.data() + (2 * (i / 16) + parity) * pitch + 4 * (2 * (i % 16) + parity);
            p[0] = p[1] = 96;
            p[2] = 160;
        }
        Check(visible(), "the same small lettering is visible at either pixel alignment");
    }
    pixels.fill(0);
    for (unsigned i = 0; i < 16; ++i) {
        auto* row = pixels.data() + i * pitch;
        for (unsigned x = 0; x < width; ++x) {
            auto* p = row + 4 * x;
            p[0] = p[1] = p[2] = 159;
            p[3] = 255;
        }
        for (unsigned j = width * 4; j < pitch; ++j) row[j] = 255;
    }
    Check(!visible(), "opaque alpha and row padding do not count toward the colour threshold");
    // Read a misaligned image with one narrow tail per row, ignoring bright padding.
    std::array<std::uint8_t, 1 + 6 * pitch> tail{};
    for (unsigned i = 0; i < 96; ++i) {
        auto* p = tail.data() + 1 + (i / 19) * pitch + 4 * (i % 19);
        p[0] = 160;
        p[1] = p[2] = 96;
        Check(render::WristObjectiveAreaVisible(tail.data() + 1, 19, 6, pitch) == (i == 95),
              "the last partial row counts exactly once at the threshold");
    }
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            auto* pixel = pixels.data() + y * pitch + x * 4;
            pixel[0] = 42;
            pixel[1] = 110;
            pixel[2] = 180;
            pixel[3] = 255;
        }
    }
    Check(!visible(), "the colour animation alone does not open the objective area");
    for (unsigned y = 4; y < 12; ++y) {
        for (unsigned x = 5; x < 24; ++x) {
            auto* pixel = pixels.data() + y * pitch + x * 4;
            pixel[0] = 188;
            pixel[1] = 222;
            pixel[2] = 221;
            pixel[3] = 0;
        }
    }
    Check(visible(), "native lettering can be readable even when its alpha is clear");
    Check(!render::WristObjectiveAreaVisible(pixels.data(), width, height, width * 4 - 1), "invalid row pitch is rejected");
}

}  // namespace

int main() {
    LitGroups();
    LongStrokes();
    FirstLit();
    Text();
    LowerPrompt();
    Detached();
    Box();
    ObjectiveArea();
    return 0;
}
