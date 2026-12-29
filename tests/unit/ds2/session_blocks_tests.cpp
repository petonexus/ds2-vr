// An explicit, process-local comparison at the same eye size with or without the layer.
#include "ds2/render_size.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>

int main() {
    using core::PictureSize;
    const auto check = [](bool ok, const char* why) {
        if (ok) return;
        std::fprintf(stderr, "session size: %s\n", why);
        std::exit(1);
    };
    constexpr auto name = L"DS2VR_EYE_HEIGHT";
    const auto picture = [](bool layer) { return core::PictureForEyes(2688, 2880, ds2::SessionBlocks(layer)); };
    SetEnvironmentVariableW(name, nullptr);
    check(picture(false) == PictureSize{4096, 2304} && picture(true) == PictureSize{3584, 2016}, "standard caps");
    SetEnvironmentVariableW(name, L"2016");
    check(picture(false) == PictureSize{3584, 2016} && picture(true) == PictureSize{3584, 2016},
          "detail gives the same 1792 x 2016 ceiling with DLSS alone");
    check(core::PictureForEyes(1536, 1728, ds2::SessionBlocks(false)) == PictureSize{3072, 1728},
          "detail does not supersample below the ceiling");
    SetEnvironmentVariableW(name, L"1728");
    check(picture(false) == PictureSize{3072, 1728} && picture(true) == PictureSize{3072, 1728},
          "compare the two paths at 1536 x 1728 per eye");
    check(core::PictureForEyes(1280, 1440, ds2::SessionBlocks(false)) == PictureSize{2560, 1440}, "never enlarge a smaller request");
    SetEnvironmentVariableW(name, L"1440");
    check(picture(false) == PictureSize{2560, 1440} && picture(true) == PictureSize{2560, 1440},
          "the light preset caps both paths at 1280 x 1440");
    SetEnvironmentVariableW(name, L"1441");
    check(picture(true) == PictureSize{3584, 2016}, "do not accept an arbitrary lower ceiling");
    SetEnvironmentVariableW(name, L"17280");
    check(picture(false) == PictureSize{4096, 2304}, "other values cannot force a different size");
}
