// Check the space between the eyes and shoulders at every selectable camera height.
#include "ds2/body_lift.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "core/stance.h"
#include "ds2/arm_retarget.h"
#include "ds2/arm_sample_trial.h"
#include "ds2/player_fit.h"
#include "ds2/wall_feet.h"
#include "gaits.h"

namespace {
using namespace ds2;
using core::Vec3;

constexpr float kDegree = .0174532925f;
constexpr Vec3 kToBall{0, .13f, -.07f};  // from the ankle of a foot flat on the ground

void Check(bool ok, const std::string& where, const char* why, float value = 0) {
    if (ok) return;
    std::fprintf(stderr, "body lift: %s: %s (%.3f)\n", where.c_str(), why, value);
    std::exit(1);
}

struct Body {
    Vec3 eyes, shoulders, chest, hips;  // the middle of the shoulders, the front of the chest
    std::array<float, 2> thigh, shin, foot, miss{};
    std::array<Vec3, 2> knee;
    float lean = 0;     // of the trunk, in degrees, away from straight up
    float tip = 0;      // of the chest, in degrees, back from upright
    float opening = 0;  // from where the head looks to the front edge of the collar, in degrees
    float over_neck = 0;  // the higher eye over the plane of the open neck, in metres: under it he sees no inside
    Vec3 pod;           // the upper edge of what hangs on the chest
    std::array<Vec3, 2> ankle, ball;  // the ball of the foot, where the toes leave it
    BodyLift lift;
};

// The whole way from a head and two grips to the joints that are written.
Body See(const Gait& gait, float standing, const core::Pose& tracked, const GripPoses& tracked_grips = {}, float part = 1,
         const std::optional<Wall>& wall = {}, bool seated = false, float lower = 0) {
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto head = stance.Place(tracked);
    const ArmAnchor anchor{{0, 0, standing - gait.under_standing}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}, lower};
    const BodySize size{seated ? 0 : SizeFor(standing, lower).legs, SizeFor(standing, lower).waist};
    const auto lift = LiftBody(gait.pose, anchor, head, size, part, wall, {}, seated ? ds2::LowSeat(gait.pose, anchor, size) : ds2::RiderHold{});
    Check(lift.has_value(), gait.name, "the body follows the eyes");
    const auto lifted = Lifted(gait.pose, *lift);
    const auto solved = StandUnderHead(lifted, anchor, head, 1, ArmView::OnFoot, {}, part);
    Check(solved.has_value(), gait.name, "and its trunk stands");
    const auto torso = FromNative(*solved, *lift);  // from here on only what is written
    const auto model = [&](Vec3 v) { return anchor.right * v.x + anchor.up * v.y + anchor.back * v.z; };
    Body out{};
    out.lift = *lift;
    out.eyes = anchor.eyes + model(head.position) + anchor.back * core::Stance::kEyeSetback;
    const auto left = gait.pose.joints[0].model, right = gait.pose.joints[3].model, middle = (left + right) * .5f;
    const auto sleeves = torso.clavicles.value_or(torso.spine.back());
    out.shoulders = (core::Apply(sleeves, left) + core::Apply(sleeves, right)) * .5f;
    out.hips = core::Apply(lift->lower.hips, gait.pose.legs->hips);
    // 13 cm ahead of the shoulder joints and 12 under them on an upright chest.
    const auto up = (middle - gait.pose.spine->front()) * (1 / core::Length(middle - gait.pose.spine->front()));
    auto front = core::Cross(up, right - left);
    front = front * (1 / core::Length(front));
    const auto& top = torso.spine.back();
    const auto on_chest = [&](float ahead, float above) { return core::Apply(top, middle) + core::Rotate(top.rotation, front * ahead + up * above); };
    out.chest = on_chest(.13f, -.12f);
    // S044 / 005 bodymarks, a side section of both looks down: what hangs on the chest ends 27 cm ahead of the shoulder
    // joints, and the open neck begins 15 cm ahead of them.
    out.pod = on_chest(.27f, -.04f);
    const auto edge = on_chest(.15f, 0) - out.eyes, look = model(core::Rotate(head.orientation, {0, 0, -1}));
    out.opening = std::acos(core::Dot(edge, look) / core::Length(edge)) / kDegree;
    const auto facing = core::Rotate(top.rotation, up);
    const auto neck = core::Apply(top, (*gait.pose.sockets[0] + *gait.pose.sockets[1]) * .5f);
    out.over_neck = core::Dot(facing, out.eyes - neck) + std::abs(core::Dot(facing, model(core::Rotate(head.orientation, {.0315f, 0, 0}))));
    out.tip = std::atan2(-facing.y, facing.z) / kDegree;
    const auto trunk = out.shoulders - out.hips;
    out.lean = std::atan2(std::hypot(trunk.x, trunk.y), trunk.z) / kDegree;
    GripPoses grips;
    for (std::size_t s = 0; s < 2; ++s) if (tracked_grips[s]) grips[s] = stance.OverTheBody(*tracked_grips[s]);
    const auto arms = ReachGrips(lifted, anchor, grips, solved, false, {true, true});
    for (std::size_t s = 0; s < 2; ++s) {
        const auto& native = gait.pose.legs->joints[s];
        const auto& moves = lift->lower.legs[s];
        const auto hip = core::Apply(moves[0], native[0]), knee = core::Apply(moves[1], native[1]), ankle = core::Apply(moves[2], native[2]);
        out.knee[s] = knee;
        out.ankle[s] = ankle;
        out.ball[s] = core::Apply(moves[2], native[2] + kToBall);
        out.thigh[s] = core::Length(knee - hip) / core::Length(native[1] - native[0]);
        out.shin[s] = core::Length(ankle - knee) / core::Length(native[2] - native[1]);
        out.foot[s] = core::Length(ankle - native[2]);
        Check(core::Length(hip - core::Apply(lift->lower.hips, native[0])) < .0005f, gait.name, "the thigh starts at the hips");
        if (!arms[s]) continue;
        const auto& at = *grips[s];
        const auto wrist = anchor.eyes + model(at.position - core::Rotate(at.orientation, {0, -1, 0}) * .08f -
                                               core::Rotate(at.orientation, {s ? -1.f : 1.f, 0, 0}) * .03f);
        out.miss[s] = core::Length(core::Apply(FromNative(arms[s]->ik.hand, lift->chest()), gait.pose.joints[3 * s + 2].model) - wrist);
    }
    return out;
}

