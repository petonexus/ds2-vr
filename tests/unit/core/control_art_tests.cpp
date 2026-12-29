// Our pictures of the controls: each is there, stays inside its square, reads on snow and at night, and is taken for no other one at
// the size it has in the headset. With a folder as argument it also writes them there, for the page that shows them.
#include "core/control_art.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace {

using core::ControlArt;

constexpr int kSize = 64, kShown = 35, kCount = static_cast<int>(ControlArt::Count);

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "control art: %s\n", why.c_str());
    std::exit(1);
}

struct Picture {
    std::vector<std::uint8_t> bytes;
    int size;
    float At(int x, int y, int channel) const { return bytes[(static_cast<std::size_t>(y) * size + x) * 4 + channel]; }
    float Alpha(int x, int y) const { return At(x, y, 3) / 255; }
};

// The colours over a flat ground, at the size it is shown: between four pixels, as the card reads it.
std::vector<float> Shown(const Picture& it, float ground) {
    std::vector<float> out;
    for (int row = 0; row < kShown; ++row) {
        for (int column = 0; column < kShown; ++column) {
            const auto place = [](int i) { return std::clamp((i + .5f) * kSize / kShown - .5f, 0.f, kSize - 1.001f); };
            const float x = place(column), y = place(row);
            const int left = static_cast<int>(x), top = static_cast<int>(y);
            for (const int channel : {0, 1, 2}) {
                float sum = 0;
                for (const int dx : {0, 1}) for (const int dy : {0, 1}) {
                    const float part = (dx ? x - left : 1 - x + left) * (dy ? y - top : 1 - y + top);
                    const float own = it.At(left + dx, top + dy, channel);
                    const float cover = it.Alpha(left + dx, top + dy);
                    sum += part * (own * cover + ground * (1 - cover));
                }
                out.push_back(sum);
            }
        }
    }
    return out;
}

float Difference(const std::vector<float>& a, const std::vector<float>& b) {
    float sum = 0;
    for (std::size_t i = 0; i < a.size(); ++i) sum += std::abs(a[i] - b[i]);
    return sum / a.size();
}

}  // namespace

int main(int count, char** arguments) {
    std::vector<Picture> all;
    for (const bool hold : {false, true}) {
        for (int i = 0; i < kCount; ++i) {
            const auto art = static_cast<ControlArt>(i);
            const auto name = std::to_string(i) + (hold ? " held" : "");
            all.push_back({core::DrawControl(art, hold, kSize), kSize});
            const auto& it = all.back();
            Check(it.bytes.size() == kSize * kSize * 4u && !core::ControlText(art).empty(), name + " is drawn");
            Check(it.Alpha(0, 0) == 0 && it.Alpha(kSize - 1, 0) == 0 && it.At(0, 0, 0) < 30, name + ": its upper corners are clear, and not bright");
            float bright = 0, dark = 0;
            for (int y = 0; y < kSize; ++y) for (int x = 0; x < kSize; ++x)
                (it.At(x, y, 0) > 200 ? bright : dark) += it.Alpha(x, y);
            Check(bright > kSize * kSize * .12f && dark > kSize * kSize * .06f, name + " has light parts and dark ones");
            for (const float ground : {10.f, 225.f}) {
                const std::vector<float> empty(kShown * kShown * 3, ground);
                Check(Difference(Shown(it, ground), empty) > 22, name + " stands out from the night and from snow");
            }
            if (count > 1) {
                std::ofstream file(std::string(arguments[1]) + "/" + std::to_string(i) + (hold ? "h" : "t") + ".rgba", std::ios::binary);
                file.write(reinterpret_cast<const char*>(it.bytes.data()), static_cast<std::streamsize>(it.bytes.size()));
            }
        }
    }
    // Looked at in this size, two arrows 1.8 apart were easily mistaken, and at 2.5 they no longer were.
    for (std::size_t a = 0; a < all.size(); ++a) for (std::size_t b = a + 1; b < all.size(); ++b) {
        const float apart = Difference(Shown(all[a], 60), Shown(all[b], 60));
        Check(apart > 2.2f, std::to_string(a) + " and " + std::to_string(b) + " are told apart at the size they are shown: " + std::to_string(apart));
    }
    Check(core::ControlText(ControlArt::Count).empty(), "there is no picture past the last");
    Check(core::DrawControl(ControlArt::XHand, true, kSize) != core::DrawArt(core::ControlText(ControlArt::XHand), true, kSize),
          "the held X has a text of its own, with the hand as large as in the other");
    const auto large = core::DrawControl(ControlArt::A, false, 192);
    Check(large.size() == 192 * 192 * 4u && large[(96 * 192 + 20) * 4] > 200, "the same text is drawn at any size");
    return 0;
}
