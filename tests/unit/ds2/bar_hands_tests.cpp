// The gloves that hold the motorcycle's handlebar are drawn as the game's own rider has them, in the same frame.
#include "ds2/bar_hands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "core/body_request.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "bar hands: %s\n", why);
    std::exit(1);
}

core::Quat About(core::Vec3 axis, float angle) {
    const auto v = axis * std::sin(angle / 2);
    return {v.x, v.y, v.z, std::cos(angle / 2)};
}

// A rider in the axes of his root. The bar turns about its own post, which leans back, and carries both fists.
struct Rider {
    decima::ArmPoseSample pose{{123, 16, {1, 2, 3, 6, 7, 8}}, {}};
    ds2::ArmAnchor anchor{{0, .10f, 1.05f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    decima::HandState held{};
    ds2::BarHands bars;
    ds2::ArmSampleTrial trial;
    ds2::ArmPacket input{};
    std::uint64_t now = 1000;

    Rider() {
        pose.spine = {core::Vec3{0, 0, .32f}, {0, 0, .38f}, {0, .02f, .44f}, {0, .04f, .50f}};
        held.action = 14;
        Turn(0, 0);
        Check(trial.Begin(now, 5, 5000), "start a pose lease");
        input.id = trial.id();
        input.head = core::Pose{};
        input.grips = {core::Pose{{}, {-.26f, -.40f, -.30f}}, core::Pose{{}, {.26f, -.40f, -.30f}}};
        input.curls = {core::HandCurl{.2f, 1, 1}, core::HandCurl{.2f, 1, 1}};
    }

    // The bar turned by one angle and the whole rider swaying by another.
    void Turn(float angle, float sway) {
        const core::Vec3 post{0, .40f, .55f};
        const auto turned = core::Multiply(About({1, 0, 0}, sway), About(core::Rotate(About({1, 0, 0}, .3f), {0, 0, 1}), angle));
        for (int side = 0; side != 2; ++side) {
            const float out = side ? 1.f : -1.f;
            const auto on_bar = [&](core::Vec3 local) { return post + core::Rotate(turned, local); };
            const auto wrist = on_bar({out * .28f, -.12f, .06f});
            pose.joints[side * 3].model = {out * .196f, .02f, .70f};
            pose.joints[side * 3 + 1].model = {out * .30f, .12f, .46f};
            pose.joints[side * 3 + 2].model = wrist;
            pose.hands[side] = decima::ArmPoseSample::Hand{on_bar({out * .25f, -.04f, .05f}), on_bar({out * .28f, -.035f, .055f}),
                                                           on_bar({out * .33f, -.045f, .045f}), {}};
        }
    }

    bool Frame(unsigned kept, int passed = 11) {
        now += passed;
        input.tick = now;
        input.bars = kept;
        Check(trial.Submit(input, now) == ds2::ArmPacketReply::Accepted, "accept a newer controller packet");
        return Draw();
    }
    bool Draw() {
        bars.Follow(pose, anchor, held, 181, now);
        return trial.Observe(pose, anchor, {true, true}, now, {}, ds2::ArmView::Vehicle, {}, bars.handles());
    }
    float Off(std::size_t side) const {
        const auto& arm = trial.report().current->arms[side];
        return arm ? core::Length(arm->ik.solved_wrist - pose.joints[side * 3 + 2].model) : INFINITY;
    }
    // How far the drawn hand is turned from the animation's, in radians.
    float Twist(std::size_t side) const {
        const auto turn = trial.report().current->arms[side]->ik.hand.rotation;
        return 2 * std::atan2(std::hypot(turn.x, turn.y, turn.z), std::abs(turn.w));
    }
};

// The controller goes its own way, the bar turns from lock to lock and the bike throws the rider about: each glove stays on its
// handle, to the millimetre, as the game has it there.
void BothHandsStayOnABarThatTurns() {
    for (const int hz : {30, 36, 60, 90, 120}) {
        Rider rider;
        for (int i = 0; i < 10; ++i) rider.Frame(3, 16);
        for (int i = 0; i < 6 * hz; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(hz);
            rider.Turn(.52f * std::sin(3 * t), .12f * std::sin(9 * t));
            for (std::size_t side = 0; side < 2; ++side) {
                rider.input.grips[side]->position.x = (side ? .26f : -.26f) + .10f * std::sin(5 * t);
                rider.input.grips[side]->position.y = -.40f + .12f * std::sin(4 * t);
                rider.input.grips[side]->orientation = About({0, 1, 0}, .6f * std::sin(2 * t));
            }
            // The controllers' packets come at their own pace, and the gloves are drawn in every frame.
            if (i % 3) {
                rider.now += 1000 / hz;
                Check(rider.Draw(), "a frame between two packets");
            } else Check(rider.Frame(3, 1000 / hz), "a frame");
            for (std::size_t side = 0; side < 2; ++side) {
                Check(rider.trial.on_bar(side), "the hand is on the bar");
                Check(rider.Off(side) < .001f, "the glove leaves a bar that turns");
                Check(rider.Twist(side) < .01f, "the glove turns on the handle");
            }
        }
    }
}

void OneHandDoesNotAskForTheOther() {
    for (const std::size_t side : {0u, 1u}) {
        Rider rider;
        for (int i = 0; i < 20; ++i) rider.Frame(1u << side);
        Check(rider.Off(side) < .001f && rider.trial.on_bar(side), "the hand that holds the bar is on it");
        Check(rider.Off(1 - side) > .03f && !rider.trial.on_bar(1 - side), "the other one is the player's");
    }
    Rider rider;
    for (int i = 0; i < 20; ++i) rider.Frame(0);
    Check(rider.Off(0) > .03f && rider.Off(1) > .03f, "a rider who holds nothing has both");
}

void TheHandGoesThereAndComesBackWithoutAJump() {
    Rider rider;
    for (int i = 0; i < 20; ++i) rider.Frame(0);
    const auto wrist = [&] { return rider.trial.report().current->arms[1]->ik.solved_wrist; };
    const auto own = wrist();
    auto last = own;
    float jump = 0;
    const auto run = [&](unsigned kept, int frames) {
        for (int i = 0; i < frames; ++i) {
            rider.Frame(kept);
            jump = std::max(jump, core::Length(wrist() - last));
            last = wrist();
        }
    };
    const float way = core::Length(own - rider.pose.joints[5].model);
    run(2, 12);
    Check(rider.Off(1) < .001f, "it is on the bar in an eighth of a second");
    run(0, 12);
    Check(core::Length(wrist() - own) < .001f, "and back at the controller as soon");
    Check(jump < .25f * way, "without a jump either way");
}

// Runs the hold with something in the hands, and says which handles there are.
void AHandWithSomethingInItHasNoHandle() {
    constexpr std::size_t kWeaponOut = 98;
    const auto handles = [](Rider& rider) { rider.Frame(3); return rider.bars.handles(); };
    Rider rider;
    Check(handles(rider)[0] && handles(rider)[1], "both of a rider with empty hands");
    rider.held.cargo[0] = true;
    Check(!handles(rider)[0] && handles(rider)[1] && !rider.trial.on_bar(0), "not of the hand that carries a piece");
    rider.held.cargo[0] = false;
    rider.held.flags[kWeaponOut / 32] |= 1u << (kWeaponOut % 32);
    Check(handles(rider)[0] && !handles(rider)[1], "a weapon takes the right hand, and the left one rides on");
    // A long weapon takes the left hand off the bar too.
    const auto riding = rider.pose;
    for (std::size_t joint : {3u}) rider.pose.joints[joint - 1].model = {.05f, .30f, .80f};
    rider.pose.hands[0] = decima::ArmPoseSample::Hand{{.05f, .38f, .81f}, {.05f, .39f, .80f}, {.05f, .37f, .76f}, {}};
    Check(!handles(rider)[0] && !handles(rider)[1], "or both");
    rider.pose = riding;
    rider.held.flags = {};
    Check(handles(rider)[0] && handles(rider)[1], "and they are there again when it is put away");
    for (int action : {1, 15}) {
        rider.held.action = action;
        Check(!handles(rider)[0] && !handles(rider)[1], "a player who does not ride has none");
    }
    rider.held.action = 14;
    for (const unsigned camera : {0u, 182u, 183u}) {
        rider.bars.Follow(rider.pose, rider.anchor, rider.held, camera, rider.now);
        Check(!rider.bars.handles()[0] && !rider.bars.handles()[1], "nor has a truck or a board");
    }
}

// The finger joints can be missing for a frame. That is no reason to drop the bar, and a longer gap is.
void AFrameWithoutFingersKeepsTheHandle() {
    Rider rider;
    for (int i = 0; i < 20; ++i) rider.Frame(3);
    const auto fingers = rider.pose.hands;
    rider.pose.hands = {};
    Check(rider.Frame(3) && rider.trial.on_bar(0) && rider.trial.on_bar(1), "a frame without fingers");
    for (int i = 0; i < 20; ++i) rider.Frame(3);
    Check(!rider.bars.handles()[0], "a rig without fingers has no handles");
    rider.pose.hands = fingers;
    for (int i = 0; i < 12; ++i) rider.Frame(3);
    Check(rider.Off(0) < .001f, "and the hand is back with them");
}

// The rows that tools/human_bike.py reads: one for each frame, and every number in its place even where no bar can be read.
void TheReportHasARowForEveryFrame() {
    Rider rider;
    const decima::BodyFrame root{{100, 200, 30}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};
    for (int i = 0; i < 70; ++i) {
        rider.Frame(i < 40 ? 3 : 1);
        ds2::NoteBars(rider.now, root, rider.pose, rider.anchor, rider.bars.handles(), rider.trial);
    }
    const auto first = ds2::BarFrames(0), rest = ds2::BarFrames(60);
    const auto rows = [](const std::string& text) { return std::ranges::count(text, '[') - 1; };
    Check(rows(first) == 60 && rows(rest) == 10 && rows(ds2::BarFrames(70)) == 0, "sixty at once, then the others");
    Check(rest.find("\"count\": 70") != std::string::npos && rest.find("[61,") != std::string::npos, "each with its number");
    std::vector<std::string> fields;
    const auto row = rest.substr(rest.rfind('[') + 1, rest.rfind("]]") - rest.rfind('[') - 1);
    for (std::size_t at = 0, end = 0; end != std::string::npos; at = end + 1) fields.push_back(row.substr(at, (end = row.find(',', at)) - at));
    Check(fields.size() == 66, "a row has 66 numbers");
    const auto is = [&](std::size_t at, float value) { return std::abs(std::stof(fields[at]) - value) < .0002f; };
    Check(is(2, 100) && is(5, -1) && is(10, 1) && std::ranges::count(fields, "null") == 27, "the root, and a bar that nothing reads");
    const auto palm = rider.bars.handles()[0]->position;  // the anchor of this rider looks along the root's own axes
    Check(is(38, palm.x) && is(39, .10f - palm.z) && is(40, 1.05f + palm.y), "the left palm in the axes of the root");
    Check(is(47, 0) && fields[48] == "1" && !is(58, 0) && fields[59] == "0", "the left hand kept, the right one its own");
    Check(is(60, 0) && is(61, .10f) && is(62, 1.05f) && is(64, -1), "the eyes and the way behind them");
    const auto summary = ds2::BarSummary();
    Check(summary.find("\"frames\": 70") != std::string::npos && summary.find("\"left_kept\": 70") != std::string::npos, "and the ride in short");
}

void ThePacketAndTheReplyAgree() {
    core::GripSample sample{.time = 1010};
    sample.head = core::Pose{};
    sample.grips = {core::Pose{}, core::Pose{{}, {.3f, -.7f, -.3f}}};
    const auto read = [&] { return ds2::ParseArmPacket(core::ArmsRequest("7", sample).substr(std::strlen("arms sample "))); };
    Check(read() && !read()->bars, "hands of their own");
    for (const unsigned hands : {1u, 2u, 3u}) {
        sample.bars = hands;
        Check(read() && read()->bars == hands && !read()->lever, "hands on the bar");
    }
    sample.paused = 3;
    sample.aim_right = core::Pose{};
    Check(read() && read()->bars == 3 && read()->paused == 3 && read()->aim_right, "beside a pause and an aim");
    sample.floor = 1.65f;
    Check(read() && read()->floor == 1.65f && read()->paused == 3 && read()->bars == 3, "and the height of the eyes over his floor");
    sample.floor.reset();
    sample.aim_right.reset();
    sample.paused = 0;
    sample.grips[0].reset();
    Check(read() && read()->bars == 2, "a hand that is not there is not on it");
    const std::string head = "7 1010 0 0 0 0 0 0 1 ", hand = "0 0 0 0 0 0 1 0 0 0 ";
    for (const auto& bad : {head + hand + "lost bars 2", head + "lost " + hand + "bars 3", head + hand + hand + "bars 0",
                            head + hand + hand + "bars 4", head + hand + hand + "floor 0", head + hand + hand + "floor", head + hand + hand + "bars", head + hand + hand + "lever bars 1"})
        Check(!ds2::ParseArmPacket(bad), "a malformed hold is refused whole");

    const auto reply = [](unsigned camera, const ds2::Handles& handles) {
        core::Json json;
        json.Add("ok", true).Add("weapon", false).Add("vehicle", true);
        ds2::SayRide(json, camera, core::Vec3{.27f, -.7f, -.25f}, handles);
        return json.Text();
    };
    const ds2::Handles both{core::Pose{{}, {-.31f, -.42f, -.37f}}, core::Pose{{}, {.33f, -.41f, -.36f}}};
    const auto places = core::Handlebar(reply(181, both));
    Check(places && (*places)[0] && (*places)[1] && (*places)[0]->x == -.31f && (*places)[1]->z == -.36f, "the handles arrive");
    const auto one = core::Handlebar(reply(181, {std::nullopt, both[1]}));
    Check(one && !(*one)[0] && (*one)[1], "and so does a hand that has none");
    Check(core::MotorcycleRide(reply(181, both)) && !core::TruckHandle(reply(181, both)), "a bike has no lever");
    Check(core::TruckRide(reply(182, both)) && core::TruckHandle(reply(182, both)) && !core::Handlebar(reply(182, both)), "a truck no handlebar");
    Check(core::WheeledRide(reply(0, both)) && !core::MotorcycleRide(reply(0, both)) && !core::Handlebar(reply(0, both)),
          "a ride that is not named yet has neither");
    for (const char* bad : {R"({"ok": true, "vehicle": true, "board": false, "motorcycle": true})",
                            R"({"ok": true, "vehicle": true, "board": false, "motorcycle": true, "left_handle": [1,2], "right_handle": null})",
                            R"({"ok": true, "vehicle": true, "board": false, "motorcycle": true, "left_handle": [1,2,30], "right_handle": null})"})
        Check(!core::Handlebar(bad), "a reply that does not say it whole says nothing");
}

}  // namespace

int main() {
    BothHandsStayOnABarThatTurns();
    OneHandDoesNotAskForTheOther();
    TheHandGoesThereAndComesBackWithoutAJump();
    AHandWithSomethingInItHasNoHandle();
    AFrameWithoutFingersKeepsTheHandle();
    TheReportHasARowForEveryFrame();
    ThePacketAndTheReplyAgree();
}
