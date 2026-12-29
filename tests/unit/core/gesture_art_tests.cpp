// The drawings that stand beside a check: each is there, stays inside its square, shows a hand or a way in amber and is taken for no
// other one. With a folder as argument it also writes them and the controls there, for the page of a test.
#include "core/gesture_art.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "core/art_shapes.h"
#include "core/control_art.h"

namespace {

constexpr int kSize = 110;

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "gesture art: %s\n", why.c_str());
    std::exit(1);
}

void Write(const std::string& folder, std::string_view name, std::string_view text) {
    const auto bytes = core::DrawArt(text, false, 2 * kSize);
    std::ofstream(folder + "/" + std::string(name) + ".rgba", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void Shapes() {
    using Kind = core::ArtShape::Kind;
    using Ink = core::ArtShape::Ink;
    const auto one = core::ReadArt("w disc 20 48 10; y line 4 0:0 96:48; d box 10 20 30 40 5", .5f);
    Check(one.size() == 3 && one[0].kind == Kind::Disc && one[0].ink == Ink::White && one[0].at[0] == core::ArtPoint{34, 48} && one[0].size == 5, "a disc, half as large about the middle");
    Check(one[1].kind == Kind::Line && one[1].thick == 2 && one[1].at.size() == 2 && one[1].at[1] == core::ArtPoint{72, 48}, "a line");
    Check(one[2].at[0] == core::ArtPoint{29, 34} && one[2].at[1] == core::ArtPoint{39, 44}, "and the corners of a box");
    const auto plain = core::ReadArt("use trigger 1 0 0"), turned = core::ReadArt("flip trigger 1 0 0");
    Check(!plain.empty() && plain.size() == turned.size() && std::abs(plain[0].at[0].x + turned[0].at[0].x - 96) < .001f, "a text used by another, and mirrored");
    const auto over = core::ReadArt("over trigger 1 0 0");
    Check(over.size() == 2 * plain.size() && over[0].wider > 0 && over[0].ink == Ink::Dark && over.back().wider == 0, "over another it has a gap around it, drawn first");
    const auto arc = core::ReadArt("w arc 48 48 20 4 -80 -10"), letter = core::ReadArt("say B 1 48 48 6");
    Check(arc[0].from == -80 && arc[0].to == -10 && letter.size() == 6 && letter.back().thick == 6, "an arc, and a letter with the thickness it was given");
    Check(core::ReadArt("w star 1 2 3; use nobody 1 0 0; say ? 1 0 0 1; w disc 1; w poly 1 2:3; use trigger 1; ;; w").empty(), "what is not known or not whole is left out");
}

}  // namespace

int main(int count, char** arguments) {
    Shapes();
    std::vector<std::vector<std::uint8_t>> all;
    for (const auto& gesture : core::Gestures()) {
        const std::string name(gesture.name);
        Check(core::ArtNamed(gesture.name) == gesture.text && core::ControlNamed(gesture.name) == core::ControlArt::None, name + " has a name of its own");
        for (auto rest = gesture.text; !rest.empty(); rest = rest.substr(std::min(rest.find(';'), rest.size() - 1) + 1))
            Check(!core::ReadArt(rest.substr(0, rest.find(';'))).empty(), name + ": each of its parts is one");
        const auto bytes = core::DrawArt(gesture.text, false, kSize);
        int white = 0, amber = 0;
        for (int y = 0; y < kSize; ++y) {
            for (int x = 0; x < kSize; ++x) {
                const auto* pixel = &bytes[(static_cast<std::size_t>(y) * kSize + x) * 4];
                const bool shown = pixel[3] > 200 && pixel[0] > 200;
                white += shown && pixel[2] > 200;
                amber += shown && pixel[2] < 120;
                Check(!shown || (x > 0 && y > 0 && x < kSize - 1 && y < kSize - 1), name + " is cut off at " + std::to_string(x) + ", " + std::to_string(y));
            }
        }
        Check(white + amber > 1200 && amber > 250, name + " has " + std::to_string(white) + " white and " + std::to_string(amber) + " amber pixels");
        for (const auto& other : all) {
            double apart = 0;
            for (std::size_t i = 0; i < bytes.size(); ++i) apart += std::abs(bytes[i] - other[i]);
            Check(apart / static_cast<double>(bytes.size()) > 12, name + " looks like one before it");
        }
        all.push_back(bytes);
    }
    Check(all.size() >= 20, "all are there");
    Check(core::ArtNamed("RightGrip") == core::ControlText(core::ControlArt::RightGrip) && core::ArtNamed("nobody").empty() && core::ArtNamed("").empty(), "a control's picture has its name too");
    if (count > 1) {
        for (const auto& gesture : core::Gestures()) Write(arguments[1], gesture.name, gesture.text);
        for (const char* name : {"A", "B", "X", "Y", "AHand", "XHand", "BFist", "LeftTrigger", "RightTrigger", "LeftGrip", "RightGrip", "RightClick", "BothClicks", "LeftUp", "RightDown", "Menu",
                                 "Scan", "Breath", "WatchFinger", "Wheel", "ThumbUp"})
            Write(arguments[1], name, core::ArtNamed(name));
    }
    std::puts("gesture art: ok");
}
