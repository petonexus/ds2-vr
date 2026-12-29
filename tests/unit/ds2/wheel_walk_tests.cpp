// The wheel of items over a walk, with the inputs of the simulator's walk of 23 December 2026 (game try pointwheel): the left stick at
// .8 all along, the right one pushed up once, then the right hand on the first item for 1.35 s, down a slope of loose stones.
#include "decima/camera_look.h"
#include "xr/gear_wheel.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void Check(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
}

// The game's player with the number of the action that he is in, as the game exports it.
struct Player {
    std::array<std::byte, 0x5700> body{};
    std::array<std::byte, 0x7600> controller{};
    Player() {
        const void* at = controller.data();
        std::memcpy(&body[0x5658], &at, sizeof at);
    }
    decima::CameraAction In(std::uint32_t action) {
        std::memcpy(&controller[0x7548], &action, sizeof action);
        return decima::CameraActionOf(body.data());
    }
};

// Whether the wheel is still open at the end of the walk, when the game was in `meanwhile` for half a second of it.
bool Walk(std::uint32_t meanwhile, bool from_the_start = false) {
    static Player player;
    xr::GearWheel wheel;
    xr::ControllerFrame raw;
    raw.focused = raw.input.left.active = raw.input.right.active = true;
    raw.pose.left.grip.valid = raw.pose.left.grip.tracked = raw.pose.right.grip.valid = raw.pose.right.grip.tracked = true;
    raw.input.left.stick_y = .8f;
    core::GearList page;
    page.count = 8;
    for (unsigned i = 0; i < page.count; ++i) page.rows[i].slot = static_cast<std::uint8_t>(i + 1);
    std::uint64_t now = 100;
    const auto step = [&](std::uint32_t action, float push, std::optional<xr::WheelPoint> ray) {
        auto frame = raw;
        frame.input.right.stick_y = push;
        const auto walks = player.In(action);
        const bool watch = wheel.owns_stick() ? decima::KeepsWheel(walks) : walks == decima::CameraAction::Basic;  // VrSession's PrepareWrist
        wheel.Follow(watch, frame, now += 11, [&](core::GearAction, unsigned, std::uint64_t) { return std::optional(page); }, ray);
        wheel.Drew();
        Check(frame.input.left.stick_y == .8f, "the left stick goes on to the game");
    };
    step(1, 0, {});
    step(from_the_start ? meanwhile : 1, 1, {});
    if (from_the_start) return wheel.open();
    Check(wheel.open(), "a push up in a walk opens the wheel");
    for (int i = 0; i < 124; ++i) step(i >= 40 && i < 86 ? meanwhile : 1, 0, xr::WheelPoint{0, -.7f});
    Check(!wheel.open() || wheel.selected() == 1, "the hand is on the first item");
    return wheel.open();
}

}  // namespace

int main() {
    Check(Walk(1), "he walks on with the wheel open");
    Check(Walk(12), "a slip or a stumble does not shut it");
    Check(Walk(21), "nor does a step down that leaves the ground");
    Check(Walk(22) && Walk(25), "nor a step up or a hit");
    for (const std::uint32_t other : {0, 7, 8, 11, 13, 14, 15, 24, 35}) Check(!Walk(other), "what takes him from his walk does");
    for (const std::uint32_t other : {12, 21, 22}) Check(!Walk(other, true), "and none of them opens it");
    std::puts("wheel_walk: ok");
}
