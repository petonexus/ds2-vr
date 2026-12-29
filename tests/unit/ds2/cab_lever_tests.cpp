// The glove that holds the truck's lever is drawn on it in the same frame, whatever the truck does.
#include "ds2/cab_lever.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numbers>
#include <string>

#include "core/body_request.h"
#include "ds2/arm_sample_trial.h"
#include "ds2/bar_hands.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "cab lever: %s\n", why);
    std::exit(1);
}

constexpr float Radians(float degrees) { return degrees * std::numbers::pi_v<float> / 180; }

decima::BodyFrame Frame(std::array<double, 3> at, float left, float up, float over) {
    const auto turn = [&](core::Vec3 v) {
        return core::Rotate({0, 0, std::sin(Radians(left) / 2), std::cos(Radians(left) / 2)},
                            core::Rotate({std::sin(Radians(up) / 2), 0, 0, std::cos(Radians(up) / 2)},
                                         core::Rotate({0, std::sin(Radians(over) / 2), 0, std::cos(Radians(over) / 2)}, v)));
    };
    return {at, turn({1, 0, 0}), turn({0, 1, 0}), turn({0, 0, 1})};
}

std::array<double, 3> At(const decima::BodyFrame& body, core::Vec3 local) {
    const auto world = body.right * local.x + body.forward * local.y + body.up * local.z;
    return {body.position[0] + world.x, body.position[1] + world.y, body.position[2] + world.z};
}

// The truck as it is drawn in one frame: the driver's root, 1.4 m over the wheels in a cab that leans, and the lever.
struct Cab {
    decima::BodyFrame wheels, driver;
    ds2::LocalCab read;
    std::array<double, 3> cap;
};

const int first_truck = 0, second_truck = 0;

Cab Truck(std::array<double, 3> at, float heading, float slope, float lean, float side, float tilt,
          core::Vec3 mount = decima::kStickFromDriver, const void* truck = &first_truck) {
    Cab cab{Frame(at, heading, slope, 0), Frame(at, heading, slope + lean, side), {truck, {}}, {}};
    cab.driver.position = At(cab.wheels, {.40f, 1.56f, .96f});
    const auto up = cab.driver.up * 1.4f;
    for (int i = 0; i < 3; ++i) cab.driver.position[i] += (&up.x)[i];
    // The lever tilts to the side by the steering angle. In S042/024 an angle of 0.268 gave an up of (0.265, 0, 0.964).
    const auto turned = [&](core::Vec3 v) { return cab.driver.right * v.x + cab.driver.forward * v.y + cab.driver.up * v.z; };
    auto& stick = cab.read.sample.stick;
    stick = {At(cab.driver, mount), turned({std::cos(tilt), 0, -std::sin(tilt)}), cab.driver.forward, turned({std::sin(tilt), 0, std::cos(tilt)})};
    cab.read.sample.truck = cab.wheels;
    cab.read.sample.index = 28;
    cab.cap = *decima::TruckHandle(cab.read.sample);
    return cab;
}

// The driver as the game draws it, and the hands as the headset sends them.
struct Driver {
    decima::ArmPoseSample pose{{123, 16, {1, 2, 3, 6, 7, 8}}, {}};
    ds2::ArmSampleTrial trial;
    ds2::ArmPacket input{};
    ds2::CabLever lever;
    core::Vec3 controller = decima::kCapFromDriver;  // in a level cab, from the root
    std::uint64_t now = 1000;

