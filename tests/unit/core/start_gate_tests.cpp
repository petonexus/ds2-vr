// The camera goes back before the game sees a Start. One that takes a vehicle apart keeps it, until he lets go too soon.
#include "core/start_gate.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "start gate: %s\n", what);
    std::exit(1);
}

struct Camera {
    bool ours = true, gives = true;
    std::uint64_t asked = 0;
    bool DeferPadStart(std::uint64_t until) {
        if (ours) asked = until;
        return ours;
    }
    bool PadStartReleased(std::uint64_t until) const { return !ours && asked == until; }
    void Frame() { if (asked && gives) ours = false; }
};

struct Rig {
    core::StartGate gate;
    Camera camera;
    std::uint64_t now = 1000;
    bool answered = false;
    bool Poll(bool down, bool keeps = false) {
        now += 16;
        std::uint16_t buttons = core::kPadB | (down ? core::kPadStart : 0);
        answered = gate.Apply(buttons, now, &camera, keeps);
        Check(buttons & core::kPadB, "the other buttons pass");
        return buttons & core::kPadStart;
    }
};

void AMenuWaitsForTheCamera() {
    Rig rig;
    Check(!rig.Poll(true) && rig.camera.asked, "the game does not see it in first person");
    rig.camera.Frame();
    Check(rig.Poll(true) && rig.answered && rig.Poll(true) && !rig.answered, "and has it once the camera is back");
    Check(!rig.Poll(false), "until he lets go");
    Rig stuck;
    stuck.camera.gives = false;
    for (int i = 0; i < 40; ++i) Check(!stuck.Poll(true), "a camera that never goes back drops the press");
    Rig flat;
    flat.camera.ours = false;
    Check(flat.Poll(true), "outside first person nothing waits");
}

void AVehicleKeepsTheCamera() {
    Rig rig;
    for (int i = 0; i < 40; ++i) Check(rig.Poll(true, true) && !rig.camera.asked, "the hold counts at once and the camera stays");
    Check(rig.Poll(true) && rig.camera.asked, "as he lets go the camera is asked back and the button stays down");
    rig.camera.Frame();
    Check(rig.Poll(true) && !rig.camera.ours, "so the release comes outside first person");
    Check(!rig.Poll(false), "and then it comes");
    rig.camera = {};
    Check(!rig.Poll(true) && rig.camera.asked, "the next one waits as any");
}

}  // namespace

int main() {
    AMenuWaitsForTheCamera();
    AVehicleKeepsTheCamera();
}