// Rock at this angle that the game's capsule of 38 cm rests on, ahead or turned to the left of the player.
Wall Rock(float degrees, float turned = 0) {
    const float a = degrees * kDegree, b = turned * kDegree;
    return {{std::sin(a) * std::sin(b), -std::sin(a) * std::cos(b), std::cos(a)}, .38f * (1 - std::cos(a))};
}
float From(const Wall& wall, Vec3 at) { return core::Dot(at, wall.normal) + wall.root; }

// A player there who faces this many degrees to the left of the world's second axis, and what the rope finds of a rock that he has
// before him: a point of it, not the nearest one, and which way it faces.
decima::BodyFrame Facing(float left, std::array<double, 3> at) {
    const float a = left * kDegree;
    return {at, {std::cos(a), std::sin(a), 0}, {-std::sin(a), std::cos(a), 0}, {0, 0, 1}};
}
decima::RopeFace Face(const Wall& wall, const decima::BodyFrame& body) {
    const auto world = [&](Vec3 v) { return body.right * v.x + body.forward * v.y + body.up * v.z; };
    const Vec3 along = core::Cross(wall.normal, {1, 0, 0}) * .1f;
    const auto from = world(wall.normal * -wall.root + along);
    return {{body.position[0] + from.x, body.position[1] + from.y, body.position[2] + from.z}, world(wall.normal)};
}

// A point of a boot by its place from the ankle of a foot flat on the ground.
constexpr Vec3 kToeCap{0, .21f, -.075f};
Vec3 OnBoot(const Gait& gait, const Body& body, std::size_t side, Vec3 from_ankle) {
    return core::Apply(body.lift.lower.legs[side][2], gait.pose.legs->joints[side][2] + from_ankle);
}
// The game's walk at this part of its two steps.
Gait Stride(float part) {
    const float phase = part * 2 * 3.14159265f;
    const auto foot = [](float at, float out) { return Vec3{out, .28f * std::cos(at), .09f + .13f * std::max(0.f, -std::sin(at))}; };
    return Step("walking", false, {0, .02f, -.03f}, foot(phase, -.1f), foot(phase + 3.14159265f, .1f));
}

// The eyes go along as a head turns about its own neck.
core::Pose Look(float left, float down, Vec3 at = {}) {
    const float y = left * kDegree / 2, x = -down * kDegree / 2;
    core::Pose head{core::Multiply({0, std::sin(y), 0, std::cos(y)}, {std::sin(x), 0, 0, std::cos(x)}), {}};
    head.position = kNeckFromEyes - core::Rotate(head.orientation, kNeckFromEyes) + at;
    return head;
}

// R22 and R23 at the height he chose: the same trunk with no taller body under it.
float ShouldersWithoutTheLift() {
    const auto& gait = kGaits[0];
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto torso = StandUnderHead(gait.pose, {{0, 0, 1.80f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}}, stance.Place({}), 1);
    return 1.80f - core::Apply(torso->spine.back(), (gait.pose.joints[0].model + gait.pose.joints[3].model) * .5f).z;
}

void TheBodyHangsWhereAPersonHasIt() {
    Check(ShouldersWithoutTheLift() > .40f, "today", "without the taller body the measure below finds the long neck", ShouldersWithoutTheLift());
    for (float standing = 1.50f; standing < 1.955f; standing += .05f) {
        for (const auto& gait : kGaits) {
            const auto where = gait.name + ", eyes at " + std::to_string(standing).substr(0, 4);
            const auto body = See(gait, standing, {});
            const auto shoulders = body.eyes - body.shoulders, hips = body.eyes - body.hips, chest = body.eyes - body.chest;
            Check(shoulders.z > .22f && shoulders.z < .30f, where, "the shoulders are 22 to 30 cm under the eyes", shoulders.z);
            Check(shoulders.y > .07f && shoulders.y < .14f, where, "and 7 to 14 cm behind them", shoulders.y);
            Check(chest.z > .32f && chest.z < .44f && -chest.y > -.02f && -chest.y < .10f, where, "the front of the chest is where a look down finds it", chest.z);
            Check(hips.y > .02f && hips.y < .24f && hips.z > .52f && hips.z < .86f, where, "the hips are under the neck", hips.z);
            for (std::size_t s = 0; s < 2; ++s) {
                Check(body.foot[s] < .001f, where, "the feet stay where the game put them", body.foot[s]);
                Check(body.thigh[s] > .85f && body.thigh[s] < 1.40f && std::abs(body.thigh[s] - body.shin[s]) < .01f, where, "the legs keep a person's length", body.thigh[s]);
            }
        }
    }
}

// What he sees looking down is the top of an upright chest. The game's own body under his eyes had to tip its jacket 35 to 68
// degrees back to hide its open neck (R22, and his "my chest points up" in R21), which brings the chest up to the face.
void LookingDownShowsTheChestAndNotTheInside() {
    for (const float standing : {1.50f, 1.72f, 1.80f, 1.95f}) {
        for (const auto& gait : kGaits) {
            for (const float left : {-60.f, 0.f, 60.f}) {
                for (float down = 0; down < 75; down += 5) {
                    const auto where = gait.name + ", eyes at " + std::to_string(standing).substr(0, 4) + ", " + std::to_string(down).substr(0, 2) +
                                       " down and " + std::to_string(left).substr(0, 3) + " aside";
                    const auto body = See(gait, standing, Look(left, down));
                    Check(std::abs(body.tip) < 6, where, "the chest stays upright", body.tip);
                    Check(body.opening > 58, where, "the open neck stays under the picture, which ends at 55 degrees", body.opening);
                    Check(body.eyes.z - body.pod.z > .15f, where, "and what hangs on the chest a hand under the eyes", body.eyes.z - body.pod.z);
                    Check(body.eyes.z - body.shoulders.z > .13f && body.eyes.y - body.shoulders.y > -.02f, where, "over shoulders that stay behind",
                          body.eyes.z - body.shoulders.z);
                    Check(std::max(body.foot[0], body.foot[1]) < .001f, where, "on feet that do not move", body.foot[0]);
                }
            }
        }
    }
}