    Driver() {
        // The arms of S089, whose shoulders hang 36 cm under the eyes, below the eyes of the seat.
        pose.spine = {core::Vec3{0, 0, .32f}, {0, 0, .38f}, {0, .02f, .44f}, {0, .04f, .50f}};
        for (int side = 0; side != 2; ++side) {
            const float x = side ? .196f : -.196f;
            pose.joints[side * 3].model = {x, -.03f, .64f};
            pose.joints[side * 3 + 1].model = {x, -.03f, .356f};
            pose.joints[side * 3 + 2].model = {x, .212f, .356f};
            const auto wrist = pose.joints[side * 3 + 2].model;
            pose.hands[side] = decima::ArmPoseSample::Hand{wrist + core::Vec3{0, .09f, .03f}, wrist + core::Vec3{0, .10f, 0},
                                                           wrist + core::Vec3{0, .08f, -.04f}, {}};
        }
        pose.legs = decima::ArmPoseSample::Legs{{0, -.004f, .29f}, {{{core::Vec3{-.09f, 0, .25f}, {-.11f, .38f, .37f}, {-.11f, .60f, .02f}},
                                                                 {core::Vec3{.09f, 0, .25f}, {.11f, .38f, .37f}, {.11f, .60f, .02f}}}}};
        Check(trial.Begin(now, 5, 5000), "start a pose lease");
        input.id = trial.id();
        input.head = core::Pose{};
        input.grips[0] = core::Pose{{}, {-.25f, -.55f, -.3f}};
        input.grips[1] = core::Pose{};
        input.curls[1] = {.2f, 1, 1};
    }

    static ds2::ArmAnchor Anchor(const decima::BodyFrame& driver) {
        const auto eyes = ds2::EyesOverLever(driver, .997);
        const float length = std::hypot(driver.forward.x, driver.forward.y);
        const core::Vec3 ahead{driver.forward.x / length, driver.forward.y / length, 0};
        return {driver.Point(eyes), driver.Direction(core::Cross(ahead, {0, 0, 1})), driver.Direction({0, 0, 1}), driver.Direction(ahead * -1.f)};
    }
    void Send() {
        const auto from_eyes = controller - core::Vec3{0, 0, .997f};
        input.tick = now;
        input.grips[1]->position = {from_eyes.x, from_eyes.z, -from_eyes.y};
        Check(trial.Submit(input, now) == ds2::ArmPacketReply::Accepted, "accept a newer controller packet");
    }
    // The glove against the shaft in the frame that draws both: metres from the middle of the closed hand to the place 7 cm under
    // the cap, the way of its thumb along the shaft, and the way of its palm to the left of the cab and ahead.
    struct Glove { float off, along, palm; };
    Glove Look(const Cab& cab, const std::optional<ds2::LocalCab>& read) {
        const auto anchor = Anchor(cab.driver);
        Check(trial.Observe(pose, anchor, {}, now, {}, ds2::ArmView::Cab, lever.Follow(read, cab.driver, now)), "the driver has a pose");
        const auto& arm = trial.report().current->arms[1];
        Check(arm && arm->missed < .002f, "the arm reaches the lever");
        auto posed = pose;
        const auto& hand = arm->ik.hand;
        for (auto* at : {&posed.joints[5].model, &posed.hands[1]->index, &posed.hands[1]->middle, &posed.hands[1]->little}) *at = core::Apply(hand, *at);
        const auto grip = *ds2::AnimatedGrip(posed, anchor, 1);
        const auto into = [&](core::Vec3 v) { return anchor.right * v.x + anchor.up * v.y + anchor.back * v.z; };
        const auto turned = [&](core::Vec3 v) { return into(core::Rotate(grip.orientation, v)); };
        const auto& stick = cab.read.sample.stick;
        const auto joint = cab.driver.Point(stick.position), cap = cab.driver.Point(cab.cap);
        const auto shaft = (cap - joint) * (1 / core::Length(cap - joint));
        const auto left = cab.driver.Direction(stick.right) * -.86f + cab.driver.Direction(stick.forward) * .5f;
        return {core::Length(anchor.eyes + into(grip.position) + turned({-.025f, -.020f, .004f}) - (cap - shaft * .07f)),
                core::Dot(turned({0, 0, -1}), shaft), core::Dot(turned({-1, 0, 0}), left)};
    }
};

