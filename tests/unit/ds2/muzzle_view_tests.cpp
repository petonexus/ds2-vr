#include "ds2/barrel_lines.h"
#include "ds2/muzzle_view.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
void Require(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "muzzle view: %s\n", why);
    std::exit(1);
}
}  // namespace

int main() {
    using namespace ds2;
    // Deliberately far from the world origin. Float subtraction before conversion would lose the offset.
    const decima::BodyFrame body{{321001.35, -220000.12, 73186.25}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};
    auto barrel = body;
    barrel.position[0] -= 1.08;
    barrel.position[1] += .24;
    barrel.position[2] += 1.38;
    const GunGrip hand{1000, {333, 4, 47}, {{1, 0, 0, 0}, {.2f, .4f, 1.3f}}, false, {1, 0, 0, 0}};  // one hand: wrist is controller
    MuzzleView view;
    Require(!view.Read(1000, 44, hand, 47), "no transform was observed");
    Require(view.Observe(1015, 44, hand, body, barrel), "observe a real source frame");
    const auto sight = view.Read(1030, 44, hand, 47);
    Require(sight && sight->input == 1000 && sight->sampled == 1015 && sight->used == 1030 && sight->id == 47 && !sight->supported,
            "carry exact time, instance, model and support through the read");
    Require(core::Length(sight->line.origin - core::Vec3{.04f, -.68f, -.08f}) < 1e-5f &&
            core::Length(sight->line.forward - core::Vec3{0, -1, 0}) < 1e-5f, "world to model to controller, once per sample");
    Require(!view.Read(1030, 45, hand, 47) && !view.Read(1030, 44, hand, 43) && !view.Read(1030, 0, hand, 47),
            "ignore a new actor, wrong XR weapon or lost camera");
    Require(!view.Read(1014, 44, hand, 47) && !view.Read(1101, 44, hand, 47), "reject future or stale observations");
    auto other = hand;
    other.tick = 1022;
    Require(view.Read(1030, 44, other, 47).has_value(), "a newer headset can place the local line on a new wrist");
    other.supported = true;
    Require(!view.Read(1030, 44, other, 47), "a change of support needs a current pose");
    other = hand;
    other.gun.weapon = 777;
    Require(!view.Read(1030, 44, other, 47), "do not transfer to a different copy of the same gun");
    other = hand;
    other.gun.state = 8;
    Require(!view.Read(1030, 44, other, 47), "no marker during a reload");
    other = hand;
    other.model.orientation = {0, 0, 0, 0};
    Require(!view.Observe(1015, 44, other, body, barrel) && !view.Read(1016, 44, hand, 47),
            "a broken grip invalidates an earlier transform");
    Require(!view.Observe(1200, 44, hand, body, barrel), "the native sample cannot follow an expired hand");
    barrel.position[1] = std::numeric_limits<double>::quiet_NaN();
    Require(!view.Observe(1015, 44, hand, body, barrel), "invalid native origin");

    // Two hands: the left hand steers the wrist 25 degrees away from the raw right controller. The game's barrel follows the
    // steered wrist, the marker is drawn from the raw controller. It must still land on the barrel in the world.
    const core::Quat steered{0, 0, .21644f, .97630f};  // 25 degrees about the model's up axis
    const core::Pose wrist{steered, {.2f, .4f, 1.3f}};
    const core::Vec3 local{.02f, -.6f, -.05f}, along{0, -1, 0};
    const auto model_origin = wrist.position + core::Rotate(steered, local);
    const auto model_forward = core::Rotate(steered, along);
    // The test body maps a world vector w to the model as (w.y, -w.x, w.z), so w = (-m.y, m.x, m.z).
    const auto world = [](core::Vec3 m) { return core::Vec3{-m.y, m.x, m.z}; };
    decima::BodyFrame supported_body{{321001.35, -220000.12, 73186.25}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};
    auto muzzle = supported_body;
    muzzle.position = {supported_body.position[0] + world(model_origin).x, supported_body.position[1] + world(model_origin).y,
                       supported_body.position[2] + world(model_origin).z};
    muzzle.forward = world(model_forward);
    const GunGrip two_hands{2000, {333, 4, 47}, wrist, true, core::Quat{}};
    MuzzleView steered_view;
    Require(steered_view.Observe(2010, 44, two_hands, supported_body, muzzle), "observe the steered barrel");
    const auto reading = steered_view.Read(2020, 44, two_hands, 47);
    Require(reading.has_value(), "read the steered barrel");
    const core::Pose raw{core::Quat{}, wrist.position};
    const auto dot = core::GunSight({{}, {.2f, .5f, 2}}, raw, reading->line);
    Require(dot.has_value(), "a dot for the steered barrel");
    const auto offset = dot->position - model_origin;
    Require(core::Length(core::Cross(offset, model_forward)) < 1e-3f && core::Dot(offset, model_forward) > 0,
            "the dot sits on the world barrel line, not on the raw controller's own axis");

    // For a hand that closes on it, the barrel is where it is on the wrist, however two hands steer that.
    BarrelLines lines;
    const auto see = [&](std::uint64_t at, const GunGrip& hand_then, core::Vec3 shift = {}) {
        auto then = *reading;
        then.sampled = at;
        then.line.origin = then.line.origin + shift;
        lines.See(then, hand_then);
    };
    see(3000, two_hands);
    see(3090, two_hands);
    Require(!lines.Of(47), "a barrel has to rest first");
    see(3100, two_hands);
    const auto line = lines.Of(47);
    Require(line && core::Length(line->origin - local) < 1e-4f && core::Length(line->forward - along) < 1e-4f, "in the axes of the wrist");
    Require(!lines.Of(48) && !lines.InController(48, two_hands), "each gun has its own");
    const auto held = lines.InController(47, two_hands);
    Require(held && core::Length(held->origin - reading->line.origin) < 1e-4f && core::Length(held->forward - reading->line.forward) < 1e-4f,
            "and for the controller it is what the game told, also when it tells nothing any more");
    for (std::uint64_t at = 3110; at < 3400; at += 10) see(at, two_hands, {0, at % 20 ? .01f : 0.f, 0});
    Require(core::Length(lines.Of(47)->origin - local) < 1e-4f, "one that shakes teaches nothing");
    auto short_arm = two_hands;
    short_arm.reached = false;
    for (std::uint64_t at = 3400; at < 3700; at += 10) see(at, short_arm, {0, .05f, 0});
    Require(core::Length(lines.Of(47)->origin - local) < 1e-4f, "nor an arm that did not reach its controller");
}