// Looking down in the cab should not expose the open neck at either end of the seat adjustment.
void TheDriverSeesHisChestToo() {
    Gait driving = Step("driving", false, {0, -.15f, -.69f}, {-.12f, .55f, .10f}, {.12f, .55f, .10f});
    for (const float over_neck : {.18f, .23f, .27f, .32f, .37f, .42f, .52f, .78f}) {
        driving.under_standing = 1.80f - (.62f + over_neck);
        for (const float left : {-40.f, 0.f, 40.f}) {
            for (float down = 0; down < 75; down += 5) {
                for (const Vec3 at : {Vec3{}, Vec3{-.07f, -.14f, -.15f}}) {
                    if (at.y < 0 && (down < 30 || down > 55)) continue;
                    const auto where = "driving, the neck " + std::to_string(over_neck).substr(0, 4) + " down, " + std::to_string(down).substr(0, 2) + " down and " +
                                       std::to_string(left).substr(0, 3) + " aside" + (at.y < 0 ? ", bent over" : "");
                    auto head = Look(left, down);
                    if (at.y < 0) head.position = at;
                    const auto body = See(driving, 1.80f, head, {}, 1, {}, true);
                    Check(body.opening > 57, where, "the open neck stays under the picture", body.opening);
                    Check(down > 55 || body.eyes.z - body.shoulders.z > .11f, where, "over shoulders under his eyes", body.eyes.z - body.shoulders.z);
                    Check(std::max(body.foot[0], body.foot[1]) < .001f, where, "with his feet on the pedals", body.foot[0]);
                    if (over_neck > .3f && over_neck < .4f)
                        Check(core::Length(body.lift.lower.hips.move) < .20f, where, "and himself on the seat", core::Length(body.lift.lower.hips.move));
                }
            }
        }
    }
}

// Lowering the shoulders should move the hips and legs with them while the eyes and grips stay put.
void TheShouldersGoAsLowAsHeAsks() {
    const GripPoses low{core::Pose{{}, {-.18f, -.42f, -.35f}}, core::Pose{{}, {.18f, -.42f, -.35f}}},
        high{core::Pose{{}, {-.21f, .10f, -.25f}}, core::Pose{{}, {.21f, .10f, -.25f}}};
    for (const float standing : {1.50f, 1.65f, 1.85f}) {
        for (const auto& gait : kGaits) {
            const auto today = See(gait, standing, {});
            for (const float lower : {.02f, .05f, .08f}) {
                const auto where = gait.name + ", eyes at " + std::to_string(standing).substr(0, 4) + ", shoulders " + std::to_string(lower).substr(0, 4) + " lower";
                for (const auto& grips : {low, high}) {
                    const auto body = See(gait, standing, {}, grips, 1, {}, false, lower);
                    const float down = today.shoulders.z - body.shoulders.z;
                    Check(std::abs(down - lower) < .012f, where, "the shoulders go down by what he asks for", down);
                    Check(std::abs(body.shoulders.y - today.shoulders.y) < .02f && std::abs(body.tip - today.tip) < 3, where, "as upright as before", body.tip);
                    Check(std::max(body.foot[0], body.foot[1]) < .001f, where, "on feet that stay", body.foot[0]);
                    Check(body.thigh[0] > .80f && body.thigh[0] < 1.40f && std::abs(body.thigh[0] - body.shin[0]) < .01f, where, "with a person's legs", body.thigh[0]);
                    Check(std::max(body.miss[0], body.miss[1]) < .01f, where, "and the hands at the controllers", std::max(body.miss[0], body.miss[1]));
                }
                for (float look = 10; look < 55; look += 10) {
                    const auto body = See(gait, standing, Look(0, look), {}, 1, {}, false, lower);
                    Check(body.opening > 57, where, "a look down still sees the chest and not the inside of the neck", body.opening);
                }
                for (const float steep : {60.f, 70.f, 80.f}) {  // by calculation the edge of the collar comes into the picture here
                    const auto body = See(gait, standing, Look(0, steep), {}, 1, {}, false, lower);
                    Check(body.opening > 55 || body.over_neck < 0, where + ", " + std::to_string(steep).substr(0, 2) + " down", "no inside of the neck", body.over_neck);
                }
            }
        }
    }
    Gait driving = Step("driving", false, {0, -.15f, -.69f}, {-.12f, .55f, .10f}, {.12f, .55f, .10f});
    for (const float over_neck : {.23f, .37f}) {
        driving.under_standing = 1.80f - (.62f + over_neck);
        const auto today = See(driving, 1.80f, {}, {}, 1, {}, true), body = See(driving, 1.80f, {}, {}, 1, {}, true, .06f);
        const float down = today.shoulders.z - body.shoulders.z;
        Check(std::abs(down - .06f) < .015f, driving.name, "in the cab too", down);
    }
}

// The setting itself, changed while he plays, on foot and on the board. What the game is told of his hands does not change with it.
void TheSettingLowersThemAtOnce() {
    ArmSampleTrial trial;
    Check(trial.Begin(1000, 5, 60000), "driver", "start");
    const auto& pose = kGaits[0].pose;
    const auto middle = (pose.joints[0].model + pose.joints[3].model) * .5f;
    std::uint64_t now = 1000;
    ArmPacket input{};
    input.id = trial.id();
    const auto settled = [&](float centimetres, ArmView view) {
        core::Fit fit;
        fit.Set(core::FitKey::CameraHeight, 20);
        fit.Set(core::FitKey::ShouldersLower, centimetres);
        SetPlayerFit(fit);
        for (int i = 0; i < 60; ++i) {
            input.tick = now += 14;
            input.head = core::Pose{{}, {0, 0, -.1f}};
            input.grips = {core::Pose{{}, {-.2f, -.4f, -.4f}}, core::Pose{{}, {.2f, -.4f, -.4f}}};
            Check(trial.Submit(input, now) == ArmPacketReply::Accepted, "driver", "take the packet");
            Check(trial.Observe(pose, {{0, 0, 1.85f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}}, {}, now, {}, view), "driver", "pose the body");
        }
        return core::Apply(MovesOf(*trial.report().current, false, false).spine->back(), middle).z;
    };
    for (const auto view : {ArmView::OnFoot, ArmView::Board}) {
        const float today = settled(0, view);
        const auto grips = trial.report().current->grips;
        const float lower = settled(8, view);
        Check(std::abs(today - lower - .08f) < .015f, "driver", "8 cm in the menu are 8 cm on the body", today - lower);
        for (std::size_t s = 0; s < 2; ++s)
            Check(core::Length(*trial.report().current->grips[s] - *grips[s]) < .001f, "driver", "and his hands are where they were");
        Check(std::abs(settled(0, view) - today) < .002f, "driver", "and it goes back");
    }
    const float seat = settled(0, ArmView::Vehicle), same = settled(8, ArmView::Vehicle);
    Check(std::abs(seat - same) < .002f && trial.report().current->anchor.shoulders_lower < .001f, "driver", "a seat keeps them, and the gestures know", seat - same);
    SetPlayerFit(core::Fit{});
}

