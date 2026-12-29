#include "decima/camera_shake.h"

namespace decima::shake {

void NoShake(float* matrix, float* lens) noexcept {
    if (matrix) {
        for (int i = 0; i < 16; ++i) matrix[i] = i % 5 == 0 ? 1.0f : 0.0f;
    }
    if (lens) *lens = 1.0f;
}

}  // namespace decima::shake
