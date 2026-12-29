#include "eyes.h"

namespace judge {
namespace {

constexpr int kSmallest = 128;  // pixels on a side

bool Usable(const Eyes& eyes, const Eyes& like) {
    return eyes.left.Valid() && eyes.right.Valid() && eyes.left.SameSize(like.left) && eyes.right.SameSize(like.left);
}

}  // namespace

std::optional<Verdict> CheckSizes(const Eyes& now, std::initializer_list<const Eyes*> others, Json& metrics) {
    if (!now.left.Valid() || !now.right.Valid()) return Unknown("a picture is empty or unreadable", metrics);
    metrics.Number("width", now.left.width).Number("height", now.left.height);
    if (!Usable(now, now)) return Unknown("the two eyes are not the same size", metrics);
    for (const Eyes* other : others) {
        if (other && !Usable(*other, now)) return Unknown("the control or previous pictures are not the size of the eyes", metrics);
    }
    if (now.left.width < kSmallest || now.left.height < kSmallest) {
        return Unknown("the pictures are too small to measure", metrics);
    }
    return std::nullopt;
}

std::optional<Verdict> CheckBrightness(double left, double right, Json& metrics) {
    metrics.Number("brightness_left", left).Number("brightness_right", right);
    const bool left_black = left < kBlack, right_black = right < kBlack;
    if (left_black && right_black) return Unknown("both eyes are dark: nothing to judge", metrics);
    if (left_black) return Failed("the left eye is black", metrics);
    if (right_black) return Failed("the right eye is black", metrics);
    return std::nullopt;
}

}  // namespace judge
