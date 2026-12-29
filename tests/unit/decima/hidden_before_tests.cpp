// What the first view's culling object is told of the frame before: how that view really saw then, whichever record it had.
#include "decima/hidden_before.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace {

using namespace decima;
using namespace decima::hidden;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "hidden before: %s\n", why);
    std::exit(1);
}

// A record that saw as `now` says, and whose own eye saw as `before` says.
std::unique_ptr<EyeRecord> Record(std::uint32_t frame, int now, int before) {
    auto record = std::make_unique<EyeRecord>();
    std::memset(record->bytes.data(), 0x5A, record->bytes.size());
    std::memcpy(record->bytes.data() + kFrame, &frame, sizeof frame);
    std::memset(record->bytes.data() + kCamera, now, kCameraBytes);
    std::memset(record->bytes.data() + kCameraBefore, before, kCameraBytes);
    return record;
}

bool Saw(const void* record, int before) {
    for (std::size_t i = 0; i < kCameraBytes; ++i)
        if (std::to_integer<int>(static_cast<const EyeRecord*>(record)->bytes[kCameraBefore + i]) != before) return false;
    return true;
}

}  // namespace

int main() {
    constexpr int kRight = 1, kLeft = 2, kRightLater = 3, kLeftLater = 4;
    FirstView view;
    EyeRecord copy;

    // Two eyes: the first view is the right one. Then the left eye alone is the first view, and its record tells of the left eye.
    const auto both = Record(100, kRight, kRight);
    Check(view.Of(both.get(), copy) == both.get(), "nothing is known of the frame before the first");
    const auto alone = Record(101, kLeft, kLeftLater);
    const auto was = *alone;
    const void* told = view.Of(alone.get(), copy);
    Check(told == copy.bytes.data() && Saw(told, kRight), "an eye alone after two is tested with the lens of the view before it");
    Check(!std::memcmp(&was, alone.get(), sizeof was), "the game's own record stays as it is");
    std::memset(copy.bytes.data() + kCameraBefore, kLeftLater, kCameraBytes);
    Check(!std::memcmp(copy.bytes.data(), alone->bytes.data(), copy.bytes.size()), "and nothing else of it is told differently");

    Check(view.Of(alone.get(), copy) == copy.bytes.data() && Saw(&copy, kRight), "the same frame may ask twice");
    const auto next = Record(102, kRightLater, kLeft);
    Check(view.Of(next.get(), copy) == next.get(), "a record that says it right is used as it is");
    const auto again = Record(103, kRight, kRight);
    Check(view.Of(again.get(), copy) == copy.bytes.data() && Saw(&copy, kRightLater), "two eyes after one the same way");

    const auto gap = Record(105, kLeft, kLeftLater);
    Check(view.Of(gap.get(), copy) == gap.get(), "with a frame left out nobody knows what the picture of depths was made with");
    const auto last = Record(106, kRight, kRight);
    view.Reset();
    Check(view.Of(last.get(), copy) == last.get(), "nor after something else than a pair");
    Check(view.Of(nullptr, copy) == nullptr, "no record, nothing to do");
    const auto after = Record(107, kLeft, kLeftLater);
    Check(view.Of(after.get(), copy) == after.get(), "and it begins anew after that");

    // A load can put another renderer in place with the next number of a frame, and nobody asks in between.
    const auto first = Record(200, kRight, kRight), other = Record(201, kLeft, kLeftLater), then = Record(202, kRightLater, kRight);
    view.Of(first.get(), copy, &first);
    Check(view.Of(other.get(), copy, &other) == other.get(), "what another renderer saw says nothing of this one");
    Check(view.Of(then.get(), copy, &other) == copy.bytes.data() && Saw(&copy, kLeft), "which goes on from its own first frame");
    return 0;
}