float Bend(Vec3 hip, Vec3 knee, Vec3 ankle) {
    const auto thigh = knee - hip, shin = ankle - knee;
    return std::acos(std::clamp(core::Dot(thigh, shin) / (core::Length(thigh) * core::Length(shin)), -1.f, 1.f)) / kDegree;
}

// A longer leg stands as the animation does and bends where that one bends. In a step the hips do not sink with the animation's,
// because the eyes do not either, so a knee there may be straighter.
void TheKneesKeepTheBendOfTheAnimation() {
    for (const float standing : {1.60f, 1.80f, 1.92f}) {
        for (const auto& gait : kGaits) {
            const auto body = See(gait, standing, {});
            for (std::size_t s = 0; s < 2; ++s) {
                const auto& [hip, knee, ankle] = gait.pose.legs->joints[s];
                const float now = Bend(hip + body.lift.lower.hips.move, body.knee[s], ankle), native = Bend(hip, knee, ankle);
                const float straighter = &gait == &kGaits.front() ? 3.f : 36.f;
                Check(now - native < 3 && native - now < straighter, gait.name, "the knee keeps its bend", now - native);
            }
        }
    }
}

// Knees that bend take the body down with the eyes, and it looks the same as standing. So does a lean, from the hips.
void ASquatAndALeanKeepTheBodyWhole() {
    for (const float standing : {1.72f, 1.80f, 1.92f}) {
        for (const float down : {0.f, 45.f}) {
            const auto rest = See(kGaits[0], standing, Look(0, down));
            for (float drop = 0; drop < .455f; drop += .05f) {
                const auto body = See(kGaits[0], standing, Look(0, down, {0, -drop, 0}));
                Check(core::Length((body.pod - body.eyes) - (rest.pod - rest.eyes)) < .03f, "a squat", "the chest hangs as it does standing",
                      core::Length((body.pod - body.eyes) - (rest.pod - rest.eyes)));
                Check(body.foot[0] < .001f && body.foot[1] < .001f && body.knee[0].z < body.hips.z + .10f && body.knee[0].y > body.hips.y, "a squat",
                      "over planted feet with the knees ahead");
            }
        }
        for (const Vec3 way : {Vec3{0, -.05f, -.20f}, Vec3{-.20f, -.03f, 0}, Vec3{.20f, -.03f, 0}}) {
            const auto body = See(kGaits[0], standing, Look(0, 0, way));
            const auto shoulders = body.eyes - body.shoulders;
            Check(shoulders.z > .18f && shoulders.z < .30f && shoulders.y > .06f && shoulders.y < .16f, "a lean", "the shoulders go with the head", shoulders.z);
            Check(body.lean > 5 && body.lean < 35, "a lean", "and the trunk leans from the hips", body.lean);
        }
    }
}

// Half a centimetre of the head, less than a frame of a quick move at 30 Hz. A crouch with the stick is already 36 cm down, and the
// rest of the way to the floor is shorter.
void NothingJumpsWhereverTheHeadGoes() {
    for (const float standing : {1.60f, 1.80f, 1.92f}) {
        for (const auto* gait : {&kGaits.front(), &kGaits.back()}) {
            for (const float down : {0.f, 34.f, 57.f}) {
                for (const Vec3 way : {Vec3{0, 0, -1}, Vec3{0, -1, 0}, Vec3{0, -.7f, -.7f}, Vec3{.7f, 0, -.7f}}) {
                    std::optional<Body> before;
                    for (int mm = way.y < 0 ? 0 : -200; mm <= (gait == &kGaits.front() ? 400 : 300); mm += 5) {
                        const auto body = See(*gait, standing, Look(0, down, way * (.001f * static_cast<float>(mm))));
                        const auto where = gait->name + ", eyes at " + std::to_string(standing).substr(0, 4) + ", " + std::to_string(mm) + " mm";
                        if (before) {
                            Check(core::Length(body.pod - before->pod) < .03f, where, "the chest does not jump", core::Length(body.pod - before->pod));
                            Check(core::Length(body.hips - before->hips) < .012f, where, "nor the hips", core::Length(body.hips - before->hips));
                            for (std::size_t s = 0; s < 2; ++s)
                                Check(core::Length(body.knee[s] - before->knee[s]) < .02f, where, "nor a knee", core::Length(body.knee[s] - before->knee[s]));
                        }
                        before = body;
                    }
                }
            }
        }
    }
}