// Keep a closed hand on the lever even as the cab translates and tilts between frames.
void TheHandStaysOnTheLeverUnderWay() {
    for (const double hz : {30., 36., 60., 90., 120.}) {
        // The world can move on between the reading of the driver and that of the truck, and either can be ahead.
        for (const int apart : {-1, 0, 1}) {
            Driver player;
            double gone = 0, speed = 0;
            const auto truck = [&](double t, double metres, double pull) {
                const float at = static_cast<float>(t);
                const float heading = 60 + 25 * std::sin(.4f * at), slope = 14 * std::sin(1.1f * at);
                const float lean = pull > 0 ? 8.f : pull < 0 ? -9.f : 0, side = 8 * std::sin(.7f * at) + std::sin(40 * at);
                return Truck({-.87 * metres, .5 * metres, 5}, heading, slope, t < 1 ? 0 : lean, t < 1 ? 0 : side, .5f * std::sin(2 * at));
            };
            float off = 0, along = 1, palm = 1;
            for (int i = 0; i < 12 * static_cast<int>(hz); ++i) {
                const double t = i / hz, pull = t < 1 ? 0 : t < 6 ? 2.4 : speed > -3.8 ? -5 : 0;
                speed += pull / hz, gone += speed / hz;
                player.now = 1000 + static_cast<std::uint64_t>(t * 1000);
                // Only the controller steers: 12 cm to the side, and it drifts in height and depth. The game asks for it now and then.
                const float at = static_cast<float>(t);
                player.controller = decima::kCapFromDriver + core::Vec3{.12f * std::sin(2 * at), .08f * std::sin(3 * at), .10f * std::sin(5 * at)};
                player.input.lever = true;
                const float roll = Radians(15) * std::sin(at);
                player.input.grips[1]->orientation = {0, 0, std::sin(roll), std::cos(roll)};
                if (i % 3 == 0) player.Send();
                const auto drawn = truck(t, gone, pull), other = truck(t, gone + apart * speed / hz, pull);
                // The pose is being written during one reading in seven.
                const auto read = i % 7 == 3 ? std::nullopt : std::optional(other.read);
                // The lever itself still moves in the frame of a lost reading: at most 2 cm at 30 frames a second.
                const auto here = player.Look(drawn, read);
                if (t < .2) continue;  // the hand is on its way there
                if (read) off = std::max(off, here.off), along = std::min(along, here.along), palm = std::min(palm, here.palm);
                else Check(here.off < .025f, "a frame without a reading keeps the hand at the lever");
            }
            Check(off < .003f, "gas, brakes, reverse, slopes, bends and a steering hand leave the glove on the lever");
            Check(along > .998f && palm > .98f, "the thumb lies along the shaft and the palm is on it, whatever the controller does");
        }
    }
}

void OnlyTheHoldTakesTheHandFromTheController() {
    Driver player;
    const auto cab = Truck({}, 60, 0, 0, 0, 0);
    player.controller = decima::kCapFromDriver + core::Vec3{.10f, .05f, .08f};
    const auto away = [&](int frames = 8) {
        float metres = 0;
        while (frames--) {
            player.now += 16;
            player.Send();
            const auto glove = player.Look(cab, cab.read);
            Check(glove.off < .3f, "the hand goes there by the shortest way");
            metres = glove.off;
        }
        return metres;
    };
    // The index is off the trigger and the grip is loose, as while he rolls along.
    const auto closed = [&] {
        const auto& curl = player.trial.report().current->curls[1];
        return std::min({curl.index, curl.grip, curl.thumb});
    };
    player.input.curls[1] = {0, .3f, 0};
    const auto left = [&] { return *player.trial.report().current->grips[0]; };
    Check(away() > .1f && closed() < .1f, "a hand near the lever stays with its controller");
    const auto resting = left();
    player.input.lever = true;
    const float before = away(1);
    Check(before > .02f && before < .15f, "it goes to the lever in a moment, not in a frame");
    Check(away() < .002f && core::Length(left() - resting) < .0001f, "the hand that holds it is on it, and the other one is not moved");
    player.input.paused = 2;
    Check(away() < .002f, "a hand that the cameras lost stays on it");
    away(30);
    Check(closed() > .8f, "all its fingers are closed round the shaft");
    player.input.paused = 0;
    player.input.lever = false;
    Check(away() > .1f, "an opened hand is back at its controller in a moment");
    away(30);
    Check(closed() < .1f, "with its own fingers");
}

