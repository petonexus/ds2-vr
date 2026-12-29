#include "core/eye_size.h"

#include <cstdio>
#include <cstdlib>
#include <utility>

namespace {

using core::PictureSize;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", what);
    std::exit(1);
}

void TestPictureForEyes() {
    Check(core::PictureForEyes(2064, 2208) == PictureSize{4096, 2304}, "the simulator's headset gets 4096 x 2304: eyes of 2048 x 2304");
    Check(core::PictureForEyes(1280, 1440) == PictureSize{2560, 1440}, "eyes of 1280 x 1440 are a picture of 2560 x 1440");
    for (const auto [w, h] : {std::pair{1832u, 1920u}, std::pair{2448u, 2448u}, std::pair{1600u, 1600u}, std::pair{3000u, 3000u}}) {
        const auto picture = core::PictureForEyes(w, h);
        Check(picture.width % 16 == 0 && picture.height % 16 == 0 && picture.width * 9 == picture.height * 16, "always 16:9 in blocks of 16");
    }
    Check(core::PictureForEyes(100, 100) == PictureSize{1280, 720}, "a small headset is not given less than 1280 x 720");
    Check(core::PictureForEyes(9000, 9000) == PictureSize{4096, 2304}, "and a huge one is not given more than the game can carry");
    Check(core::PictureForEyes(2688, 2880) == PictureSize{4096, 2304}, "nor is a Quest 3 at its highest, which would ask 5120 x 2880");
    Check(core::PictureForEyes(2688, 2880, core::kMostBlocksWithFrameGeneration) == PictureSize{3584, 2016},
          "with frame generation it stops lower, at eyes of 1792 x 2016");
    Check(core::PictureForEyes(1280, 1440, core::kMostBlocksWithFrameGeneration) == PictureSize{2560, 1440}, "and a smaller headset keeps its size");
    Check(core::PictureForEyes(0, 2208) == PictureSize{} && core::PictureForEyes(2064, 0) == PictureSize{}, "no size, no picture");
}

void TestPictureChanged() {
    const PictureSize opened{3440, 1440};
    Check(!core::PictureChanged(opened, {3440, 1440}), "the same picture is not a change");
    Check(core::PictureChanged(opened, {4096, 2304}), "another size is");
    Check(core::PictureChanged(opened, {3440, 1441}) && core::PictureChanged(opened, {3441, 1440}), "in either side");
    Check(!core::PictureChanged(opened, {}), "a picture with no size says nothing");
}

}  // namespace

int main() {
    TestPictureForEyes();
    TestPictureChanged();
    return 0;
}