// He climbs a steep wall by the rope and his legs walk on in the air, as if over a floor that is not there (R23, and again on
// 2026-12-22). The boots belong on the rock, and nothing of it may show at the shoulders or in the view.
void TheBootsStandOnTheWallThatHeClimbs() {
    for (float degrees = 60; degrees < 95; degrees += 5) {
        const auto rock = Rock(degrees);
        const auto before = See(kGaits[1], 1.80f, {});
        Check(From(rock, before.ball[1]) > .35f, "today", "without the wall the measure below finds the boot behind in the air", From(rock, before.ball[1]));
        for (const float standing : {1.60f, 1.80f, 1.92f}) {
            for (const auto& gait : kGaits) {
                if (&gait == &kGaits.back()) continue;  // on a rope he stands
                const auto where = gait.name + ", rock at " + std::to_string(degrees).substr(0, 2) + ", eyes at " + std::to_string(standing).substr(0, 4);
                const auto body = See(gait, standing, {}, {}, 1, rock), alone = See(gait, standing, {});
                std::array<float, 2> toe_cap{};
                for (std::size_t s = 0; s < 2; ++s) {
                    toe_cap[s] = From(rock, OnBoot(gait, body, s, kToeCap));
                    Check(From(rock, body.ball[s]) > .02f && From(rock, body.ball[s]) < .125f, where,
                          "the ball of the foot is on the rock, or just off it in a step", From(rock, body.ball[s]));
                    Check(toe_cap[s] > -.02f && toe_cap[s] < .07f, where, "and so is the end of the boot", toe_cap[s]);
                    Check(From(rock, body.ankle[s]) > .08f, where, "the heel is not in it", From(rock, body.ankle[s]));
                    Check(From(rock, body.knee[s]) > .055f, where, "nor is the knee", From(rock, body.knee[s]));
                    Check(body.thigh[s] > .85f && body.thigh[s] < 1.40f && std::abs(body.thigh[s] - body.shin[s]) < .01f, where, "the legs keep a person's length", body.thigh[s]);
                    Check(body.knee[s].z > body.ankle[s].z + .15f && body.knee[s].y > body.hips.y, where, "with the knee over the foot and ahead", body.knee[s].z);
                }
                Check(std::min(toe_cap[0], toe_cap[1]) < .035f, where, "one foot stands at any time", std::min(toe_cap[0], toe_cap[1]));
                Check(core::Length(body.hips - alone.hips) < .0005f && core::Length(body.shoulders - alone.shoulders) < .0005f &&
                          core::Length(body.chest - alone.chest) < .0005f, where, "and the hips, the shoulders and the chest do not move");
            }
            const auto stride = See(kGaits[1], standing, {}, {}, 1, rock);  // the left foot ahead
            Check(stride.ankle[0].z - stride.ankle[1].z > .25f, "a long step", "a step ahead is a step up", stride.ankle[0].z - stride.ankle[1].z);
            // The skeleton names the toes, so a boot that the animation has already tipped up is not tipped twice.
            auto tipped = kGaits[0];
            for (std::size_t s = 0; s < 2; ++s) tipped.pose.legs->toes[s] = tipped.pose.legs->joints[s][2] + Vec3{0, .145f, .02f};
            const auto body = See(tipped, standing, {}, {}, 1, rock);
            for (std::size_t s = 0; s < 2; ++s) {
                const float at = From(rock, core::Apply(body.lift.lower.legs[s][2], *tipped.pose.legs->toes[s]));
                Check(at > .02f && at < .125f, "a tipped boot", "stands on the ball too", at);
            }
        }
    }
}

// The game may leave him at an angle to the rock. The legs crossed and the boots stood on their edges there.
void OnAWallAtAnAngleTheLegsStaySideBySide() {
    for (const float degrees : {60.f, 75.f, 90.f}) {
        for (const float turned : {-30.f, -15.f, 15.f, 30.f}) {
            const auto rock = Rock(degrees, turned);
            for (const float down : {0.f, 60.f}) {
                for (int i = 0; i < 20; ++i) {
                    const auto gait = Stride(static_cast<float>(i) / 20);
                    const auto where = "rock at " + std::to_string(degrees).substr(0, 2) + ", turned " + std::to_string(turned).substr(0, 3) + ", " + std::to_string(i);
                    const auto body = See(gait, 1.80f, Look(0, down), {}, 1, rock);
                    for (std::size_t s = 0; s < 2; ++s) {
                        const float outer = From(rock, OnBoot(gait, body, s, {.04f, .13f, -.09f})), inner = From(rock, OnBoot(gait, body, s, {-.04f, .13f, -.09f}));
                        Check(std::abs(outer - inner) < .01f, where, "both edges of the sole are on the rock", outer - inner);
                        Check(From(rock, body.ball[s]) > .02f && From(rock, body.ball[s]) < .16f, where, "the ball of the foot is there", From(rock, body.ball[s]));
                        Check(From(rock, body.knee[s]) > .05f, where, "and the knee is out of it", From(rock, body.knee[s]));
                    }
                    Check(body.ankle[1].x - body.ankle[0].x > .11f && body.knee[1].x - body.knee[0].x > .18f, where, "the legs do not cross",
                          std::min(body.ankle[1].x - body.ankle[0].x, body.knee[1].x - body.knee[0].x));
                }
            }
        }
    }
}

// On the ground a look down and a squat leave the boots where they stand. On a wall they took them 10 to 50 cm along the rock.
void TheHeadDoesNotMoveTheBootsOnAWall() {
    for (const float degrees : {60.f, 75.f, 90.f}) {
        const auto rock = Rock(degrees);
        for (int i = 0; i < 20; ++i) {
            const auto gait = Stride(static_cast<float>(i) / 20);
            const auto rest = See(gait, 1.80f, {}, {}, 1, rock);
            const auto moves = [&](const core::Pose& head, const char* where, float most) {
                const auto body = See(gait, 1.80f, head, {}, 1, rock);
                for (std::size_t s = 0; s < 2; ++s) {
                    Check(core::Length(body.ball[s] - rest.ball[s]) < most, where, "the boot stays on its spot", core::Length(body.ball[s] - rest.ball[s]));
                    Check(body.shin[s] < 1.16f, where, "and the leg is no longer than under a head at rest", body.shin[s]);
                }
            };
            moves(Look(0, 0, {0, -.30f, 0}), "a squat", .03f);
            moves(Look(0, 0, {0, -.03f, -.20f}), "a lean", .03f);
            moves(Look(0, 60), "a look down", degrees < 70 ? .11f : .06f);  // the hips go back for it, and the leg has an end
        }
    }
}

// A foot of the walk that goes back as fast as the body goes on is planted: on the wall too it stays where it is.
void APlantedBootStaysOnItsSpot() {
    for (const float degrees : {60.f, 75.f, 90.f}) {
        const auto rock = Rock(degrees);
        const Vec3 up{0, std::cos(degrees * kDegree), std::sin(degrees * kDegree)};
        for (const float half : {.10f, .18f, .26f}) {
            float slid = 0;
            std::optional<Vec3> before;
            for (int i = 0; i <= 60; ++i) {
                const float part = static_cast<float>(i) / 60, y = half - 2 * half * part;
                const auto body = See(Step("planted", false, {0, .02f, -.03f}, {-.1f, y, .09f}, {.1f, -y, .09f + .10f * std::sin(3.14159265f * part)}), 1.80f, {}, {}, 1, rock);
                const auto at = body.ball[0] + up * (2 * half * part);
                if (before) slid += core::Length(at - *before);
                before = at;
            }
            Check(slid < (half > .2f ? .2f : .09f) * 2 * half, "planted, rock at " + std::to_string(degrees).substr(0, 2), "the boot does not slide", slid / (2 * half));
        }
    }
}

