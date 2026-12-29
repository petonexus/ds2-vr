// Bent knees and both arms up are a jump on the board, with the numbers of his own two (S009, 4:01 and 4:07).
#include "core/board_jump.h"

#include <cstdio>
#include <cstdlib>

namespace {

using namespace core;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "board jump: %s\n", why);
    std::exit(1);
}

struct Rider {
    BoardJump jump;
    unsigned step = 14;
    std::uint64_t now = 1000, held = 0;
    float head = 1.58f, left = -.74f, right = -.74f;
    bool allowed = true, down = false, lost = false;
    int presses = 0;

    // The head and the hands go there in `ms`.
    void To(float to_head, float to_left, float to_right, unsigned ms) {
        const float from[3]{head, left, right};
        const auto began = now;
        while (now < began + ms) {
            now += step;
            const float part = (std::min)(1.f, static_cast<float>(now - began) / static_cast<float>(ms));
            head = from[0] + (to_head - from[0]) * part, left = from[1] + (to_left - from[1]) * part, right = from[2] + (to_right - from[2]) * part;
            const Vec3 eyes{0, head, 0};
            const bool button = jump.Follow(now, eyes, {eyes + Vec3{-.3f, left, -.2f}, lost ? std::nullopt : std::optional(eyes + Vec3{.3f, right, -.2f})}, allowed);
            presses += button && !down;
            if (button) held += step;
            down = button;
        }
    }
    int Jump(float knees = .12f, float hands = .05f, unsigned ms = 450) {
        To(1.58f - knees, -.74f, -.76f, 400);
        To(1.58f, hands, hands + .05f, ms);
        To(1.58f, -.74f, -.74f, 600);
        return presses;
    }
};

}  // namespace

int main() {
    for (const unsigned step : {8u, 11u, 14u, 33u}) {
        Rider rider;
        rider.step = step;
        Check(rider.Jump() == 1, "his own move is one jump");
        Check(rider.held >= 120 && rider.held <= 190, "with one short press");
        Check(rider.Jump(.15f, -.05f) == 2, "and the next one is another");
    }
    Check(!Rider{}.Jump(0), "arms alone are none: he raises them on a ride for other things too");
    Check(!Rider{}.Jump(.12f, -.40f), "nor knees alone, with the hands low");
    Check(!Rider{}.Jump(.12f, .05f, 2500), "nor one who stands up slowly");
    Rider one;
    one.To(1.46f, -.74f, -.74f, 400), one.To(1.58f, .05f, -.74f, 400);
    Check(!one.presses, "nor with one arm");
    Rider off;
    off.allowed = false;
    Check(!off.Jump(), "nor off the board");
    Rider gone;
    gone.lost = true;
    Check(!gone.Jump(), "nor with a hand that the headset does not see");
    std::puts("board jump: ok");
}
