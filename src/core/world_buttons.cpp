#include "core/world_buttons.h"

namespace core {
namespace {

constexpr std::uint16_t kFaces = kPadA | kPadB | kPadX | kPadY | kPadRightStick;  // what the world gives other meanings
constexpr std::uint16_t kGrips = kPadLeftShoulder | kPadRightShoulder;  // on foot the hands, in a menu its pages

}  // namespace

void WorldButtons::Controllers(std::uint16_t active, bool right_hand) {
    latched_ |= missing_ & active;
    seen_ |= active;
    missing_ = static_cast<std::uint16_t>(seen_ & ~active);
    if (!(active & kPadY)) {
        y_since_.reset();
        draw_until_ = 0;
    }
    if (!(active & kPadA)) a_since_.reset();
    if (!right_hand) scan_until_ = 0;
}

void WorldButtons::Enter(bool world, const PadKeys& keys) {
    world_ = world;
    // Into the world the right shoulder is the crouch of the stick, which may stay down.
    latched_ = keys.buttons & (world ? kFaces : kFaces | kGrips);
    a_since_.reset();
    y_since_.reset();
    scan_until_ = 0;
    draw_until_ = 0;
}

void WorldButtons::Apply(std::uint64_t now, bool world, bool scan, PadKeys& keys) {
    const auto held = static_cast<std::uint16_t>(keys.buttons & (kFaces | kGrips));
    if (world != world_) Enter(world, keys);
    latched_ &= held;
    const auto free = static_cast<std::uint16_t>(held & ~latched_);
    keys.buttons &= static_cast<std::uint16_t>(~(kFaces | kGrips));
    if (!world) {
        keys.buttons |= free;
        return;
    }
    std::uint16_t out = free & kGrips;
    if (free & kPadA) {
        if (!a_since_) a_since_ = now;
        if (now - *a_since_ < kTapMs) out |= kPadY;
    } else {
        a_since_.reset();
    }
    if (free & kPadB) out |= kPadB;
    if (free & kPadRightStick) out |= kPadA;
    if (free & kPadX) out |= kPadX;
    if (free & kPadY) {
        if (!y_since_) y_since_ = now;
        if (now - *y_since_ >= kHoldMs) out |= kPadY;
    } else if (y_since_) {
        if (now - *y_since_ < kTapMs) draw_until_ = now + kPulseMs;
        y_since_.reset();
    }
    if (scan) scan_until_ = now + kPulseMs;
    if (now < draw_until_) out |= kPadRight;
    if (now < scan_until_) out |= kScanButton;
    keys.buttons |= out;
}

}  // namespace core