void OnlyAWallAheadTakesTheFeet() {
    const auto stays = [](const Wall& wall, const char* why) {
        for (const auto& gait : kGaits) {
            const auto body = See(gait, 1.80f, {}, {}, 1, wall);
            Check(std::max(body.foot[0], body.foot[1]) < .001f, gait.name, why, std::max(body.foot[0], body.foot[1]));
        }
    };
    for (const float degrees : {0.f, 20.f, 30.f, 35.f}) stays(Rock(degrees), "a slope is walked on");
    stays(Rock(75, 180), "with the back to the wall the feet are the game's");
    stays(Rock(75, 90), "and along it");
    auto distant = Rock(85);
    distant.root = 1.3f;
    stays(distant, "no leg reaches a wall this far off");
    distant = Rock(85);
    distant.part = 0;
    stays(distant, "nor one that has not come yet");
}

// As the slope gets steeper, and as the game's steps go round.
void TheBootsGoOntoTheWallWithoutAJump() {
    std::optional<Body> before;
    const auto follows = [&](const Body& body, const std::string& where) {
        for (std::size_t s = 0; before && s < 2; ++s) {
            Check(core::Length(body.ankle[s] - before->ankle[s]) < .03f, where, "a boot does not jump", core::Length(body.ankle[s] - before->ankle[s]));
            Check(core::Length(body.knee[s] - before->knee[s]) < .03f, where, "nor a knee", core::Length(body.knee[s] - before->knee[s]));
        }
        before = body;
    };
    for (float degrees = 30; degrees < 90; degrees += .2f) follows(See(kGaits[1], 1.80f, {}, {}, 1, Rock(degrees)), "rock at " + std::to_string(degrees));
    for (const float degrees : {60.f, 75.f, 90.f}) {
        before.reset();
        for (int i = 0; i <= 200; ++i)
            follows(See(Stride(static_cast<float>(i) / 200), 1.80f, {}, {}, 1, Rock(degrees)), "a stride at " + std::to_string(degrees).substr(0, 2) + ", " + std::to_string(i));
    }
}

// Through the driver, where the wall comes and goes with the rope.
void TheWallComesAndGoesWithTheRope() {
    ArmSampleTrial trial;
    Check(trial.Begin(1000, 5, 60000), "driver", "start");
    const auto& gait = kGaits[0];
    const auto rock = Rock(80);
    ArmPacket input{};
    input.id = trial.id();
    input.head = core::Pose{{}, {0, 0, -.1f}};
    WallFeet feet;
    const auto body = Facing(0, {700, -540, 990});
    std::uint64_t now = 1000;
    std::optional<Vec3> before;
    const auto ball = [&](bool wall) {
        input.tick = now += 14;
        trial.Climb(feet.Follow({{}, wall ? std::optional(Face(rock, body)) : std::nullopt}, body, wall, now));
        Check(trial.Submit(input, now) == ArmPacketReply::Accepted, "driver", "take the packet");
        Check(trial.Observe(gait.pose, {{0, 0, 1.80f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}}, {}, now), "driver", "pose the body");
        const auto moves = MovesOf(*trial.report().current, false, false);
        const auto native = gait.pose.legs->joints[0][2] + kToBall;
        const auto at = moves.lower ? core::Apply(moves.lower->legs[0][2], native) : native;  // the first frame moves no legs yet
        Check(!before || core::Length(at - *before) < .06f, "driver", "the boot goes there in a moment and never jumps", before ? core::Length(at - *before) : 0);
        before = at;
        return at;
    };
    const auto native = gait.pose.legs->joints[0][2] + kToBall;
    for (int i = 0; i < 40; ++i) ball(false);
    Check(core::Length(ball(false) - native) < .001f, "driver", "on foot the boot is the game's");
    for (int i = 0; i < 100; ++i) ball(true);
    Check(From(rock, ball(true)) < .07f, "driver", "on the rope it is on the rock", From(rock, ball(true)));
    for (int i = 0; i < 100; ++i) ball(false);
    Check(core::Length(ball(false) - native) < .001f, "driver", "and off the rope it is the game's again");
}

// What the rope finds is in the world, and the legs need it from the body, wherever that stands and whichever way it faces.
void TheRockStaysInTheWorldWhileTheBodyTurns() {
    const std::array<double, 3> at{-3120.5, 871.25, 143.75};
    for (const float north : {0.f, 90.f, 200.f}) {
        for (const float degrees : {60.f, 90.f}) {
            const auto rock = Rock(degrees);
            const auto face = Face(rock, Facing(north, at));
            WallFeet feet;
            std::uint64_t now = 5000;
            std::optional<Wall> wall;
            for (int i = 0; i < 100; ++i) wall = feet.Follow({{}, face}, Facing(north, at), true, now += 14);
            Check(wall && wall->part > .99f && core::Length(wall->normal - rock.normal) < .001f && std::abs(wall->root - rock.root) < .005f,
                  "seen from the body", "the rock is ahead of him, as far as it is", wall ? wall->root : -9);
            for (int i = 1; i <= 45; ++i) {  // to the left, 45 degrees in .6 s
                const auto turned = static_cast<float>(i);
                wall = feet.Follow({{}, face}, Facing(north + turned, at), true, now += 14);
                const auto as_seen = Rock(degrees, -turned);
                Check(wall && core::Length(wall->normal - as_seen.normal) < .002f && std::abs(wall->root - as_seen.root) < .005f, "as he turns", "the rock stays where it is",
                      wall ? core::Length(wall->normal - as_seen.normal) : -9);
            }
        }
    }
}

// The rope finds the wall from a metre away. The boots went 16 cm into it when the distance to it was still coming down from there.
void HeCanWalkUpToTheWall() {
    for (const float degrees : {60.f, 90.f}) {
        for (const float a_second : {.6f, 1.f, 1.5f}) {
            const auto rock = Rock(degrees);
            const auto face = Face(rock, Facing(0, {}));
            WallFeet feet;
            std::uint64_t now = 5000;
            for (float off = 1.3f; off > -.5f; off -= a_second * .014f) {
                const float to_go = std::max(off, 0.f);
                const auto wall = feet.Follow({{}, face}, Facing(0, {0, -to_go, 0}), true, now += 14);
                const float error = wall ? wall->root - (rock.root - to_go * rock.normal.y) : 0;
                Check(std::abs(error) < .01f, "on the way to a wall", "it is as far as it is", error);
            }
            Check(feet.climbs(), "at the wall", "he climbs");
        }
    }
}

