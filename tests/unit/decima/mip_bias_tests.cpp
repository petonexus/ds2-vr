// While a pair goes through DLSS textures get NVIDIA's mip bias, through the extra bias the game adds and never sets; otherwise it
// stays 0.
#include "decima/mip_bias.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "mip_bias: %s\n", why);
    std::exit(1);
}

using namespace decima::mip;

void Wanted() {
    const float at_60 = std::log2(0.6f) - 0.3f;  // what the game gives an eye drawn at 60 %
    Check(WantedExtra(true, at_60) == kDlssExtra, "a pair through DLSS at 60 % gets 0.7 more");
    Check(std::fabs(at_60 + WantedExtra(true, at_60) - (std::log2(0.6f) - 1.0f)) < 1e-6f, "which is log2 of the share less 1");
    Check(WantedExtra(true, -0.3f) == kDlssExtra, "DLSS at full size too");
    Check(WantedExtra(true, 0.0f) == 0.0f, "a pair at full size without DLSS gets none");
    Check(WantedExtra(false, at_60) == 0.0f && WantedExtra(false, -0.3f) == 0.0f, "nor the flat picture");
    Check(WantedExtra(true, std::numeric_limits<float>::quiet_NaN()) == 0.0f, "nor a bias that is not a number");
}

void Places() {
    std::array<unsigned char, 64> code{};
    const std::int32_t game = 20, extra = -12;
    std::memcpy(code.data() + 4, &game, 4);
    std::memcpy(code.data() + 12, &extra, 4);
    const auto biases = BiasesOf(code.data());
    Check(biases && reinterpret_cast<const unsigned char*>(biases->game) == code.data() + 8 + game, "the game's after the first load");
    Check(biases && reinterpret_cast<unsigned char*>(biases->extra) == code.data() + 16 + extra, "the extra one after the add");
    Check(!BiasesOf(nullptr), "no read, no biases");
}

void Holding() {
    float game = std::log2(0.6f) - 0.3f, extra = 0.0f;
    const Biases biases{&game, &extra};
    Check(Hold(biases, true) == kDlssExtra && extra == kDlssExtra, "a pair through DLSS gets it");
    Check(Hold(biases, false) == 0.0f && extra == 0.0f, "without a pair it goes back to 0");
    game = 0.0f;
    extra = kDlssExtra;
    Check(Hold(biases, true) == 0.0f && extra == 0.0f, "and when the pair stops going through DLSS");
    Check(!Hold({nullptr, &extra}, true) && !Hold({&game, nullptr}, true), "nothing without both");
}

}  // namespace

int main() {
    Wanted();
    Places();
    Holding();
    std::puts("mip_bias: all passed");
}
