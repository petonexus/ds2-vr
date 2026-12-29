// The sleeve of an arm that holds the barrel, and the gun that it must not run through.
#include "core/sleeve_clear.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

using namespace core;

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "sleeve clear: %s\n", why.c_str());
    std::exit(1);
}

// A grip that points its gun along +Y with +Z up, and its muzzle 70 cm ahead and 5 cm up.
const Pose kGrip{FromAxes({1, 0, 0}, {0, -1, 0}, {0, 0, -1}), {}};
const BarrelLine kBarrel{{0, -.70f, -.05f}, {0, -1, 0}};
const GunBody kGun{kGrip, kBarrel};
constexpr Vec3 kUp{0, 0, 1};

void TheGunIsWhereItIs() {
    Check(std::abs(kGun.Distance({0, .10f, .05f}) + .03f) < .001f, "on the line of the muzzle it is 3 cm deep");
    Check(std::abs(kGun.Distance({.13f, .10f, .05f}) - .10f) < .001f, "10 cm beside it");
    Check(std::abs(kGun.Distance({0, .10f, -.14f}) - .10f) < .001f && std::abs(kGun.Distance({0, .50f, -.09f}) - .10f) < .001f, "and below, where the barrel is thinner");
    Check(kGun.Distance({0, .80f, .05f}) > .09f && kGun.Distance({0, -.35f, .05f}) > .09f, "nothing ahead of the muzzle, nor behind the stock");
}

// A hand on top of the barrel, and an elbow that hangs under the receiver.
const SleeveLine kUnder{{-.02f, -.05f, .02f}, {-.02f, .16f, -.14f}, {-.02f, .36f, .12f}};

void TheElbowComesRound() {
    Check(SleeveInGun(kUnder, kGun) > .04f, "a hanging elbow has its sleeve in the gun");
    const float turn = SleeveSwing(kUnder, kGun, kUp, 0);
    const auto swung = Swung(kUnder, turn);
    Check(turn != 0 && SleeveInGun(swung, kGun) < .5f * SleeveInGun(kUnder, kGun), "swung round, less of it");
    Check(std::abs(Length(swung.elbow - swung.shoulder) - Length(kUnder.elbow - kUnder.shoulder)) < 1e-5f &&
              std::abs(Length(swung.elbow - swung.wrist) - Length(kUnder.elbow - kUnder.wrist)) < 1e-5f, "with the bones as long as they are");
    Check(std::abs(SleeveSwing(kUnder, kGun, kUp, turn) - turn) < .06f, "and there it stays");
    const SleeveLine clear{{-.35f, -.10f, -.10f}, {-.40f, .15f, -.20f}, {-.10f, .36f, .12f}};
    Check(SleeveInGun(clear, kGun) <= 0 && SleeveSwing(clear, kGun, kUp, 0) == 0 && SleeveSwing(clear, kGun, kUp, 1) == 0, "an arm that passes the gun is left alone");
    Check(SleeveSwing({{}, {0, 0, -.2f}, {.01f, 0, 0}}, kGun, kUp, 0) == 0, "and so is a hand at its own shoulder");
}

// Small movements of the hand must not throw the elbow from one side to the other.
void ItDoesNotFlutter() {
    float now = SleeveSwing(kUnder, kGun, kUp, 0);
    for (int step = 0; step < 200; ++step) {
        auto arm = kUnder;
        arm.wrist = arm.wrist + Vec3{.004f * std::sin(step * 1.7f), .004f * std::sin(step * 2.3f), .004f * std::cos(step * 1.1f)};
        const float next = SleeveSwing(arm, kGun, kUp, now);
        Check(std::abs(next - now) < .35f, "a trembling hand moves it by " + std::to_string(next - now));
        now = next;
    }
}

}  // namespace

int main() {
    TheGunIsWhereItIs();
    TheElbowComesRound();
    ItDoesNotFlutter();
}