// One player at a time on a rock drawn here, 14 ms a step. What the game's two searches see is given by hand, as they were read in
// the game's code: the one under him never sees a wall of 80 degrees or more, and the one ahead loses the rock near its upper edge.
void OnlyAClimbTakesTheFeet() {
    const auto wall = Rock(90), floor = Rock(0), stone = Rock(60);
    const auto body = Facing(0, {});
    struct Climber {
        WallFeet feet;
        std::uint64_t now = 5000;
        float part = 0;
        bool Go(int steps, const decima::RopeFaces& seen, const decima::BodyFrame& at, bool walks = true) {
            for (int i = 0; i < steps; ++i) {
                const auto rock = feet.Follow(seen, at, walks, now += 14);
                const float next = rock ? rock->part : 0.f;
                Check(std::abs(next - part) < .11f, "the climb", "the feet come and go in a moment", next - part);
                part = next;
            }
            return feet.climbs();
        }
    };
    const auto ahead = Face(wall, body), level = Face(floor, body);
    Climber he;
    Check(!he.Go(200, {level, ahead}, body), "at the foot of a wall", "he stands on the ground");
    Check(he.part == 0, "at the foot of a wall", "with the game's feet", he.part);
    Check(!he.Go(200, {Face(stone, body), {}}, body), "a steep stone under him", "is no wall ahead");
    Check(!he.Go(200, {Face(Rock(45), body), ahead}, body), "on a steep slope at the foot of a wall", "he stands too");
    Check(!he.Go(10, {{}, ahead}, body) && he.Go(10, {{}, ahead}, body), "off the ground", "the wall is a climb in a fifth of a second");
    he.Go(60, {{}, ahead}, body);
    Check(he.part > .99f, "on the wall", "the feet are on the rock", he.part);
    Check(he.Go(60, {Face(Rock(70), body), ahead}, body) && he.part > .99f, "on the wall", "also when the rope finds it under him", he.part);
    const auto last = he.feet.Last(he.now + 60);
    Check(last && last->part == he.part && !he.feet.Last(he.now + 140), "on the wall", "a pose that cannot be read takes the last answer, not for long");
    Check(he.Go(1, {}, body) && he.Go(10, {level, ahead}, body) && he.Go(20, {{}, ahead}, body), "on the wall", "a lost look or a short foothold changes nothing");
    Check(!he.Go(30, {level, ahead}, body), "on a ledge", "he stands");
    he.Go(100, {{}, ahead}, body);
    // The rock ends a little over his feet. The search ahead goes over it and sees nothing, or a slope far on.
    auto higher = body;
    for (int i = 0; i < 60; ++i) {
        higher.position[2] += .02;
        he.Go(1, {}, higher);
    }
    Check(he.Go(100, {}, higher) && he.part > .99f, "near the edge", "the rock that he saw is still under his feet", he.part);
    auto beyond = higher;
    beyond.position[1] += .5;  // the rock was 38 cm ahead
    Check(!he.Go(12, {}, beyond), "past the edge", "he walks");
    he.Go(70, {}, beyond);
    Check(he.part == 0 && he.feet.idle(), "past the edge", "with the game's feet", he.part);
    auto below = ahead;
    below.normal = Rock(50).normal;
    below.point[2] += 1.5;  // the rock over an edge above him, whose plane passes behind him
    Check(!he.Go(100, {{}, below}, body), "under an edge", "the rock above it is not the one that he climbs");
    he.Go(100, {{}, ahead}, body);
    Check(!he.Go(1, {{}, ahead}, body, false), "against the wall", "the game sets the feet itself");
    he.Go(70, {{}, ahead}, body, false);
    Check(he.part == 0, "against the wall", "and has them back", he.part);
    he.Go(100, {{}, ahead}, body);
    auto elsewhere = body;
    elsewhere.position[0] += 50;
    Check(!he.feet.Follow({}, elsewhere, true, he.now += 14) && he.feet.idle(), "placed elsewhere", "the wall is gone");
    he.part = 0;
    he.Go(100, {{}, ahead}, body);
    he.now += 5000;
    const auto later = he.feet.Follow({{}, ahead}, body, true, he.now);
    Check(!he.feet.climbs() && (!later || later->part == 0), "after a pause", "it all starts again");
}

// Rock that is 85 and 50 degrees steep by turns, three times in a second.
void RoughRockDoesNotShakeTheBoots() {
    const auto body = Facing(0, {});
    WallFeet feet;
    std::uint64_t now = 5000;
    float least = 90, most = 0, before = 0;
    for (int i = 0; i < 400; ++i) {
        const auto wall = feet.Follow({{}, Face(Rock(i / 21 % 2 ? 50.f : 85.f), body)}, body, true, now += 14);
        Check(!before || (wall && wall->part >= before), "rough rock", "once they come they stay", before);
        if (!wall) continue;
        before = wall->part;
        if (i < 200) continue;
        least = std::min(least, Steepness(wall->normal));
        most = std::max(most, Steepness(wall->normal));
    }
    Check(before > .99f, "rough rock", "all the way", before);
    Check(most - least < 14, "rough rock", "the wall under them moves little", most - least);
}

// Reach overhead, straight ahead and to either side.
void TheHandsStillReachTheControllers() {
    const auto grip = [](float out, float up, float back) {
        return GripPoses{core::Pose{{}, {-out, up, back}}, core::Pose{{}, {out, up, back}}};
    };
    for (const float standing : {1.60f, 1.80f, 1.92f}) {
        for (const auto& gait : kGaits) {
            for (const auto& at : {grip(.18f, -.42f, -.35f), grip(.21f, .10f, -.25f), grip(.20f, -.15f, -.42f), grip(.55f, -.20f, -.05f)}) {
                const auto body = See(gait, standing, {}, at);
                Check(std::max(body.miss[0], body.miss[1]) < .01f, gait.name, "the wrists are where the controllers are", std::max(body.miss[0], body.miss[1]));
            }
        }
    }
}

