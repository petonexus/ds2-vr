// The virtual stock shares the posed gun with the muzzle and leaves the original controllers alone.
#include "two_hands.h"

#include "ds2/player_fit.h"
#include "ds2/virtual_stock.h"

namespace {

struct Shooter : Fixture {
    explicit Shooter(bool support = true, std::uint16_t gun = 12, float ahead = .16f) : Fixture(kGuns[0]) {
        weapon.aimed = true;
        weapon.id = gun;
        pose.spine = {Vec3{0, 0, 1}, {0, 0, 1.08f}, {0, 0, 1.16f}, {0, 0, 1.24f}};
        input.head = core::Pose{};
        input.grips[1]->position = {.18f, -.29f, -ahead};
        Aim(0);
        input.curls[0].grip = support ? 1.f : 0.f;
        For(650);
        Check(trial.Supporting() == support, "the support hand remains under the player's control");
    }

    // Compare a turn of the posed barrel with the same turn of the raw hands, in degrees.
    float Aim(float degrees) {
        const auto raw = core::Multiply(About({0, 1, 0}, degrees), right.orientation);
        input.grips[1]->orientation = raw;
        input.grips[0] = core::SupportGrip(*input.grips[1], true);
        const auto& sample = Frame();
        Check(sample.gun_orientation && sample.arms[1], "the right arm and muzzle have a shared pose");
        Check(trial.right_input()->orientation.y == raw.y && trial.right_input()->position.z == input.grips[1]->position.z,
              "gestures retain the input pose");
        const auto barrel = core::Rotate(*sample.gun_orientation, {0, -1, 0});
        const auto native = pose.hands[1]->middle - pose.joints[5].model;
        const auto posed = core::Rotate(sample.arms[1]->ik.hand.rotation, native * (1 / core::Length(native)));
        const auto shot = kAnchor.right * barrel.x + kAnchor.up * barrel.y + kAnchor.back * barrel.z;
        Check(core::Length(posed - shot) < .0003f, "the posed knuckles and the direction sent to the muzzle agree");
        return std::atan2(-barrel.x, -barrel.z) * 57.2957795f;
    }
};

void Trial() {
    Check(!ds2::virtual_stock.On(), "the trial is off by default");
    Check(std::abs(Shooter{}.Aim(.12f) - .12f) < .001f, "the usual rifle is direct");
    ds2::virtual_stock.Turn(true);
    Shooter braced;
    const float small = braced.Aim(.12f);
    Check(small > 0 && small < .08f, "small two-handed tremor falls at the shoulder");
    Shooter farther{true, 12, .22f};
    const float partial = farther.Aim(.12f);
    std::printf("First 10 ms of 0.12 degree input: braced %.5f, farther %.5f degrees\n", small, partial);
    Check(partial > small && partial < .12f, "the weight tapers off with distance");
    for (float turn : {35.f, -26.f})
        Check(std::abs(braced.Aim(turn) - turn) < .001f, "a rapid change of target arrives immediately");
    Shooter released;
    released.Aim(.12f);
    released.input.curls[0].grip = 0;
    Check(std::abs(released.Aim(.24f) - .24f) < .001f && !released.trial.Supporting(), "opening the front hand is immediate");
    Shooter interrupted;
    interrupted.input.paused = 1;
    Check(std::abs(interrupted.Aim(.12f) - .12f) < .001f, "unavailable support cannot keep damping active");
    Check(std::abs(Shooter{false}.Aim(.12f) - .12f) < .001f, "one hand never engages the stock");
    Check(std::abs(Shooter{true, 12, .43f}.Aim(.12f) - .12f) < .001f, "the same rifle away from the shoulder is direct");
    for (auto id : {24, 28, 46, 61})
        Check(std::abs(Shooter{true, static_cast<std::uint16_t>(id)}.Aim(.12f) - .12f) < .001f, "other models and scopes are untouched");
    Shooter still;
    still.input.head->orientation = About({0, 1, 0}, 40);
    Check(std::abs(still.Aim(0)) < .001f, "looking elsewhere cannot push the gun");
    Shooter reload;
    reload.input.magazine = true;
    Check(std::abs(reload.Aim(.12f) - .12f) < .001f, "a magazine in hand takes priority");
    Shooter unknown;
    unknown.pose.spine.reset();
    Check(std::abs(unknown.Aim(.12f) - .12f) < .001f, "no guessing when the shoulder cannot be placed");
    Shooter lowered;
    lowered.weapon.aimed = false;
    Check(std::abs(lowered.Aim(.12f) - .12f) < .001f, "lowering the rifle clears the filter");
    ds2::virtual_stock.Turn(false);
    Check(std::abs(still.Aim(.12f) - .12f) < .001f, "switching off releases the stock");
    const auto before = ds2::PlayerFit();
    auto fit = before;
    fit.Set(core::FitKey::AimWeight, 1);
    ds2::SetPlayerFit(fit);
    const float saved = Shooter{}.Aim(.12f);
    ds2::virtual_stock.Turn(true);
    Check(std::abs(Shooter{}.Aim(.12f) - saved) < .001f, "the preference and the stock cannot stack two filters");
    ds2::virtual_stock.Turn(false);
    ds2::SetPlayerFit(before);
}

void Tremor() {
    ds2::virtual_stock.Turn(true);
    Shooter f;
    double input = 0, output = 0;
    for (int n = 0; n < 200; ++n) {
        const float degrees = .12f * std::sin(.18f * 3.14159265f * n);
        const auto seen = f.Aim(degrees);
        input += degrees * degrees;
        output += seen * seen;
    }
    const auto ratio = std::sqrt(output / input);
    std::printf("9 Hz tremor at 100 samples/s: RMS barrel/input %.4f\n", ratio);
    Check(ratio > .2 && ratio < .85, "damp repeated tremor without locking the weapon");
    ds2::virtual_stock.Turn(false);
}

}  // namespace

int main() {
    Trial();
    Tremor();
}
