#include "ds2/gamepad.h"

#include <cstdio>

#include "decima/jump_gate.h"

namespace {
int attempts = 0;
int target;
}  // namespace

int main() {
    live::Host host{};
    host.find = [](const char* name, const char*) -> void* {
        return name == decima::kJumpBlocked.name ? &target : nullptr;
    };
    host.hook = [](void* place, void*, void**) {
        if (place == &target) ++attempts;
        return true;
    };
    host.log = [](const char*) {};
    // A failed replacement restarts the same module. It must install the jump gate once on each start.
    for (int run = 1; run <= 2; ++run) {
        ds2::FollowDevices(host);
        ds2::FollowDevices(host);
        ds2::StopDevices();
        if (attempts != run) {
            std::fprintf(stderr, "jump: %d installations after %d starts\n", attempts, run);
            return 1;
        }
    }
}