// Through the driver that runs in the game, at every step of getting on and off a ride and of losing the headset.
void TheTallerBodyComesAndGoesWithTheTrunk() {
    core::Fit fit;
    fit.Set(core::FitKey::CameraHeight, 8);
    SetPlayerFit(fit);
    ArmSampleTrial trial;
    Check(trial.Begin(1000, 5, 60000), "driver", "start");
    const auto& pose = kGaits[0].pose;
    const auto middle = (pose.joints[0].model + pose.joints[3].model) * .5f;
    std::uint64_t now = 1000;
    ArmPacket input{};
    input.id = trial.id();
    const auto frame = [&](bool head, ArmView view) {
        input.tick = now += 14;
        input.head = head ? std::optional(core::Pose{{}, {0, 0, -.1f}}) : std::nullopt;
        input.grips = {core::Pose{{}, {-.2f, -.4f, -.4f}}, core::Pose{{}, {.2f, -.4f, -.4f}}};
        Check(trial.Submit(input, now) == ArmPacketReply::Accepted, "driver", "take the packet");
        Check(trial.Observe(pose, {{0, 0, 1.80f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}}, {}, now, {}, view), "driver", "pose the body");
        return MovesOf(*trial.report().current, false, false);
    };
    const auto chest = [&](const decima::BodyMoves& moves) { return core::Apply(moves.spine->back(), middle); };
    auto moves = frame(true, ArmView::OnFoot);
    float before = chest(moves).z, high = before;
    for (int i = 0; i < 200; ++i) {
        const auto view = i / 50 % 2 ? ArmView::Board : ArmView::OnFoot;
        moves = frame(true, view);
        const float at = chest(moves).z;
        Check(std::abs(at - before) < .045f, "driver", "the chest never jumps", at - before);
        before = at;
        high = std::max(high, at);
        if (i % 50 != 49) continue;
        if (view == ArmView::OnFoot) {
            Check(1.80f - at > .23f && 1.80f - at < .27f, "driver", "on foot the shoulders are 25 cm under his eyes", at);
            Check(moves.lower && moves.lower->hips.move.z > .08f, "driver", "and the hips and the legs under them are written with the trunk");
        } else Check(1.80f - at > .26f && 1.80f - at < .32f, "driver", "on the board they are 29 cm under them, as riding straight on", at);
    }
    for (const bool head : {false, true}) {
        moves = frame(head, ArmView::OnFoot);
        Check(moves.spine.has_value() == head && (head || !moves.lower), "driver", "without a headset the whole body is the game's");
    }
    // The wrists that are written reach the controllers, although they were solved for the raised pose.
    for (int i = 0; i < 30; ++i) moves = frame(true, ArmView::OnFoot);
    for (std::size_t s = 0; s < 2; ++s) {
        const auto wrist = core::Apply(moves.arms[s]->ik.hand, pose.joints[3 * s + 2].model);
        Check(core::Length(wrist - trial.report().current->arms[s]->ik.solved_wrist) < .001f, "driver", "a hand is written where it was solved");
    }
    SetPlayerFit(core::Fit{});
}

// The game throws a rider to the inside of a bend. The hips that stood under his eyes go back to where the animation has them bit by
// bit as he gets off, whatever the bend, and when he gets on again at once.
void GettingOffInABendTheHipsDoNotJump() {
    ArmSampleTrial trial;
    Check(trial.Begin(1000, 5, 60000), "driver", "start");
    auto pose = kGaits[0].pose;
    const Vec3 thrown{.4f, 0, 0};
    for (auto& joint : pose.joints) joint.model = joint.model + thrown;
    for (auto& joint : *pose.spine) joint = joint + thrown;
    pose.legs->hips = pose.legs->hips + thrown;
    for (auto& leg : pose.legs->joints) leg[0] = leg[0] + thrown, leg[1] = leg[1] + thrown * .5f;
    std::uint64_t now = 1000;
    ArmPacket input{};
    input.id = trial.id();
    std::optional<Vec3> before;
    const auto hips = [&](ArmView view) {
        input.tick = now += 14;
        input.head = core::Pose{};
        Check(trial.Submit(input, now) == ArmPacketReply::Accepted, "driver", "take the packet");
        Check(trial.Observe(pose, {{0, 0, 1.60f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}}, {}, now, {}, view), "driver", "pose the body");
        const auto moves = MovesOf(*trial.report().current, false, false);
        const auto at = moves.lower ? core::Apply(moves.lower->hips, pose.legs->hips) : pose.legs->hips;
        Check(!before || core::Length(at - *before) < .045f, "driver", "the hips never jump", before ? core::Length(at - *before) : 0);
        before = at;
        return at;
    };
    for (int i = 0; i < 100; ++i) hips(ArmView::Board);
    Check(std::abs(before->x) < .12f, "driver", "on the board they are under his eyes", before->x);
    for (int i = 0; i < 100; ++i) hips(ArmView::OnFoot);
    Check(std::abs(before->x - pose.legs->hips.x) < .02f, "driver", "on foot they are where the game has them", before->x);
    for (int i = 0; i < 100; ++i) hips(ArmView::Board);
    for (int i = 0; i < 6; ++i) hips(ArmView::OnFoot);
    for (int i = 0; i < 100; ++i) hips(ArmView::Board);
    Check(std::abs(before->x) < .12f, "driver", "and back on the board after a moment", before->x);
}

}  // namespace

int main() {
    TheBodyHangsWhereAPersonHasIt();
    LookingDownShowsTheChestAndNotTheInside();
    TheDriverSeesHisChestToo();
    TheShouldersGoAsLowAsHeAsks();
    TheSettingLowersThemAtOnce();
    TheKneesKeepTheBendOfTheAnimation();
    ASquatAndALeanKeepTheBodyWhole();
    NothingJumpsWhereverTheHeadGoes();
    TheBootsStandOnTheWallThatHeClimbs();
    OnAWallAtAnAngleTheLegsStaySideBySide();
    TheHeadDoesNotMoveTheBootsOnAWall();
    APlantedBootStaysOnItsSpot();
    OnlyAWallAheadTakesTheFeet();
    TheBootsGoOntoTheWallWithoutAJump();
    TheWallComesAndGoesWithTheRope();
    TheRockStaysInTheWorldWhileTheBodyTurns();
    HeCanWalkUpToTheWall();
    OnlyAClimbTakesTheFeet();
    RoughRockDoesNotShakeTheBoots();
    TheHandsStillReachTheControllers();
    TheTallerBodyComesAndGoesWithTheTrunk();
    GettingOffInABendTheHipsDoNotJump();
}
