#include "core/support_grip.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::printf("support grip: %s\n", why);
    std::exit(1);
}

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_support.inl"
#else
// Synthetic grips along the barrel, beside it, and at the lower belt.
constexpr core::Vec3 kOnTheGun[]{{0, -.30f, 0}, {-.05f, -.40f, -.05f}};
constexpr core::Vec3 kOnAnEdge[]{{-.40f, -.35f, -.20f}, {.35f, -.20f, -.35f}};
constexpr auto far_handle = core::kHeavyGunHold.position;
constexpr core::Vec3 kMagazine[]{{-.2f, -.65f, -.08f}};
constexpr core::Vec3 kLowEdge[]{{-.2f, -.65f, -.6f}};
#endif

void WhoseHandItIs() {
    using enum core::GunShape;
    for (const auto& at : kOnTheGun) Check(core::TakesTheGun({}, at, Long), "a hand that closes along a long gun takes the gun");
    for (const auto& at : kOnAnEdge) Check(!core::TakesTheGun({}, at, Long), "one that reaches for an edge beside it does not");
    Check(core::TakesTheGun({}, far_handle, Heavy) && !core::TakesTheGun({}, far_handle, Long), "the second handle of a heavy gun is far ahead");
    Check(!core::TakesTheGun({}, {-.02f, -.32f, -.02f}, Heavy), "and nothing is held along its knuckles");
    Check(core::TakesTheGun({}, {-.10f, -.30f, -.15f}, Handle), "the launcher's handle stands beside its barrel");
    Check(core::TakesTheGun({}, {-.60f, .30f, -.40f}, Cord), "the cord has its other end in the left hand, wherever that is");
    Check(core::TakesTheGun({}, {-.08f, -.05f, 0}, Pistol) && !core::TakesTheGun({}, {-.04f, -.38f, -.01f}, Pistol), "a pistol has no fore-end");
    for (const core::Vec3 at : kMagazine)
        Check(core::AtTheBelt(at), "a hand at the belt goes for the next magazine");
    for (const core::Vec3 at : kLowEdge)
        Check(!core::AtTheBelt(at), "a hand on a low edge does not");
}

}  // namespace

int main() {
    WhoseHandItIs();
    using core::Vec3;
    // A right grip turned a quarter to the left about the vertical. The game's gun lies along the hand's knuckles, which the
    // arms put on the grip's -Y: in the simulator a grip at pitch 90 aims ahead (run S078).
    const float half = 0.70710678f;
    const core::Pose right{{0, half, 0, half}, {0.1f, 1.4f, -0.4f}};
    const auto barrel = core::Rotate(right.orientation, {0, -1, 0}), palm = core::Rotate(right.orientation, {-1, 0, 0});
    const auto rifle = core::SupportGrip(right, true), pistol = core::SupportGrip(right, false);
    Check(core::Length(rifle.position - (right.position + barrel * 0.3f)) < 1e-4f, "on a long gun the left hand holds the fore-end, 30 cm along the barrel");
    Check(core::Length(pistol.position - (right.position + palm * 0.05f)) < 1e-4f, "on a pistol it wraps the right hand from its palm's side");
    const auto same = [&](core::Quat q) { return q.x == right.orientation.x && q.y == right.orientation.y && q.z == right.orientation.z && q.w == right.orientation.w; };
    Check(same(pistol.orientation), "the palm wraps the pistol from the side");
    const auto palm_up = [&](core::Pose gun) {
        const auto fore = core::SupportGrip(gun, true);
        Check(core::Length(core::Rotate(fore.orientation, {1, 0, 0}) - core::Rotate(gun.orientation, {0, 0, -1})) < 1e-4f,
              "the support palm faces up under the fore-end even when the rifle rolls");
        Check(core::Length(core::Rotate(fore.orientation, {0, -1, 0}) - core::Rotate(gun.orientation, {0, -1, 0})) < 1e-4f,
              "the supported hand still points along the barrel");
    };
    // In the headset frame of 2026-12-21 the launcher's handle stands upright on its left, outside the hand that held 4 cm.
    const auto handle = core::SupportGrip(right, true, true);
    Check(same(handle.orientation), "the hand wraps the launcher's upright handle from its left");
    Check(core::Length(handle.position - (right.position + barrel * 0.3f + palm * 0.1f)) < 1e-4f, "10 cm left of the launcher's barrel");
    palm_up(right);
    palm_up({{half, 0, 0, half}, {}});
    for (const auto across : {Vec3{-0.4f, 0, 0}, Vec3{-0.36f, 0.19f, 0.07f}, Vec3{0, 0.5f, 0}}) {
        const core::Pose a{{half, 0, 0, half}, right.position}, b{{}, right.position + across};
        const auto left_end = core::CordGrip(b, a, false), right_end = core::CordGrip(a, b, true);
        const auto along = across * (1 / core::Length(across));
        // Rays triangulated at two different wrist pitches during a two-hand hold, 041500 / 012.
        Check(core::Dot(core::Rotate(right_end.orientation, {-0.5025f, 0.566f, -0.6536f}), along) > 0.998f &&
              core::Dot(core::Rotate(right_end.orientation, {-0.5316f, 0.5001f, -0.6836f}), along) > 0.998f &&
              core::Length(core::Rotate(left_end.orientation, {0, 0, -1}) + along) < 1.e-4f, "a stretched cord passes through both fists");
        Check(core::Length(left_end.position - b.position) < 1.e-5f && core::Length(right_end.position - a.position) < 1.e-5f,
              "the tracked grip centres stay put");
    }
    for (const bool is_right : {true, false}) {
        const core::Pose own{{}, {}};
        const auto up = [&](float sideways) {
            const core::Pose other{{}, {sideways, 0.4f, 0}};
            return core::Rotate(core::CordGrip(own, other, is_right).orientation, {1, 0, 0});
        };
        Check(core::Length(up(-0.008f) - up(0.008f)) < 0.1f,
              "passing the vertical does not flip a hand holding the cord");
    }
    Check(same(core::CordGrip(right, right, true).orientation), "hands together do not impose a new angle");
}
