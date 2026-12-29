// A thumb held up for a like: the word of the hands' packet, and the fingers that come of it.
#include "ds2/arm_sample_trial.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/body_request.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "thumb hands: %s\n", why);
    std::exit(1);
}

void TheWord() {
    core::GripSample sample{.time = 1010};
    sample.head = core::Pose{};
    sample.grips = {core::Pose{}, core::Pose{{}, {.2f, -.2f, -.4f}}};
    const auto read = [&] { return ds2::ParseArmPacket(core::ArmsRequest("7", sample).substr(std::strlen("arms sample "))); };
    Check(read() && !read()->raised, "nobody raises a thumb by himself");
    for (const unsigned hands : {1u, 2u, 3u}) {
        sample.raised = hands;
        Check(read() && read()->raised == hands, "each hand has its own");
    }
    sample.magazine = true;
    sample.aim_right = core::Pose{};
    Check(read() && read()->raised == 3 && read()->magazine && read()->aim_right, "beside the other words");
    sample.straps = 1;
    Check(read() && read()->raised == 2 && read()->straps == 1, "a hand on a strap raises none");
    sample.straps = 0;
    sample.bars = 2;
    Check(read() && read()->raised == 1, "nor one on an edge");
    sample.bars = 0;
    sample.grips[1].reset();
    sample.aim_right.reset();
    Check(read() && read()->raised == 1, "nor one that is not there");
    const std::string head = "7 1010 0 0 0 0 0 0 1 ", hand = "0 0 0 0 0 0 1 0 0 0 ";
    Check(ds2::ParseArmPacket(head + hand + hand + "raised 3").has_value(), "the word as it goes over");
    for (const auto& bad : {head + hand + "lost raised 2", head + hand + hand + "raised 0", head + hand + hand + "raised 4", head + hand + hand + "raised",
                            head + hand + hand + "straps 1 raised 1"})
        Check(!ds2::ParseArmPacket(bad), "a malformed one is refused whole");
}

void TheFingers() {
    decima::ArmPoseSample pose{{123, 16, {1, 2, 3, 6, 7, 8}}, {}};
    pose.spine = {core::Vec3{0, 0, 1}, {0, 0, 1.08f}, {0, 0, 1.16f}, {0, 0, 1.24f}};
    for (int side = 0; side != 2; ++side) {
        const float x = side ? .18f : -.18f;
        pose.joints[side * 3].model = {x, 0, 1.30f};
        pose.joints[side * 3 + 1].model = {x, 0, 1.02f};
        pose.joints[side * 3 + 2].model = {x, .24f, 1.02f};
    }
    const ds2::ArmAnchor anchor{{0, .1f, 1.6f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    ds2::ArmSampleTrial trial;
    Check(trial.Begin(1000, 5, 5000), "start a pose lease");
    ds2::ArmPacket input{};
    input.id = trial.id();
    input.tick = 1000;
    input.head = core::Pose{};
    input.grips = {core::Pose{{}, {-.2f, -.24f, -.36f}}, core::Pose{{}, {.2f, -.24f, -.36f}}};
    input.curls[1] = {0, 1, 0};  // as his controller reports it: the index finger would point
    const auto frames = [&](int count) {
        for (int i = 0; i != count; ++i) {
            input.tick += 10;
            Check(trial.Submit(input, input.tick) == ds2::ArmPacketReply::Accepted && trial.Observe(pose, anchor, {}, input.tick), "a frame");
        }
        return trial.report().current->curls;
    };
    input.raised = 2;
    const auto up = frames(60);
    Check(up[1].index > .95f && up[1].grip > .95f && up[1].thumb < -.95f, "a fist with its thumb up");
    Check(up[0].thumb == 0 && up[0].grip == 0, "and the other hand as it was");
    Check(trial.grip_input()[1].index == 0 && trial.grip_input()[1].thumb == 0, "no trigger is read from that");
    input.raised = 0;
    const auto down = frames(60);
    Check(down[1].index < .05f && down[1].thumb > -.05f, "the fingers are his again after it");
}

}  // namespace

int main() {
    TheWord();
    TheFingers();
    std::puts("thumb hands: ok");
}
