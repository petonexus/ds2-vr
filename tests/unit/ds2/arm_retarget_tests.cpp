#include "ds2/arm_retarget.h"

#include <cmath>
#include <cstdlib>
#include <limits>

#include "core/stance.h"

namespace {
using namespace ds2;
using core::Vec3;

constexpr float kUpper = 0.284f;
constexpr float kForearm = 0.2416f;
constexpr float kPalm = 0.08f;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "arm retarget: %s\n", why);
    std::exit(1);
}

bool Near(Vec3 a, Vec3 b) { return core::Length(a - b) < 0.00002f; }

Vec3 Bone(const decima::ArmPoseSample& pose, std::size_t hand, std::size_t joint) {
    return pose.joints[hand * 3 + joint].model;
}

core::Pose At(float x, float y, float z) { return {{}, {x, y, z}}; }

struct Fixture {
    decima::ArmPoseSample pose{{123, 10, {1, 2, 3, 6, 7, 8}}, {}};
    ArmAnchor anchor{{0, 0.1f, 1.6f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};

    Fixture(Vec3 left = {-0.16f, 0, 1.32f}, Vec3 right = {0.16f, 0, 1.32f}) {
        for (std::size_t hand = 0; hand < 2; ++hand) {
            const Vec3 shoulder = hand == 0 ? left : right;
            const auto elbow = shoulder + Vec3{0, 0, -kUpper};
            const auto wrist = elbow + Vec3{0, kForearm, 0};
            pose.joints[hand * 3].model = shoulder;
            pose.joints[hand * 3 + 1].model = elbow;
            pose.joints[hand * 3 + 2].model = wrist;
        }
    }
};

void PalmsMeetControllers() {
    Fixture f;
    const GripPoses grips{At(-0.2f, -0.2f, -0.3f), At(0.25f, -0.1f, -0.25f)};
    const auto arms = ReachGrips(f.pose, f.anchor, grips);
    const std::array<Vec3, 2> palms{Vec3{-0.2f, 0.4f, 1.4f}, Vec3{0.25f, 0.35f, 1.5f}};
    for (std::size_t hand = 0; hand < 2; ++hand) {
        Check(arms[hand] && arms[hand]->ik.status == core::ArmIkStatus::Ok, "both controllers are within reach");
        const auto wrist = arms[hand]->ik.solved_wrist;
        const auto toward = palms[hand] - arms[hand]->shoulder;
        Check(Near(arms[hand]->shoulder, Bone(f.pose, hand, 0)), "the shoulder stays with the animation");
        Check(Near(wrist + toward * (kPalm / core::Length(toward)), palms[hand]), "right, up and back from the eyes end in the palm");
    }
    for (auto& joint : f.pose.joints) joint.model = joint.model + Vec3{0, 0.05f, -0.02f};
    const auto later = ReachGrips(f.pose, f.anchor, grips);
    Check(later[0] && core::Length(later[0]->ik.solved_wrist - arms[0]->ik.solved_wrist) < 0.01f,
          "a breathing body does not carry a still controller away");

    auto running = f.pose;
    for (std::size_t hand = 0; hand < 2; ++hand) {  // the same bones, with the elbow thrown back and up
        running.joints[hand * 3 + 1].model = Bone(f.pose, hand, 0) + Vec3{0, -kUpper, 0};
        running.joints[hand * 3 + 2].model = Bone(running, hand, 1) + Vec3{0, 0, kForearm};
    }
    const auto still = ReachGrips(f.pose, f.anchor, grips), moving = ReachGrips(running, f.anchor, grips);
    for (std::size_t hand = 0; hand < 2; ++hand) {
        Check(moving[hand] && core::Length(moving[hand]->ik.solved_elbow - still[hand]->ik.solved_elbow) < 0.06f,
              "a swinging arm does not throw the elbow");
        Check(moving[hand]->ik.solved_elbow.z < moving[hand]->shoulder.z, "the elbow hangs below the shoulder");
    }

    const ArmAnchor turned{f.anchor.eyes, {0, 1, 0}, {0, 0, 1}, {1, 0, 0}};
    const auto left = ReachGrips(f.pose, turned, {At(0, -0.2f, 0.3f), std::nullopt});
    Check(left[0] && left[0]->ik.solved_wrist.x > 0.1f, "use the direction of the eyes rather than fixed axes");
}

void HandsTurnWithControllers() {
    Fixture f;
    // Flat hands that point forward with the thumbs up, the palms facing each other.
    for (std::size_t hand = 0; hand < 2; ++hand) {
        const auto wrist = Bone(f.pose, hand, 2);
        f.pose.hands[hand] = decima::ArmPoseSample::Hand{wrist + Vec3{0, 0.09f, 0.03f}, wrist + Vec3{0, 0.1f, 0}, wrist + Vec3{0, 0.08f, -0.04f}, {}};
    }
    constexpr float half = 0.70710678118f;
    const core::Quat thumbs_up{half, 0, 0, half};  // the fist's tube stands upright
    const auto level = ReachGrips(f.pose, f.anchor, {core::Pose{thumbs_up, {-0.2f, -0.2f, -0.35f}}, core::Pose{thumbs_up, {0.2f, -0.2f, -0.35f}}});
    for (std::size_t hand = 0; hand < 2; ++hand) {
        Check(level[hand] && level[hand]->ik.status == core::ArmIkStatus::Ok, "both hands are within reach");
        const auto& turn = level[hand]->ik.hand.rotation;
        Check(Near(core::Rotate(turn, {0, 1, 0}), {0, 1, 0}) && Near(core::Rotate(turn, {0, 0, 1}), {0, 0, 1}),
              "a controller held like the animated hand leaves its direction alone");
        const float palm = hand == 0 ? 0.03f : -0.03f;
        Check(Near(level[hand]->ik.solved_wrist, {hand == 0 ? -0.2f - palm : 0.2f - palm, 0.45f - 0.08f, 1.4f}),
              "the wrist sits behind the grip and on the back of the palm");
    }
    const core::Quat roll{0, half, 0, half}, rolled = core::Multiply(thumbs_up, roll);
    const auto turned = ReachGrips(f.pose, f.anchor, {std::nullopt, core::Pose{rolled, {0.2f, -0.2f, -0.35f}}});
    Check(turned[1].has_value(), "a rolled hand is still within reach");
    const auto fingers = core::Rotate(turned[1]->ik.hand.rotation, {0, 1, 0}), thumb = core::Rotate(turned[1]->ik.hand.rotation, {0, 0, 1});
    const auto expected = [&](Vec3 axis) { const auto v = core::Rotate(rolled, axis); return Vec3{v.x, -v.z, v.y}; };
    Check(Near(fingers, expected({0, -1, 0})) && Near(thumb, expected({0, 0, -1})), "fingers and thumb follow the controller");
    const auto& arm = *turned[1];
    Check(Near(core::Apply(arm.ik.forearm, Bone(f.pose, 1, 1)), arm.ik.solved_elbow) &&
          Near(core::Apply(arm.ik.forearm, Bone(f.pose, 1, 2)), arm.ik.solved_wrist), "sharing the roll keeps the forearm between its joints");
    const auto between = core::Multiply(arm.ik.hand.rotation, core::Conjugate(arm.ik.forearm.rotation));
    const auto whole = core::Multiply(arm.ik.hand.rotation, core::Conjugate(level[1]->ik.forearm.rotation));
    Check(std::abs(between.w) > std::abs(whole.w), "the wrist takes only part of the roll");
}

void ReachAndLength() {
    Fixture f;
    // The second target is the shoulder itself.
    const auto arms = ReachGrips(f.pose, f.anchor, {At(-4, 0, 0), At(0.16f, -0.28f, 0.1f)});
    for (std::size_t hand = 0; hand < 2; ++hand) {
        Check(arms[hand] && arms[hand]->ik.status == core::ArmIkStatus::Clamped, "clamp both too-far and too-near targets");
        const auto& arm = *arms[hand];
        Check(std::abs(core::Length(arm.ik.solved_elbow - arm.shoulder) - kUpper) < 0.00002f &&
              std::abs(core::Length(arm.ik.solved_wrist - arm.ik.solved_elbow) - kForearm) < 0.00002f,
              "preserve measured upper-arm and forearm lengths");
        Check(Near(core::Apply(arm.ik.upper, Bone(f.pose, hand, 1)), arm.ik.solved_elbow) &&
              Near(core::Apply(arm.ik.forearm, Bone(f.pose, hand, 2)), arm.ik.solved_wrist), "rigid moves carry each joint to the solved point");
    }
    Check(arms[0]->ik.solved_wrist.x < arms[0]->shoulder.x, "an extreme target keeps its direction");
}

// Controller targets relative to the eyes, including a grip left out of reach.
void TheArmReachesHisHand() {
    Fixture f({-0.19f, 0, 1.35f}, {0.19f, 0, 1.35f});
    f.anchor.eyes = {0, 0.02f, 1.71f};
    const Torso torso{{}, {}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_arm_targets.inl"
#else
    const std::array<Vec3, 4> targets{Vec3{.15f, -.20f, .45f}, {.30f, -.10f, .55f},
                                     {.20f, .10f, .35f}, {.25f, -.35f, .60f}};
    const auto resting = At(-.50f, -.90f, -1.1f);
#endif
    for (const bool gun : {false, true}) {
        for (const auto& at : targets) {
            const auto arms = ReachGrips(f.pose, f.anchor, {At(-at.x, at.y, -at.z), At(at.x, at.y, -at.z)}, torso, gun, {true, true});
            for (std::size_t hand = 0; hand < 2; ++hand) {
                const float x = hand ? at.x : -at.x;
                const Vec3 wrist = f.anchor.eyes + Vec3{x + (hand ? .03f : -.03f), at.z, at.y + kPalm};
                Check(arms[hand] && Near(arms[hand]->ik.solved_wrist, wrist), "the glove is where his hand is");
                Check(arms[hand]->missed < .0001f, "and nothing is left over");
                const auto& arm = *arms[hand];
                Check(std::abs(core::Length(arm.ik.solved_elbow - arm.ik.solved_shoulder) - kUpper) < .0001f &&
                      std::abs(core::Length(arm.ik.solved_wrist - arm.ik.solved_elbow) - kForearm) < .0001f, "with both bones as long as the game draws them");
                Check(Near(arm.shoulder, Bone(f.pose, hand, 0) + arm.glide) && Near(arm.ik.solved_shoulder, arm.shoulder + arm.away),
                      "the body's shoulder stays, and only the drawn arm leaves it");
            }
        }
    }
    const auto desk = ReachGrips(f.pose, f.anchor, {resting, std::nullopt}, torso, false, {true, true});
    Check(desk[0] && desk[0]->missed > .3f && core::Length(desk[0]->ik.solved_wrist - desk[0]->shoulder) < 1.4f * (kUpper + kForearm),
          "an arm does not follow a controller that was put down");
    // Neither a glitch nor the way back from one throws the glove about: it goes no faster than the controller.
    Vec3 before{};
    for (float ahead = .30f; ahead < 2.5f; ahead += .005f) {
        const auto arms = ReachGrips(f.pose, f.anchor, {std::nullopt, At(.2f, -.2f, -ahead)}, torso, false, {true, true});
        Check(arms[1].has_value(), "a hand far ahead is solved");
        const auto wrist = arms[1]->ik.solved_wrist;
        if (ahead > .301f) Check(core::Length(wrist - before) < .02f, "the glove never jumps");
        before = wrist;
    }
}

// Where the elbow goes for a hand there, from its shoulder and measured outward, forward and up.
Vec3 Elbow(const Fixture& f, std::size_t hand, Vec3 from_shoulder) {
    const float out = hand == 0 ? -1.f : 1.f;
    const auto shoulder = Bone(f.pose, hand, 0);
    const auto palm = shoulder + Vec3{from_shoulder.x * out, from_shoulder.y, from_shoulder.z} - f.anchor.eyes;
    GripPoses grips;
    grips[hand] = At(palm.x, palm.z, -palm.y);
    const auto arms = ReachGrips(f.pose, f.anchor, grips);
    Check(arms[hand].has_value(), "solve the reach");
    const auto elbow = arms[hand]->ik.solved_elbow - shoulder;
    return {elbow.x * out, elbow.y, elbow.z};
}

void ElbowsHangNaturally() {
    const Fixture f;
    for (const std::size_t hand : {0, 1}) {
        const auto front = Elbow(f, hand, {0, 0.4f, 0});
        Check(front.z < -0.1f && front.x > 0 && front.x < 0.1f, "a hand in front leaves the elbow below it and a little out");
        const auto hip = Elbow(f, hand, {0.05f, 0.05f, -0.4f});
        Check(hip.y < -0.12f && hip.x < 0.15f, "a hand at the hip sends the elbow back, not out like a wing");
        const auto above = Elbow(f, hand, {0, 0.1f, 0.4f});
        Check(above.x > 0.12f && above.z > 0, "a hand overhead lifts the elbow out to the side");
        const auto back = Elbow(f, hand, {0, -0.2f, 0.2f});
        Check(back.x > 0.15f && back.z > 0, "a hand behind the shoulder lifts it too");
        const auto across = Elbow(f, hand, {-0.35f, 0.2f, 0});
        Check(across.z < -0.12f && across.y > 0, "an arm across the chest goes around it, with the elbow down");

        // All the way around from the hip over the front and the head to behind the shoulder.
        auto before = Elbow(f, hand, {0.05f, 0, -0.4f});
        for (float angle = 0; angle < 4; angle += 0.02f) {
            const auto now = Elbow(f, hand, {0.05f, 0.4f * std::sin(angle), -0.4f * std::cos(angle)});
            Check(core::Length(now - before) < 0.02f, "the elbow never jumps on the way");
            before = now;
        }
    }
}

// Fingers for both hands: forward from the wrist, with the thumbs up.
void GiveFingers(decima::ArmPoseSample& pose) {
    for (std::size_t hand = 0; hand < 2; ++hand) {
        const auto wrist = Bone(pose, hand, 2);
        pose.hands[hand] = decima::ArmPoseSample::Hand{wrist + Vec3{0, 0.09f, 0.03f}, wrist + Vec3{0, 0.1f, 0}, wrist + Vec3{0, 0.08f, -0.04f}, {}};
    }
}

// The elbow from its shoulder, outward, forward and up, with the grip `at` from the eyes (outward, up, back; by default half a
// metre in front of that shoulder), the forearm level and forward and rolled about itself by `degrees` from the thumb up:
// positive turns the thumb inward, palm-down, on either hand. The controller leans 20 degrees in the fist, as in
// lab/trials/roll.py.
Vec3 RolledElbow(std::size_t hand, float degrees, Vec3 at = {0.16f, -0.28f, -0.4f}) {
    constexpr float radians = 0.0174532925f, lean = 35 * radians;
    const float out = hand == 0 ? -1.f : 1.f, turn = 0.5f * degrees * radians * out;
    const core::Quat thumbs_up{std::sin(lean), 0, 0, std::cos(lean)}, roll{0, 0, std::sin(turn), std::cos(turn)};
    Fixture f;
    GiveFingers(f.pose);
    GripPoses grips;
    grips[hand] = core::Pose{core::Multiply(roll, thumbs_up), {at.x * out, at.y, at.z}};
    const auto arms = ReachGrips(f.pose, f.anchor, grips);
    Check(arms[hand].has_value(), "a rolled hand is solved");
    const auto elbow = arms[hand]->ik.solved_elbow - arms[hand]->shoulder;
    return {elbow.x * out, elbow.y, elbow.z};
}

void RollTurnsTheElbow() {
    for (const std::size_t hand : {0, 1}) {
        const auto neutral = RolledElbow(hand, 0), pronated = RolledElbow(hand, 90), supinated = RolledElbow(hand, -90);
        Check(core::Length(neutral - Vec3{0.10810f, 0.23984f, -0.10699f}) < 0.0001f, "a thumb up keeps the elbow in its relaxed place");
        // The limits of lab/trials/roll.py.
        Check(pronated.x > neutral.x + 0.02f && pronated.z > neutral.z + 0.03f, "a hand rolled palm-down takes the elbow up and out");
        Check(supinated.x < neutral.x - 0.03f && supinated.z < neutral.z, "a hand rolled palm-up takes the elbow in and down");
        Check(supinated.x > -0.001f, "but never into the chest");
        auto before = supinated;
        for (const float degrees : {-45.f, 0.f, 45.f, 90.f}) {
            const auto now = RolledElbow(hand, degrees);
            // Near its widest point the elbow goes on upward and no farther out.
            Check(now.x > before.x - 0.01f && now.z > before.z + 0.01f, "the elbow goes up and out as the palm turns down");
            before = now;
        }
        before = RolledElbow(hand, -180);  // all the way around, through the thumb down as well
        for (float degrees = -178; degrees <= 180; degrees += 2) {
            const auto now = RolledElbow(hand, degrees);
            Check(core::Length(now - before) < 0.012f, "the elbow never jumps while the hand rolls");
            before = now;
        }
    }
}

// Away from the front the roll must not undo the rest. Behind the lower back the roll's pull can cancel the hand's own, and the
// elbow would flip to the other side; out and down a thumb up must still be the hand's own place.
void RollAwayFromTheFront() {
    for (const std::size_t hand : {0, 1}) {
        constexpr Vec3 kBehind{0.16f, -0.42f, 0.48f}, kOutAndDown{0.37f, -0.49f, -0.2f};
        auto before = RolledElbow(hand, -180, kBehind);
        for (float degrees = -178; degrees <= 180; degrees += 2) {
            const auto now = RolledElbow(hand, degrees, kBehind);
            Check(core::Length(now - before) < 0.012f, "an elbow never jumps while a hand behind the back rolls");
            before = now;
        }
        Check(core::Length(RolledElbow(hand, 0, kOutAndDown) - Vec3{0.17588f, -0.00460f, -0.22294f}) < 0.0001f, "a thumb up out and down keeps the elbow where it hung");
    }
}

void StartsFromTheTrunk() {
    Fixture f;
    f.pose.spine = {Vec3{0, 0, 1}, {0.01f, 0.02f, 1.07f}, {0.02f, 0.04f, 1.14f}, {0.03f, 0.07f, 1.2f}};
    for (auto& joint : f.pose.joints) joint.model = joint.model + Vec3{0.06f, 0.12f, 0};
    for (std::size_t hand = 0; hand < 2; ++hand) {
        const auto wrist = Bone(f.pose, hand, 2);
        f.pose.hands[hand] = decima::ArmPoseSample::Hand{wrist + Vec3{0, 0.09f, 0.03f}, wrist + Vec3{0, 0.1f, 0}, wrist + Vec3{0, 0.08f, -0.04f}, {}};
    }
    const auto torso = StandUnderHead(f.pose, f.anchor, {}, 1);
    const GripPoses grips{At(-0.2f, -0.2f, -0.3f), At(0.25f, -0.1f, -0.25f)};
    const auto arms = ReachGrips(f.pose, f.anchor, grips, torso), animated = ReachGrips(f.pose, f.anchor, grips);
    for (std::size_t hand = 0; hand < 2; ++hand) {
        Check(torso && arms[hand] && Near(arms[hand]->shoulder, core::Apply(torso->shoulders, Bone(f.pose, hand, 0))), "the trunk carries the shoulder");
        const auto& ik = arms[hand]->ik;
        // The moves are rigid.
        const auto upper = core::Apply(ik.upper, Bone(f.pose, hand, 1)) - ik.solved_shoulder;
        const auto elbow = core::Apply(ik.forearm, Bone(f.pose, hand, 1)), forearm = core::Apply(ik.forearm, Bone(f.pose, hand, 2)) - elbow;
        Check(Near(core::Apply(ik.upper, Bone(f.pose, hand, 0)), ik.solved_shoulder) && Near(ik.solved_shoulder + upper, ik.solved_elbow) &&
              Near(elbow, ik.solved_elbow) && Near(elbow + forearm, ik.solved_wrist) && Near(core::Apply(ik.hand, Bone(f.pose, hand, 2)), ik.solved_wrist),
              "each move starts from the animation and ends on the solved arm");
        Check(Near(ik.solved_wrist, animated[hand]->ik.solved_wrist), "the palm stays on its controller");
        const auto turned = [&](const core::Quat& q) { return core::Rotate(q, {0.3f, 0.5f, 0.8f}); };
        Check(Near(turned(ik.hand.rotation), turned(animated[hand]->ik.hand.rotation)), "and so does the direction of the hand");
    }
}

// Postures from the reach trial, with the shoulders as far apart and below the eyes as seen in shoulder.
void ReachFromTheEyes() {
    Fixture f({-0.19f, 0, 1.35f}, {0.2f, 0, 1.36f});
    f.anchor.eyes = {0, 0, 1.72f};
    GiveFingers(f.pose);
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    for (const std::size_t hand : {0, 1}) {
        const float out = hand ? 1.f : -1.f;
        const auto reach = [&](Vec3 at, float yaw, float pitch) {
            constexpr float half_degree = 0.00872664626f;
            const float y = out * yaw * half_degree, x = pitch * half_degree;
            const auto rotation = core::Multiply({0, std::sin(y), 0, std::cos(y)}, {std::sin(x), 0, 0, std::cos(x)});
            GripPoses grips;
            grips[hand] = stance.OverTheBody({rotation, {out * at.x, at.y, at.z}});
            const auto arms = ReachGrips(f.pose, f.anchor, grips);
            Check(arms[hand].has_value(), "the arm reaches from the observed shoulders");
            const auto& ik = arms[hand]->ik;
            if (ik.status == core::ArmIkStatus::Ok) {
                const auto palm = ik.solved_wrist + core::Rotate(ik.hand.rotation, {-out * 0.03f, kPalm, 0});
                Check(Near(palm - f.anchor.eyes, {out * at.x, -at.z, at.y}), "a palm stays as far from the eyes as the controller");
            }
            return ik;
        };
        const auto shoulder = Bone(f.pose, hand, 0);
        for (const float lift : {0.10f, 0.0f}) {  // the original stage 10 cm too high and the centred one
            const auto front = reach({0.17f, -0.45f + lift, -0.4f}, 0, 70).solved_elbow - shoulder;
            const auto hip = reach({0.25f, -0.8f + lift, 0}, 0, 10).solved_elbow - shoulder;
            const auto overhead = reach({0.25f, 0.30f + lift, -0.15f}, 0, 160).solved_elbow - shoulder;
            const auto across = reach({-0.1f, -0.35f + lift, -0.25f}, 60, 80).solved_elbow - shoulder;
            const auto back = reach({0.2f, -0.10f + lift, 0.1f}, 0, 190).solved_elbow - shoulder;
            if (lift == 0) {
                Check(front.x * out > 0.10f && front.x * out < 0.16f && front.z > -0.205f,
                      "a centred grip held out in front raises the elbow away from the ribs");
            }
            Check(front.y > 0 && front.z < -0.05f && hip.y < -0.03f && hip.z < -0.02f && hip.x * out < 0.17f, "front and hip");
            Check(overhead.x * out > 0 && overhead.z > 0.05f && back.x * out > 0.1f && back.z > 0, "overhead and behind");
            Check(across.x * out < 0.05f && across.y > 0 && across.z < -0.045f, "a hand across the chest leaves its elbow down");
        }
        auto before = reach({0.2f, -0.7f, 0}, 0, 70);
        for (int i = 1; i <= 24; ++i) {
            const float angle = i * 3.14159265f / 24;
            const auto now = reach({0.2f, -0.3f - 0.4f * std::cos(angle), -0.4f * std::sin(angle)}, 0, 70);
            Check(core::Length(now.solved_elbow - before.solved_elbow) < 2.5f * core::Length(now.solved_wrist - before.solved_wrist),
                  "the elbow never jumps on the arc from the hip to overhead");
            before = now;
        }
    }
}

// Model the floorpick posture with the crouched spine inferred from the measured shoulder at full lean.
void StillReachesTheFloor() {
    Fixture f({-0.194f, 0, 0.913f}, {0.194f, 0, 0.913f});
    f.anchor.eyes = {0, 0, 1.72f};  // the animation is crouched and the room's bend is deeper
    f.pose.spine = {Vec3{0, 0, 0.556f}, {0, 0, 0.62f}, {0, 0, 0.69f}, {0, 0, 0.75f}};
    GiveFingers(f.pose);
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto head = stance.Place({{-0.60876143f, 0, 0, 0.79335334f}, {0, -1.0f, -0.55f}});  // 75 degrees down
    const auto torso = StandUnderHead(f.pose, f.anchor, head, 1);
    const Vec3 palm{0.045f, 0.185f, 0.09f};
    const auto grip = stance.OverTheBody(At(palm.x, palm.z - f.anchor.eyes.z, -palm.y));
    const auto arms = ReachGrips(f.pose, f.anchor, {std::nullopt, grip}, torso);
    Check(torso && arms[1] && core::Length(arms[1]->ik.solved_wrist - palm) <= 0.15f,
          "bending over the piece leaves the right wrist close enough to the hand at the floor");
}

Vec3 palm_of(const core::ArmIkResult& ik, std::size_t side) {
    return ik.solved_wrist + core::Rotate(ik.hand.rotation, {side ? -.03f : .03f, kPalm, 0});
}

// A frame of the native pick-up. The animated body bends below hands which have stayed up.
void PickUpWithHandsStill() {
    Fixture f({-0.21f, -0.054f, 1.155f}, {0.21f, -0.054f, 1.155f});
    f.anchor.eyes = {0, 0, 1.72f};
    GiveFingers(f.pose);
    const Torso torso{{}, {}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (std::size_t side = 0; side < 2; ++side) {
        const float x = side ? 0.17f : -0.17f;
        GripPoses grips{};
        grips[side] = core::Pose{{0.57357644f, 0, 0, 0.81915204f}, {x, -0.10f, -0.42f}};
        const auto arms = ReachGrips(f.pose, f.anchor, grips, torso);
        Check(arms[side] && !arms[1 - side], "the moving shoulder belongs to its own tracked hand");
        const auto& arm = *arms[side];
        const auto& ik = arm.ik;
        Check(core::Length(palm_of(ik, side) - Vec3{x, 0.42f, 1.62f}) <= 0.0001f, "keep the hand during the native pick-up");
        Check(core::Length(arm.shoulder - Bone(f.pose, side, 0)) <= 0.0501f, "a small shoulder glide bounds the reach");
        Check(core::Length(arm.glide) > .001f && Near(arm.shoulder, Bone(f.pose, side, 0) + arm.glide),
              "the sleeve receives the glide actually used for this arm");
        Check(Near(core::Apply(ik.upper, Bone(f.pose, side, 0)), ik.solved_shoulder) &&
              Near(core::Apply(ik.hand, Bone(f.pose, side, 2)), ik.solved_wrist), "the rig follows the shoulder");
        Check(std::abs(core::Length(ik.solved_elbow - ik.solved_shoulder) - kUpper) < .0001f &&
              std::abs(core::Length(ik.solved_wrist - ik.solved_elbow) - kForearm) < .0001f, "and no bone grows");
    }
}

void BoardGripsReach() {
    // The parked board's neutral view and carried shoulder positions, rounded from trial 012.
    Fixture f({-0.11f, 0.24f, 1.19f}, {0.29f, 0.20f, 1.13f});
    f.anchor.eyes = {0.16f, 0.45f, 1.64f};
    GiveFingers(f.pose);
    const Torso torso{{}, {}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    constexpr core::Quat kGrip{0.57357644f, 0, 0, 0.81915204f};  // pitch 70, both poses
    const GripPoses rest{core::Pose{kGrip, {-0.17f, -0.20f, -0.42f}}, core::Pose{kGrip, {0.17f, -0.20f, -0.42f}}};
    const GripPoses moved{core::Pose{kGrip, {-0.30f, -0.20f, -0.30f}}, core::Pose{kGrip, {0.30f, -0.20f, -0.30f}}};
    const auto anchor = BoardGripAnchor(f.pose, f.anchor, torso, 1);
    const auto half = BoardGripAnchor(f.pose, f.anchor, torso, 0.5f);
    Check(Near(half.eyes, (anchor.eyes + f.anchor.eyes) * 0.5f) && Near(anchor.right, f.anchor.right) &&
          Near(anchor.up, f.anchor.up) && Near(anchor.back, f.anchor.back), "only the hand origin eases as the player mounts or dismounts");
    const auto first = ReachGrips(f.pose, anchor, rest, torso);
    const auto second = ReachGrips(f.pose, anchor, moved, torso);
    for (std::size_t side = 0; side < 2; ++side) {
        Check(first[side] && second[side] && first[side]->ik.status == core::ArmIkStatus::Ok &&
              second[side]->ik.status == core::ArmIkStatus::Ok, "ordinary controller poses on the board remain within reach");
        const auto& start = *first[side];
        const auto& end = *second[side];
        Check(Near(start.shoulder, Bone(f.pose, side, 0)) && Near(end.shoulder, Bone(f.pose, side, 0)),
              "retarget both hands without moving their shoulder sockets");
        const auto travel = end.ik.solved_wrist - start.ik.solved_wrist;
        const auto input = moved[side]->position - rest[side]->position;
        Check(Near(travel, {input.x, -input.z, input.y}), "preserve the direction and distance of the grip movement");
        Check(std::abs(core::Length(end.ik.solved_elbow - end.shoulder) - kUpper) < 0.0001f &&
              std::abs(core::Length(end.ik.solved_wrist - end.ik.solved_elbow) - kForearm) < 0.0001f,
              "both bones keep their native length on the board");
    }
}

void BoardSleevesPointToTheCarriedArms() {
    Fixture f({-0.11f, 0.24f, 1.19f}, {0.29f, 0.20f, 1.13f});
    f.anchor.eyes = {0.16f, 0.45f, 1.64f};
    f.pose.map.clavicles = {0, 5};
    GiveFingers(f.pose);
    Torso torso{{}, {}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    torso.clavicles = core::RigidMove{{}, {}, {0, -.045f, 0}};
    const auto anchor = BoardGripAnchor(f.pose, f.anchor, torso, 1);
    const auto original = ReachGrips(f.pose, anchor, {At(-.2f, -.4f, -.25f), At(.2f, -.4f, -.25f)}, torso);
    auto aligned = original;
    AimBoardSleeves(f.pose, torso, aligned);
    Check(aligned[0] && aligned[1] && !aligned[0]->socket_turn && !aligned[1]->socket_turn,
          "without measured roots the sleeves keep their original directions");
    for (std::size_t i = 0; i < 2; ++i)
        f.pose.sockets[i] = Bone(f.pose, i, 0) - Vec3{i ? .16f : -.16f, 0, 0};
    AimBoardSleeves(f.pose, torso, aligned);
    for (std::size_t i = 0; i < 2; ++i) {
        Check(aligned[i]->socket_turn.has_value(), "the tilted jacket's sleeves follow the two carried shoulders");
        const auto& a = *aligned[i];
        const auto& b = *original[i];
        Check(Near(a.shoulder, b.shoulder) && Near(a.ik.solved_elbow, b.ik.solved_elbow) &&
              Near(a.ik.solved_wrist, b.ik.solved_wrist) && Near(a.glide, b.glide),
              "alignment cannot pull the rider's shoulders, elbows or grips");
        const auto root = *f.pose.sockets[i];
        const auto pivot = core::Apply(*torso.clavicles, root);
        const auto link = core::Rotate(*a.socket_turn, Bone(f.pose, i, 0) - root);
        Check(core::Length(pivot + link - a.shoulder) < .007f && std::abs(core::Length(link) - .16f) < .00001f,
              "the sleeve lines up without making the clavicle longer or translating the root");
    }
    // An overhead solve can already have turned the clavicle. If the
    // carried endpoint lines up, do not apply that first turn a second time.
    torso.clavicles.reset();
    aligned[0]->shoulder = Bone(f.pose, 0, 0);
    AimBoardSleeves(f.pose, torso, aligned);
    Check(!aligned[0]->socket_turn, "an aligned board sleeve needs no extra turn");
}

void FixedBoardGripsDuringAHeadLean() {
    // S018/049: both controllers stayed fixed as the head translated 29 cm down.
    Fixture f({-.13f, .23f, 1.18f}, {.28f, .19f, 1.12f});
    f.anchor.eyes = {.14f, .48f, 1.57f};
    f.pose.spine = {Vec3{.08f, .04f, .77f}, Vec3{.08f, .08f, .85f}, Vec3{.08f, .12f, .93f}, Vec3{.08f, .16f, 1.01f}};
    GiveFingers(f.pose);
    constexpr core::Quat down{-.587785f, 0, 0, .809017f};
    const core::Pose rest{down, {0, 0, -core::Stance::kEyeSetback}};
    auto lean = rest;
    lean.position = lean.position + Vec3{.07f, -.29f, -.174f};
    const auto before = StandUnderHead(f.pose, f.anchor, rest, 1, ArmView::Board);
    const auto after = StandUnderHead(f.pose, f.anchor, lean, 1, ArmView::Board);
    Check(before && after, "both poses carry the board rider's shoulders");
    const auto first = BoardGripAnchor(f.pose, f.anchor, *before, 1);
    const auto bent = BoardGripAnchor(f.pose, f.anchor, *after, 1);
    Check(Near(first.eyes, bent.eyes), "a translated headset does not pull the stationary controller origin");
    Check(core::Length(core::Apply(before->shoulders, Bone(f.pose, 0, 0)) -
                       core::Apply(after->shoulders, Bone(f.pose, 0, 0))) > .08f, "the leaning body still carries its shoulders");
    constexpr core::Quat grip{.258819f, 0, 0, .965926f};
    const GripPoses grips{core::Pose{grip, {-.30f, -.24f, -.27f}}, core::Pose{grip, {.30f, -.24f, -.27f}}};
    const auto arms = ReachGrips(f.pose, first, grips, before), leaned = ReachGrips(f.pose, bent, grips, after);
    for (std::size_t side = 0; side < 2; ++side) {
        Check(arms[side] && leaned[side] && arms[side]->ik.status == core::ArmIkStatus::Ok &&
              leaned[side]->ik.status == core::ArmIkStatus::Ok, "both grips remain reachable as the head leans");
        Check(core::Length(arms[side]->ik.solved_wrist - leaned[side]->ik.solved_wrist) < .06f,
              "both wrists stay close to the fixed controllers");
    }
}

void BoardGripsAtTheRiderLimit() {
    // A real low right shoulder from 184015/002. The arm solver's forward glide is removed from its sampled position.
    Fixture f({-.117566f, .245790f, 1.181022f}, {.277554f, .204520f, 1.129445f});
    f.anchor = {{.159845f, .456313f, 1.650231f}, {.995668f, -.015179f, -.091733f},
                {.092462f, .265679f, .959617f}, {.009805f, -.963942f, .265931f}};
    GiveFingers(f.pose);
    const Torso torso{{}, {}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    constexpr core::Quat kGrip{.57357644f, 0, 0, .81915204f};
    const GripPoses rest{core::Pose{kGrip, {-.17f, -.10f, -.42f}}, core::Pose{kGrip, {.17f, -.10f, -.42f}}};
    const auto anchor = BoardGripAnchor(f.pose, f.anchor, torso, 1);
    const auto arms = ReachGrips(f.pose, anchor, rest, torso);
    for (std::size_t side = 0; side < 2; ++side) {
        Check(arms[side] && arms[side]->ik.status == core::ArmIkStatus::Ok && Near(arms[side]->shoulder, Bone(f.pose, side, 0)),
              "the near grip reaches its wrist without pulling the rider's lower shoulder out of the sleeve");
    }
}

core::RigidMove PairMove(Vec3 a, Vec3 b, Vec3 left, Vec3 right) {
    return {core::RotationBetween(b - a, right - left), (a + b) * .5f, (left + right - a - b) * .5f};
}

void CheckRaised(Fixture& f, const Torso& body, bool board) {
    const auto anchor = board ? BoardGripAnchor(f.pose, f.anchor, body, 1) : f.anchor;
    constexpr core::Quat pitch{.27563736f, 0, 0, .96126170f};
    const GripPoses grips{core::Pose{pitch, {-.21f, .06f, -.28f}}, core::Pose{pitch, {.21f, .06f, -.28f}}};
    auto raised = ReachGrips(f.pose, anchor, grips, body);
    if (board) AimBoardSleeves(f.pose, body, raised);
    for (std::size_t side = 0; side < 2; ++side) {
        Check(raised[side] && raised[side]->ik.status == core::ArmIkStatus::Ok,
              board ? "both raised wrists reach on the board" : "both raised wrists reach at the settled height");
        const auto& arm = *raised[side];
        const float out = side ? 1.f : -1.f;
        const auto fingers = core::Rotate(pitch, {0, -1, 0});
        const auto target = anchor.eyes + anchor.right * (.24f * out) + anchor.up * (.06f - fingers.y * kPalm) -
                           anchor.back * (.28f + fingers.z * kPalm);
        Check(core::Length(target - arm.ik.solved_wrist) < .0002f, "the grip remains in the measured frame");
        const auto glide = board ? arm.rider_glide : arm.glide;
        Check(core::Length(glide) <= .05001f && arm.socket_turn, "the sleeve follows within both joint limits");
        if (board) Check(core::Length(glide) < .022f, "use the available swivel before pulling the raised sleeve off the jacket");
        const auto root = core::Apply(*body.clavicles, *f.pose.sockets[side]);
        const auto base = core::Apply(body.shoulders, Bone(f.pose, side, 0));
        Check(std::abs(core::Length(base - root) - core::Length(arm.shoulder - root - glide)) < .0001f,
              "a raised hand does not stretch the clavicle");
    }
}

void BoardRiderRaisesBothHands() {
    // B1 / 004, raised. The solver used both wrists short of the two controllers.
    // Reconstruct the two rigid moves from the native and written pairs of joints.
    Fixture f;
    f.anchor = {{.1223775f, .4123348f, 1.5066035f}, {.99687385f, -.0095402f, -.0783625f},
                {.07810665f, .26317f, .96158f}, {.01144956f, -.9646976f, .2630997f}};
    f.pose.map.clavicles = {0, 5};
    f.pose.sockets = {Vec3{.219193f, .243940f, 1.099073f}, Vec3{.246695f, .215110f, 1.102606f}};
    constexpr Vec3 joints[]{{.055650f, .339819f, 1.125775f}, {-.053457f, .406651f, .872265f}, {-.039999f, .518611f, .658651f},
                            {.331710f, .053433f, 1.159900f}, {.358857f, -.158941f, .973345f}, {.495303f, -.213900f, .781781f}};
    for (std::size_t i = 0; i < f.pose.joints.size(); ++i) f.pose.joints[i].model = joints[i];
    GiveFingers(f.pose);
    Torso rider{{}, {}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    rider.shoulders = PairMove(joints[0], joints[3], {-.115913f, .298832f, 1.149408f}, {.278868f, .255202f, 1.108974f});
    rider.clavicles = PairMove(*f.pose.sockets[0], *f.pose.sockets[1], {.064741f, .321415f, 1.097033f},
                                {.104252f, .316818f, 1.092819f});
    rider.rider_weight = 1;
    CheckRaised(f, rider, true);
}

void StandingAfterTheHeightSettles() {
    // B1 / 094, second raised sample. The standing reference rose from 1.72 to 1.8092 m.
    // Reconstruct the rigid pair before the shoulder lift from the recorded socket and forearm.
    Fixture f;
    f.anchor = {{0, 0, 1.8092f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    f.pose.map.clavicles = {0, 5};
    f.pose.sockets = {Vec3{.102009f, .222387f, 1.330853f}, Vec3{.135267f, .200384f, 1.333982f}};
    constexpr Vec3 joints[]{{-.086603f, .245057f, 1.306812f}, {-.235873f, .214466f, 1.067236f}, {-.124673f, .354210f, .904415f},
                            {.242132f, .041575f, 1.328933f}, {.364884f, -.074017f, 1.100395f}, {.383374f, .141802f, .993390f}};
    for (std::size_t i = 0; i < f.pose.joints.size(); ++i) f.pose.joints[i].model = joints[i];
    GiveFingers(f.pose);
    Torso body{{}, {}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    body.shoulders = PairMove(joints[0], joints[3], {-.189101f, .007031f, 1.348291f}, {.198049f, .007121f, 1.357391f});
    body.clavicles = PairMove(*f.pose.sockets[0], *f.pose.sockets[1], {-.016854f, .073688f, 1.398830f},
                                {.023103f, .072248f, 1.400030f});
    body.shoulder_weight = 1;
    CheckRaised(f, body, false);
}

void LostInputs() {
    Fixture f;
    const GripPoses grips{At(-0.2f, -0.2f, -0.3f), At(0.25f, -0.1f, -0.25f)};
    const auto partial = ReachGrips(f.pose, f.anchor, {std::nullopt, grips[1]});
    Check(!partial[0] && partial[1], "loss of tracking leaves one arm undriven without disturbing the other");
    const auto infinite = ReachGrips(f.pose, f.anchor, {At(0, 0, std::numeric_limits<float>::infinity()), grips[1]});
    Check(!infinite[0] && infinite[1], "refuse a non-finite controller target");
    auto far = f.anchor;
    far.eyes = {0, -2.5f, 1.8f};
    const auto third_person = ReachGrips(f.pose, far, grips);
    Check(!third_person[0] && !third_person[1], "a camera behind the body is not its head");
    far.eyes.x = std::numeric_limits<float>::quiet_NaN();
    Check(!ReachGrips(f.pose, far, grips)[0], "refuse a non-finite anchor");
    auto collapsed = f.pose;
    collapsed.joints[1].model = collapsed.joints[0].model;
    const auto degenerate = ReachGrips(collapsed, f.anchor, grips);
    Check(!degenerate[0] && degenerate[1], "refuse a collapsed bone independently");
    collapsed = f.pose;
    collapsed.map.indices[1] = collapsed.map.indices[0];
    Check(!ReachGrips(collapsed, f.anchor, grips)[1], "refuse a map that names one joint twice");
}

}  // namespace

int main() {
    PalmsMeetControllers();
    HandsTurnWithControllers();
    ReachAndLength();
    TheArmReachesHisHand();
    ElbowsHangNaturally();
    RollTurnsTheElbow();
    RollAwayFromTheFront();
    StartsFromTheTrunk();
    ReachFromTheEyes();
    StillReachesTheFloor();
    PickUpWithHandsStill();
    BoardGripsReach();
    BoardSleevesPointToTheCarriedArms();
    FixedBoardGripsDuringAHeadLean();
    BoardGripsAtTheRiderLimit();
    BoardRiderRaisesBothHands();
    StandingAfterTheHeightSettles();
    LostInputs();
}