void AnotherCabHasNoLever() {
    using decima::kStickFromDriver;
    ds2::CabLever lever;
    const auto far = Truck({}, 0, 0, 0, 0, 0, kStickFromDriver + core::Vec3{0, .12f, 0});
    for (std::uint64_t now = 1000; now < 3000; now += 30)
        Check(!lever.Follow(far.read, far.driver, now), "a cab with its lever somewhere else is not the measured one");
    const auto cab = Truck({}, 0, 12, -6, 10, .3f);
    Check(lever.Follow(cab.read, cab.driver, 3000).has_value(), "on a slope, at a lean, it is known at once");
    Check(lever.Follow({}, cab.driver, 3400).has_value() && lever.Follow({}, cab.driver, 3500).has_value(), "through a short gap");
    Check(!lever.Follow({}, cab.driver, 3501), "but not for good");
    Check(lever.Follow(cab.read, cab.driver, 3600).has_value(), "and again with the next reading");
    // The map was open, or a frame took a second, and he is still under way: the truck is read a frame of travel ahead.
    const auto moving = Truck({}, 0, 0, 0, 0, 0, kStickFromDriver + core::Vec3{0, .28f, 0});
    Check(lever.Follow(moving.read, moving.driver, 6000).has_value(), "the truck he already drives is known after a long gap at speed");
    const auto second = Truck({}, 0, 0, 0, 0, 0, kStickFromDriver + core::Vec3{0, .28f, 0}, &second_truck);
    Check(!lever.Follow(second.read, second.driver, 6030), "another truck starts over");
    // A torn or absurd tilt does not take the cap out of the cab.
    auto odd = Truck({}, 0, 0, 0, 0, 0);
    const auto rest = lever.Follow(odd.read, odd.driver, 6060);
    std::swap(odd.read.sample.stick.up, odd.read.sample.stick.right);
    const auto kept = lever.Follow(odd.read, odd.driver, 6090);
    Check(rest && kept && core::Length(kept->cap - rest->cap) < .001f && core::Length(kept->up - rest->up) < .001f && core::Length(rest->cap - decima::kCapFromDriver) < .001f,
          "the last good tilt stands");
}

// What the headset writes is what the mod reads.
void ThePacketSaysSo() {
    core::GripSample sample{.time = 1010};
    sample.head = core::Pose{};
    sample.grips = {core::Pose{}, core::Pose{{}, {.3f, -.7f, -.3f}}};
    sample.curls[1] = {.25f, 1, 1};
    const auto read = [&] { return ds2::ParseArmPacket(core::ArmsRequest("7", sample).substr(std::strlen("arms sample "))); };
    Check(read() && !read()->lever, "a hand of its own");
    sample.lever = true;
    Check(read() && read()->lever && read()->grips[1]->position.x == .3f, "a hand on the lever");
    sample.paused = 2;
    sample.aim_right = core::Pose{};
    Check(read() && read()->lever && read()->paused == 2 && read()->aim_right, "beside a pause and an aim");
    sample.aim_right.reset();
    sample.paused = 0;
    sample.grips[1].reset();
    Check(read() && !read()->lever, "no hand is on it");
    const std::string head = "7 1010 0 0 0 0 0 0 1 ", hand = "0 0 0 0 0 0 1 0 0 0 ";
    for (const auto& bad : {head + hand + "lost lever", head + hand + hand + "lever lever", head + hand + hand + "lever pause 2"})
        Check(!ds2::ParseArmPacket(bad), "a malformed hold is refused whole");
}

}  // namespace

int main() {
    ThePacketSaysSo();
    TheHandStaysOnTheLeverUnderWay();
    OnlyTheHoldTakesTheHandFromTheController();
    AnotherCabHasNoLever();
}
