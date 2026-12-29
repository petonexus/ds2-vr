// With no shake the game leaves the identity matrix and a lens factor of 1, and the mod answers with exactly that.
#include "decima/camera_shake.h"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "camera_shake: %s\n", why);
    std::exit(1);
}

void NoShakeWrites() {
    std::array<float, 16> matrix{};
    matrix.fill(7.0f);
    float lens = 7.0f;
    decima::shake::NoShake(matrix.data(), &lens);
    const std::array<float, 16> identity{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                          0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    Check(matrix == identity, "the 16 floats of the identity are written over other values");
    Check(lens == 1.0f, "the lens factor is 1");
    decima::shake::NoShake(nullptr, nullptr);
    decima::shake::NoShake(matrix.data(), nullptr);
    decima::shake::NoShake(nullptr, &lens);
    Check(matrix == identity && lens == 1.0f, "null pointers are accepted, and the other output is still written");
}

}  // namespace

int main() {
    NoShakeWrites();
    std::puts("camera_shake: all passed");
}
