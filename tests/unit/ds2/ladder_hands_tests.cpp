// The gloves that hold a ladder stay on their rung or rail, while the player climbs and whatever the controllers do.
#include "ds2/ladder_hands.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>

#include "core/body_request.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ladder hands: %s\n", why);
    std::exit(1);
}

core::Quat About(core::Vec3 axis, float angle) {
    const auto v = axis * std::sin(angle / 2);
    return {v.x, v.y, v.z, std::cos(angle / 2)};
}

// Where the bars are, against where the game aims the bone of a hand: metres up the ladder, and off it.
constexpr float kUp = .143f, kOff = .048f;
// How the bar lies in the palm of the animation, against the same place.
struct Palm {
    float up = kUp, off = kOff;
};

// A player on an upright ladder, somewhere in the world and facing somewhere. The model has X to the right, Y ahead and Z up.
struct Climber {
    static constexpr float kFoot = -5, kAhead = .34f, kRung = .28f;  // of the ladder in the model, when the player has not moved
    decima::ArmPoseSample pose{{123, 16, {1, 2, 3, 6, 7, 8}}, {}};
    ds2::ArmAnchor anchor{{0, .10f, 1.05f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    decima::BodyFrame root{};
    decima::LadderPlace ladder{};
    ds2::LadderHands hands;
    ds2::ArmSampleTrial trial;
    ds2::ArmPacket input{};
    std::uint64_t now = 1000;
    std::array<double, 3> start{1520.25, -340.5, 31.125};

    // `faces` is where the player looks. The game may name the rungs' own direction from the other side of the ladder.
    explicit Climber(float faces = .7f, bool from_behind = false) {
        const auto turn = About({0, 0, 1}, faces);
        root = {start, core::Rotate(turn, {1, 0, 0}), core::Rotate(turn, {0, 1, 0}), {0, 0, 1}};
        const auto foot = root.forward * kAhead + root.up * kFoot;
        const float side = from_behind ? -1.f : 1.f;
        ladder.frame = {{start[0] + foot.x, start[1] + foot.y, start[2] + foot.z}, root.right * side, root.forward * side, root.up};
        ladder.width = .44f;
        ladder.length = 9;
        ladder.rung = kRung;
        pose.spine = {core::Vec3{0, 0, .32f}, {0, 0, .38f}, {0, .02f, .44f}, {0, .04f, .50f}};
        Animate(0, {});
        Animate(1, {});
        Check(trial.Begin(now, 5, 5000), "start a pose lease");
        input.id = trial.id();
        input.head = core::Pose{};
        input.grips = {core::Pose{{}, {-.20f, -.40f, -.25f}}, core::Pose{{}, {.20f, -.40f, -.25f}}};
        input.curls = {core::HandCurl{.2f, 1, 1}, core::HandCurl{.2f, 1, 1}};
    }

    core::Vec3 InModel(core::Vec3 eyes) const { return anchor.eyes + anchor.right * eyes.x + anchor.up * eyes.y + anchor.back * eyes.z; }
    // A place on the ladder: metres above its foot, to the right of the player, and towards them.
    core::Vec3 OnLadder(float along, float right, float out = 0) const {
        const auto foot = root.Point(ladder.frame.position);
        return foot + core::Vec3{right, -out, along};
    }

    // The animation's hand closed round the rung above or below the chest, knuckles up and the thumb inward.
    void Animate(std::size_t side, Palm palm) {
        const float out = side ? 1.f : -1.f;
        const auto bar = OnLadder(kRung + .25f * (side ? 21.f : 22.f) + palm.up, out * .12f, palm.off);
        const core::Vec3 fingers{0, .8f, .6f}, thumb{-out, 0, 0};
        const auto put = [&](core::Vec3 wrist) {
            pose.joints[side * 3 + 2].model = wrist;
            const auto middle = wrist + fingers * .10f;
            pose.hands[side] = decima::ArmPoseSample::Hand{middle + thumb * .03f, middle, middle - thumb * .04f, {}};
        };
        put({});
        put(bar - InModel(ds2::AnimatedGrip(pose, anchor, side)->position));
        // An elbow that hangs, with both parts of the arm as long as they always are.
        const core::Vec3 shoulder{out * .196f, .02f, .70f};
        const auto arm = pose.joints[side * 3 + 2].model - shoulder;
        const float length = core::Length(arm);
        const auto along = arm * (1 / length);
        auto down = core::Vec3{0, 0, -1} + along * along.z;
        down = down * (1 / core::Length(down));
        pose.joints[side * 3].model = shoulder;
        pose.joints[side * 3 + 1].model = shoulder + arm * .5f + down * std::sqrt(std::max(0.f, .28f * .28f - length * length / 4));
    }

    // The body goes up the ladder, and sways on it.
    void Climb(float up, float sway = 0) {
        const auto aside = root.right * sway;
        root.position = {start[0] + aside.x, start[1] + aside.y, start[2] + aside.z + up};
    }

    bool Frame(int passed = 11) {
        now += passed;
        input.tick = now;
        Check(trial.Submit(input, now) == ds2::ArmPacketReply::Accepted, "accept a newer controller packet");
        return Draw();
    }
    bool Draw() {
        hands.Follow(ladder, anchor, root, trial, now);
        return trial.Observe(pose, anchor, {}, now, {}, ds2::ArmView::OnFoot, {}, hands.handles());
    }

    // Where the palm of the drawn hand is, and where its thumb points, in the model.
    core::Vec3 DrawnPalm(std::size_t side) const {
        const auto& arm = trial.report().current->arms[side];
        if (!arm) return {INFINITY, 0, 0};
        const auto palm = InModel(ds2::AnimatedGrip(pose, anchor, side)->position) - pose.joints[side * 3 + 2].model;
        return arm->ik.solved_wrist + core::Rotate(arm->ik.hand.rotation, palm);
    }
    core::Vec3 DrawnThumb(std::size_t side) const {
        return core::Rotate(trial.report().current->arms[side]->ik.hand.rotation, {side ? -1.f : 1.f, 0, 0});
    }
    core::Vec3 HandlePalm(std::size_t side) const { return InModel(hands.handles()[side]->position); }
};

// The body climbs a whole rung and sways, and the controllers go their own way: each glove stays where it took hold.
void TheGloveStaysWhereItHolds() {
    for (const bool from_behind : {false, true}) {
        for (const float faces : {.7f, -2.6f}) {
            Climber p(faces, from_behind);
            const float across = from_behind ? -1.f : 1.f;
            const float rung = Climber::kRung + .25f * 22 + kUp, rail = 5.85f;
            p.input.ladder = {core::LadderHold{false, rung, -.13f * across, from_behind ? -1 : 1}, core::LadderHold{true, rail, .22f * across, 1}};
            for (int i = 0; i < 20; ++i) p.Frame();
            for (int i = 0; i < 200; ++i) {
                const float t = static_cast<float>(i) / 200;
                p.Climb(.20f * t, .02f * std::sin(20 * t));
                for (std::size_t side = 0; side < 2; ++side) {
                    p.input.grips[side]->position.y = -.40f + .15f * std::sin(9 * t);
                    p.input.grips[side]->orientation = About({0, 1, 0}, .4f * std::sin(7 * t));
                }
                // The controllers' packets come at their own pace, and the gloves are drawn in every frame.
                if (i % 3) {
                    p.now += 11;
                    Check(p.Draw(), "a frame between two packets");
                } else Check(p.Frame(), "a frame");
                const std::array bars{p.OnLadder(rung, -.13f, kOff), p.OnLadder(rail, .22f, kOff)};
                for (std::size_t side = 0; side < 2; ++side) {
                    Check(p.hands.handles()[side].has_value(), "a hand that holds has its place");
                    Check(core::Length(p.HandlePalm(side) - bars[side]) < .002f, "which stays on the ladder");
                    Check(core::Length(p.DrawnPalm(side) - bars[side]) < .005f, "the glove leaves its place on the ladder");
                }
                Check(p.DrawnThumb(0).x > .999f, "the rung runs through the left fist, with the thumb inward");
                Check(p.DrawnThumb(1).z > .999f, "and the rail through the right one, with the thumb up");
            }
        }
    }
}

// Where the bars are was measured in pictures. The palms of the animation are up to 8 cm from there.
void TheAnimationDoesNotMoveTheBars() {
    for (const Palm palm : {Palm{}, Palm{.19f, .12f}, Palm{.10f, .12f}}) {
        Climber p;
        p.Animate(0, palm);
        p.Animate(1, palm);
        for (int i = 0; i < 40; ++i) p.Frame();
        Check(std::abs(p.hands.spot()->first - .173f) < .001f, "the height of the first rung");
        Check(std::abs(p.hands.spot()->foot.z - (.10f - Climber::kAhead + kOff)) < .001f, "and how deep they are");
    }
}

// He put his ladder up from below, and the closed gloves lay between two rungs. It stands on its other end there, and is 9.7 m long:
// the rungs that are 0.423 m from one end are 9.277 m from the other one.
void TheOtherEndOfTheLadderIsDown() {
    Climber p;
    p.ladder.width = .233f;
    p.ladder.length = 9.7f;
    p.Frame();
    Check(std::abs(p.hands.spot()->first - .173f) < .001f, "the end where the rungs were measured");
    p.ladder.stands = -1;
    p.Frame();
    Check(std::abs(p.hands.spot()->first - .027f) < .001f, "from the other end the same rungs are somewhere else");
    // In his video the knuckles were 10 cm under a rung, and 15 cm over the next one.
    const auto taken = core::TakeLadder(*p.hands.spot(), core::Pose{About({0, 1, 0}, 1.5708f), p.hands.spot()->At(5.673f, .05f)}, 1);
    Check(taken && !taken->rail && std::abs(taken->along - 5.777f) < .001f, "the hand that was in the air is on the bar above it");
    p.input.ladder[1] = taken;
    for (int i = 0; i < 40; ++i) p.Frame();
    Check(core::Length(p.DrawnPalm(1) - p.OnLadder(9.7f - (Climber::kRung + kUp) - .25f * 14, .05f, kOff)) < .005f, "and the glove is drawn round it");
    p.ladder.width = 0;
    p.Frame();
    Check(std::abs(p.hands.spot()->first - .173f) < .001f, "nothing is known of the ends of another ladder");
}

void TheHandGoesThereAndComesBackWithoutAJump() {
    Climber p;
    const core::LadderHold hold{false, Climber::kRung + .25f * 22 + kUp, .10f, -1};
    core::Vec3 last;
    float jump = 0;
    const auto run = [&](bool holds, int frames) {
        p.input.ladder[1] = holds ? std::optional(hold) : std::nullopt;
        for (int i = 0; i < frames; ++i) {
            p.Frame();
            jump = std::max(jump, core::Length(p.DrawnPalm(1) - last));
            last = p.DrawnPalm(1);
        }
    };
    run(false, 30);
    const auto own = last;
    jump = 0;
    const auto bar = p.OnLadder(hold.along, hold.aside, kOff);
    const float way = core::Length(bar - own);
    Check(way > .05f, "the controller is somewhere else");
    run(true, 12);
    Check(core::Length(last - bar) < .005f, "the glove is on the rung in an eighth of a second");
    run(false, 30);
    Check(core::Length(last - own) < .002f && !p.hands.handles()[1], "and back at the controller soon after the hand opens");
    Check(jump < .3f * way, "without a jump either way");
}

void AwayFromTheLadder() {
    Climber p;
    p.input.ladder[0] = core::LadderHold{false, 5.59f, -.10f, 1};
    p.Frame();
    Check(p.hands.handles()[0] && !p.hands.handles()[1], "only a hand that holds has a place");
    p.hands.Follow({}, p.anchor, p.root, p.trial, p.now);
    Check(!p.hands.handles()[0] && !p.hands.spot(), "no ladder, no place");
    p.Frame();
    p.hands.Follow(p.ladder, p.anchor, {}, p.trial, p.now);
    Check(!p.hands.handles()[0] && !p.hands.spot(), "nor without the player's body");
    Check(!ds2::PlayersLadder(0, {}) && !ds2::PlayersLadder(0, decima::HandState{}), "nor off a ladder");
}

void TheReplyAndThePacketAgree() {
    Climber p(.7f, true);
    p.Climb(.1f);
    p.Frame();
    const auto reply = [&](std::uint64_t now) {
        core::Json json;
        json.Add("ok", true).Add("weapon", false).Add("vehicle", false);
        p.hands.Say(json, now);
        return json.Text();
    };
    const auto read = core::LadderAt(reply(p.now));
    const auto& spot = *p.hands.spot();
    Check(read && core::Length(read->foot - spot.foot) < .001f && core::Length(read->across - spot.across) < .001f &&
              core::Length(read->up - spot.up) < .001f && std::abs(read->first - spot.first) < .001f && read->top == 9 &&
              std::abs(read->width - .44f) < .001f && std::abs(read->body - 5.1f) < .001f,
          "the session gets the ladder as it is, and how far up it the player is");
    Check(core::LadderActive(reply(p.now + 201)) && !core::LadderAt(reply(p.now + 201)), "an old place is not said");

    core::GripSample sample{.time = 1010};
    sample.head = core::Pose{};
    sample.grips = {core::Pose{}, core::Pose{{}, {.3f, -.7f, -.3f}}};
    const auto packet = [&] { return ds2::ParseArmPacket(core::ArmsRequest("7", sample).substr(std::strlen("arms sample "))); };
    Check(packet() && !packet()->ladder[0] && !packet()->ladder[1], "hands of their own");
    sample.ladder[1] = core::LadderHold{false, 5.53f, -.125f, -1};
    Check(packet() && !packet()->ladder[0] && packet()->ladder[1] && !packet()->ladder[1]->rail && packet()->ladder[1]->along == 5.53f &&
              packet()->ladder[1]->aside == -.125f && packet()->ladder[1]->way == -1, "one on a rung");
    sample.ladder[0] = core::LadderHold{true, 1.25f, .22f, 1};
    sample.paused = 1;
    sample.aim_right = core::Pose{};
    Check(packet() && packet()->ladder[0] && packet()->ladder[0]->rail && packet()->ladder[0]->way == 1 && packet()->ladder[1] &&
              packet()->paused == 1 && packet()->aim_right, "and one on a rail, beside a pause and an aim");
    sample.grips[0].reset();
    sample.paused = 0;
    Check(packet() && !packet()->ladder[0] && packet()->ladder[1], "a hand that is not there is not on it");
    const std::string head = "7 1010 0 0 0 0 0 0 1 ", hand = "0 0 0 0 0 0 1 0 0 0 ";
    for (const auto& bad : {head + hand + hand + "ladder", head + hand + hand + "ladder lost lost", head + hand + hand + "ladder rung 1 0 1",
                            head + hand + hand + "ladder rung 1 0 2 lost", head + hand + hand + "ladder step 1 0 1 lost",
                            head + hand + hand + "ladder rung nan 0 1 lost", head + hand + hand + "ladder rung 1 5 1 lost",
                            head + hand + hand + "bars 1 ladder rung 1 0 1 lost", head + hand + "lost ladder lost rung 1 0 1"})
        Check(!ds2::ParseArmPacket(bad), "a malformed hold is refused whole");
}

}  // namespace

int main() {
    TheGloveStaysWhereItHolds();
    TheAnimationDoesNotMoveTheBars();
    TheOtherEndOfTheLadderIsDown();
    TheHandGoesThereAndComesBackWithoutAJump();
    AwayFromTheLadder();
    TheReplyAndThePacketAgree();
}
