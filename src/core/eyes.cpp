#include "core/eyes.h"

namespace core {

float EyeSeparation(const EyePair& eyes) {
    return Length(eyes.right.position - eyes.left.position);
}

Pose HeadFromEyes(const EyePair& eyes) {
    return {eyes.left.orientation, (eyes.left.position + eyes.right.position) * 0.5f};
}

EyePair ScaleEyeSeparation(const EyePair& eyes, float scale) {
    const Vec3 head = HeadFromEyes(eyes).position;
    EyePair scaled = eyes;
    scaled.left.position = head + (eyes.left.position - head) * scale;
    scaled.right.position = head + (eyes.right.position - head) * scale;
    return scaled;
}

}  // namespace core
