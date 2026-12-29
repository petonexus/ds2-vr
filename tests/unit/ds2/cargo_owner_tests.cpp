// A stale release from a physical grip must not become a native put-down in another action.
#include "ds2/hand_cargo.h"

#include <cstdio>

#include "core/hand_grab.h"

int main() {
    bool ok = true;
    const auto check = [&](bool valid, const char* reason) {
        if (!valid) std::fprintf(stderr, "cargo owner: %s\n", reason);
        ok &= valid;
    };
    const ds2::CargoPose pose{31, 1000};
    core::HandGrab grab;
    grab.Feel(990, 1, 0);
    grab.Asked(990, 43);
    grab.Feel(1000, 0, 0);
    const auto requested = grab.LetsGo(1000, true) && grab.Controls(43);
    check(requested, "a deliberate opening asked to put down the same item");
    check(pose.Current(1050, 31, false), "the same player controls a fresh request");
    check(!pose.Current(1051, 31, false) && !pose.Current(999, 31, false), "neither stale nor future pose");
    check(!(requested && pose.Current(1001, 38, false)), "a new camera owner cannot release the old piece");
    check(!pose.Current(1001, 31, true), "the same player in a scene is not in control");
    check(!pose.Current(1001, 0, false) && !ds2::CargoPose{0, 1000}.Current(1010, 0, false), "require both owners");
    check(!ds2::CargoPose{31, 0}.Current(3, 31, false), "no command after losing both hands");
    check(!ds2::CargoPose::Allows(std::nullopt), "a missing action cannot renew a gesture");
    decima::HandState state;
    state.action = 1;
    state.cargo[0] = true;
    check(ds2::CargoPose::Allows(state), "a held piece can be released on foot");
    for (int action : {10, 11, 14, 15, 24, 35}) {
        state.action = action;
        check(!ds2::CargoPose::Allows(state), "a traversal, ride or scene reserves the hands");
    }
    state.action = 1;
    state.flags[98 / 32] |= 1u << (98 % 32);
    check(!ds2::CargoPose::Allows(state), "even with the spray out and a case in the other hand, a squeeze cannot grab more cargo");

    // A hand slot can clear before the inventory resolves the destination.
    ds2::HandsNow hands{};
    hands.held.emplace();
    hands.held->action = 1;
    hands.held->flags[0] = 4;
    for (std::size_t side : {0u, 1u}) {
        hands.palms[side] = core::Vec3{0, -.22f, 0};
        hands.shoulders[side] = core::Vec3{};
        core::HandGrab shoulder;
        const auto sample = [&](std::uint64_t tick, float grip, bool stowing) {
            hands.grip_input[side].grip = grip;
            shoulder.Feel(tick, grip, 0, hands.CanReachBack(side, stowing));
            return shoulder.Reaching(tick);
        };
        check(!sample(1000, 0, false), "a tracked open shoulder arms a reach");
        check(!sample(1020, 0, true), "an empty hand is not a free backpack");
        check(!sample(1040, 1, true), "neither shoulder may withdraw while a stow is pending");
        check(!sample(1060, 1, false), "a held squeeze cannot withdraw on arrival or timeout");
        check(!sample(1080, 0, false) && sample(1100, 1, false), "a new grip can take a case after the return");
        hands.grip_input[side].grip = 0;
        hands.paused = 1u << side;
        check(!hands.CanReachBack(side, false), "a paused hand still waits for tracking");
        hands.paused = 0;
    }
    return ok ? 0 : 1;
}
