// The rain's haze is thinned and nothing else of what the shaders are told about it.
#include "decima/rain_haze.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

namespace haze = decima::rain_haze;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "rain haze: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    std::array<float, 0x180 / 4> constants{};
    for (std::size_t i = 0; i < constants.size(); ++i) constants[i] = 1.f + static_cast<float>(i);
    const auto before = constants;
    Check(haze::Thin(constants.data()), "a haze is thinned");
    for (std::size_t i = 0; i < constants.size(); ++i)
        Check(constants[i] == before[i] * (i == haze::kRate / 4 ? haze::kLeft : 1), "only how thick it is changes");
    for (const float none : {0.f, -1.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        constants = before;
        constants[haze::kRate / 4] = none;
        const auto was = constants;
        Check(!haze::Thin(constants.data()) && std::memcmp(was.data(), constants.data(), sizeof was) == 0, "without a haze nothing is written");
    }
}
