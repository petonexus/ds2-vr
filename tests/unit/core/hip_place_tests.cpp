// What else a hand at the waist may be there for, and when it means the piece of cargo that hangs there.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

#include "core/hip_place.h"

using namespace core;

namespace {

void Check(bool condition, const char* why, float value = 0) {
    if (condition) return;
    std::fprintf(stderr, "hip place: %s (%.3f)\n", why, value);
    std::exit(1);
}

constexpr Vec3 kEyes{.4f, 1.7f, -.3f};

// A head that looks at a point, `off` degrees over it.
Pose Looks(Vec3 at, float off = 0) {
    const auto way = at - kEyes;
    const float level = std::hypot(way.x, way.z), turn = std::atan2(-way.x, -way.z);
    const float pitch = std::atan2(way.y, level) + off * std::numbers::pi_v<float> / 180;
    const Quat yaw{0, std::sin(turn / 2), 0, std::cos(turn / 2)}, nod{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
    return {Multiply(yaw, nod), kEyes};
}
const Pose kAhead{{}, kEyes};

void ThePlaces() {
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_hip_reach.inl"
#else
    const Vec3 canteen = kEyes + Vec3{-.17f, -.64f, .13f}, holster = kEyes + Vec3{.25f, -.65f, 0};
    constexpr Vec3 kArm[]{{-.25f, -.35f, -.25f}, {-.15f, -.20f, -.20f}};
#endif
    Check(HipPlaceOf(kAhead, canteen, 0) == HipPlace::Canteen, "his hand at the canteen");
    Check(HipPlaceOf(kAhead, holster, 1) == HipPlace::Holster, "his hand at the holster");
    Check(HipPlaceOf(kAhead, canteen, 1) == HipPlace::None, "the right hand takes no canteen");
    Check(HipPlaceOf(kAhead, kEyes + Vec3{-.28f, -.70f, 0}, 1) == HipPlace::None, "and no gun on the left");
    const Vec3 ahead = kEyes + Vec3{-.27f, -.75f, -.12f};
    Check(HipPlaceOf(kAhead, ahead, 0) == HipPlace::None, "a hand that hangs ahead of the hip is at neither");
    for (const Vec3 at : kArm) Check(HipPlaceOf(kAhead, kEyes + at, 1) == HipPlace::None, "nor is the arm");
    Check(HipPlaceOf(kAhead, kEyes + Vec3{.13f, -.22f, -.12f}, 0) == HipPlace::None, "nor the other one");
}

void OnlyWithALook() {
    const Vec3 piece = kEyes + Vec3{-.24f, -.68f, .05f};
    for (const auto place : {HipPlace::Canteen, HipPlace::Holster}) {
        Check(!MeansThePiece(place, kAhead, piece), "a hand that closes there while he looks ahead is not for the piece");
        // He looked 30, 33 and 37 degrees past such a piece as he closed the hand at the canteen.
        for (const float off : {0.f, 20.f, 30.f, 33.f}) Check(MeansThePiece(place, Looks(piece, off), piece), "a look at the hip has it", off);
        for (const float off : {37.f, 45.f, 60.f}) Check(!MeansThePiece(place, Looks(piece, off), piece), "one past it does not", off);
        Check(PieceLeft(place)[0] != 0, "and the log says why");
    }
    Check(MeansThePiece(HipPlace::None, kAhead, piece), "anywhere else no look is needed");
}

}  // namespace

int main() {
    ThePlaces();
    OnlyWithALook();
}
