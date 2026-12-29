// A glove on a strap lies as the animation has that hand, on the chest as it is drawn, whatever the controller does.
#include "ds2/strap_hands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/body_request.h"
#include "ds2/arm_sample_trial.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "strap hands: %s\n", why);
    std::exit(1);
}

core::Quat About(core::Vec3 axis, float angle) {
    const auto v = axis * std::sin(angle / 2);
    return {v.x, v.y, v.z, std::cos(angle / 2)};
}

struct Porter {
    decima::ArmPoseSample pose{{123, 16, {1, 2, 3, 6, 7, 8}}, {}};
    ds2::ArmAnchor anchor{{0, .1f, 1.6f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    ds2::ArmSampleTrial trial;
    ds2::ArmPacket input{};
    std::array<core::Vec3, 2> last{};
    float jump = 0;

    Porter() {
        pose.spine = {core::Vec3{0, 0, 1}, {0, 0, 1.08f}, {0, 0, 1.16f}, {0, 0, 1.24f}};
        Hands(1);
        Check(trial.Begin(1000, 5, 5000), "start a pose lease");
        input.id = trial.id();
        input.tick = 1000;
        input.head = core::Pose{};
        for (std::size_t side = 0; side < 2; ++side) input.curls[side] = {0, 1, 1};
        Reach({.12f, -.26f, -.02f});
        for (int i = 0; i < 30; ++i) Frame(0);
        jump = 0;
    }
    // Both hands of the animation, from beside the thighs (0) to the straps (1).
    void Hands(float up) {
        for (int side = 0; side != 2; ++side) {
            const float out = side ? 1.f : -1.f;
            const auto at = [&](core::Vec3 down, core::Vec3 strap) {
                const auto v = down + (strap - down) * up;
                return core::Vec3{out * v.x, v.y, v.z};
            };
            pose.joints[side * 3].model = {out * .18f, 0, 1.34f};
            pose.joints[side * 3 + 1].model = at({.22f, .02f, 1.08f}, {.27f, .06f, 1.10f});
            const auto wrist = at({.24f, .06f, .92f}, {.15f, .20f, 1.23f});
            const auto fingers = at({0, .02f, -.09f}, {-.05f, -.03f, .07f}), across = at({-.01f, .035f, 0}, {.03f, .01f, .02f});
            pose.joints[side * 3 + 2].model = wrist;
            pose.hands[side] = decima::ArmPoseSample::Hand{wrist + fingers + across, wrist + fingers, wrist + fingers - across, {}};
        }
    }
    void Reach(core::Vec3 at, core::Quat turned = {}) {
        for (std::size_t side = 0; side < 2; ++side) input.grips[side] = core::Pose{turned, {side ? at.x : -at.x, at.y, at.z}};
    }
    void Frame(unsigned straps, ds2::ArmView view = ds2::ArmView::OnFoot, unsigned bars = 0) {
        input.tick += 11;
        input.straps = straps;
        input.bars = bars;
        Check(trial.Submit(input, input.tick) == ds2::ArmPacketReply::Accepted, "accept a newer controller packet");
        Check(trial.Observe(pose, anchor, {(straps & 1) != 0, (straps & 2) != 0}, input.tick, {}, view), "pose the arms");
        for (std::size_t side = 0; side < 2; ++side) {
            jump = std::max(jump, core::Length(Wrist(side) - last[side]));
            last[side] = Wrist(side);
        }
    }
    core::Vec3 Wrist(std::size_t side) const { return trial.report().current->arms[side]->ik.solved_wrist; }
    // Metres from the drawn wrist to the animation's, once the chest that is drawn carries it.
    float Off(std::size_t side) const {
        const auto& current = *trial.report().current;
        auto wrist = pose.joints[side * 3 + 2].model;
        if (current.lift) wrist = ds2::Lifted(pose, *current.lift).joints[side * 3 + 2].model;
        return core::Length(Wrist(side) - core::Apply(current.torso->spine.back(), wrist));
    }
};

void TheGlovesStay() {
    Porter p;
    Check(p.Off(0) > .03f && p.Off(1) > .03f, "hands of his own are not on the straps yet");
    for (int i = 0; i < 40; ++i) p.Frame(3);
    Check(p.Off(0) < .002f && p.Off(1) < .002f, "both gloves lie on the straps as the animation has them");
    p.jump = 0;
    for (int i = 0; i < 400; ++i) {
        const float t = static_cast<float>(i) * .011f;
        p.Reach({.25f + .2f * std::sin(5 * t), -.30f + .15f * std::cos(4 * t), -.20f + .2f * std::cos(7 * t)}, About({0, 1, 0}, std::sin(3 * t)));
        p.Frame(3);
        Check(p.Off(0) < .002f && p.Off(1) < .002f, "wherever the controllers go");
    }
    Check(p.jump < .001f, "and they are as still as the chest");
    // He leans and turns his head, and the animation breathes: the gloves go along with the chest.
    for (int i = 0; i < 300; ++i) {
        const float t = static_cast<float>(i) * .011f;
        p.input.head = core::Pose{About({1, 0, 0}, -.4f * std::sin(t)), {.12f * std::sin(2 * t), 0, -.08f * std::sin(t)}};
        p.Hands(1 + .05f * std::sin(4 * t));
        p.Frame(3);
        Check(p.Off(0) < .012f && p.Off(1) < .012f, "on the chest of somebody who leans");
    }
}

void OneHandIsNotTheOther() {
    for (const std::size_t side : {0u, 1u}) {
        Porter p;
        for (int i = 0; i < 40; ++i) p.Frame(1u << side);
        Check(p.Off(side) < .002f && p.Off(1 - side) > .03f, "only the hand that holds is on its strap");
    }
}

// The animation needs a fifth of a second to bring its hands up, and longer to take them down.
void NothingJumps() {
    Porter p;
    p.Hands(0);
    for (int i = 0; i < 5; ++i) p.Frame(0);
    const auto closed = p.Wrist(0);
    p.jump = 0;
    for (int i = 0; i < 8; ++i) p.Reach({.12f + .008f * static_cast<float>(i), -.26f - .008f * static_cast<float>(i), -.02f}), p.Frame(3);
    Check(core::Length(p.Wrist(0) - closed) < .03f, "until the animation's hands are up, a glove stays where it closed");
    for (int i = 0; i < 18; ++i) p.Hands(static_cast<float>(i) / 17), p.Frame(3);
    for (int i = 0; i < 20; ++i) p.Frame(3);
    Check(p.Off(0) < .002f && p.jump < .03f, "and goes to the strap from there without a jump");
    const auto strap = p.Wrist(0);
    for (int i = 17; i >= 0; --i) p.Hands(static_cast<float>(i) / 17), p.Frame(3);
    Check(core::Length(p.Wrist(0) - strap) < .13f && p.Wrist(0).z > 1.1f, "an animation that lowers its hands does not take the gloves along");
    p.Hands(1);
    for (int i = 0; i < 30; ++i) p.Frame(3);
    p.jump = 0;
    const float way = core::Length(p.Wrist(0) - closed);
    for (int i = 0; i < 4; ++i) p.Frame(0);
    p.Frame(3);
    for (int i = 0; i < 30; ++i) p.Frame(3);
    Check(p.jump < .5f * way + .05f && p.Off(0) < .002f, "a gap in the hold is no jump either");
    for (int i = 0; i < 30; ++i) p.Frame(0);
    Check(p.jump < .10f && p.Off(0) > .10f, "and a hand that opens is back at its controller in a moment");
}

void NotOnARide() {
    Porter p;
    for (int i = 0; i < 40; ++i) p.Frame(3, ds2::ArmView::Vehicle);
    Check(p.Off(0) > .02f, "somebody who drives has no strap in his hand");
}

void TheWords() {
    core::GripSample sample{.time = 1010};
    sample.head = core::Pose{};
    sample.grips = {core::Pose{}, core::Pose{{}, {.3f, -.7f, -.3f}}};
    const auto read = [&] { return ds2::ParseArmPacket(core::ArmsRequest("7", sample).substr(std::strlen("arms sample "))); };
    for (const unsigned hands : {1u, 2u, 3u}) {
        sample.straps = hands;
        Check(read() && read()->straps == hands && !read()->bars, "hands on the straps");
    }
    sample.paused = 3;
    sample.aim_right = core::Pose{};
    Check(read() && read()->straps == 3 && read()->paused == 3 && read()->aim_right, "beside the other words");
    sample.bars = 1;
    Check(read() && read()->straps == 2 && read()->bars == 1, "a hand on an edge is on no strap");
    sample.bars = 0;
    sample.ladder[0] = core::LadderHold{};
    Check(read() && !read()->straps, "nor is one on a ladder");
    sample.ladder = {};
    sample.paused = 0;
    sample.grips[0].reset();
    Check(read() && read()->straps == 2, "nor one that is not there");
    const std::string head = "7 1010 0 0 0 0 0 0 1 ", hand = "0 0 0 0 0 0 1 0 0 0 ";
    for (const auto& bad : {head + hand + "lost straps 2", head + hand + hand + "straps 0", head + hand + hand + "straps 4", head + hand + hand + "straps",
                            head + hand + hand + "bars 1 straps 3", head + hand + hand + "lever straps 1"})
        Check(!ds2::ParseArmPacket(bad), "a malformed hold is refused whole");
}

}  // namespace

int main() {
    TheGlovesStay();
    OneHandIsNotTheOther();
    NothingJumps();
    NotOnARide();
    TheWords();
    std::puts("strap hands: ok");
}
