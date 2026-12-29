// His arms as a picture shows them, and how they went between two pictures, for the eye that the mod makes (render/eye_build.h). The mod poses them
// itself, so nobody has to guess it from the picture. An arm has three parts: upper arm, forearm and hand. Skin and sleeve between two of them go
// with both, as they do in the game: with stiff blocks a sleeve that twists comes out in steps.
#pragma once

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>

#include "core/arm_ik.h"

namespace core {

using WorldPlace = std::array<double, 3>;
// Shoulder, elbow, wrist and knuckles in metres in the world, and how each part is turned there. A part hangs from the joint with its number.
struct LimbPose {
    std::array<WorldPlace, 4> joints{};
    std::array<Quat, 3> turns{};
    std::uint32_t epoch = 0;  // goes up whenever nobody can say how the arm came here: it was lost, he was set elsewhere, or its hand took hold of something
};
using LimbsPosed = std::array<std::optional<LimbPose>, 2>;  // left, right. None: nobody knows

struct LimbMoves {
    std::array<Vec3, 4> joints{};      // in the picture that a point is known from
    std::array<RigidMove, 3> moves{};  // of each part, from there to the other picture
};
// From one picture to the other, both seen from one place in the world. The way back is the same call the other way round. Nothing where the two are
// no arm that moved: another epoch, a bone of another length, or two neighbours that turned away from each other so far that nothing between them can go with both.
std::optional<LimbMoves> Between(const LimbPose& known, const LimbPose& other, const WorldPlace& from);

// How far a point is outside of the sleeve and the hand, in metres. Below zero it is on them, the lower the nearer to the bone.
float OffLimb(const LimbMoves& limb, Vec3 point);
// How much a point goes with each part, by its place along the arm. The three are 1 together.
std::array<float, 3> PartsAt(const LimbMoves& limb, Vec3 point);
Vec3 WithLimb(const LimbMoves& limb, Vec3 point);  // where that point of the arm is in the other picture

struct BodyPlace {  // where the model stands
    WorldPlace at{};
    Quat turn{};
};
LimbPose Placed(const LimbPose& in_model, const BodyPlace& body);

// Which pose a picture shows. The game's thread poses the arms once in each update, and the render thread, which numbers the pictures, runs behind it.
// The body may also be drawn where the update after that one put it. Nothing in the game says it, so it is found: each choice puts the wrist
// somewhere, and the picture's own depth says how far before it the skin lies there.
struct LimbTie {
    std::uint8_t pose = 0, body = 0;  // updates before the newest one, as the picture got its number
};
inline constexpr std::array<LimbTie, 7> kLimbTies{{{0, 0}, {1, 1}, {1, 0}, {2, 2}, {2, 1}, {3, 3}, {3, 2}}};
using WristGaps = std::array<float, kLimbTies.size()>;  // metres from the skin to the wrist behind it, one for each choice

class LimbTies {
public:
    static constexpr int kEnough = 24;
    // One wrist in one picture. It counts only where the choices are apart: a hand that rests on a body that stands fits them all.
    void Seen(const WristGaps& gaps, float apart);
    std::optional<std::size_t> Best() const;  // nothing before enough was seen, or while the best one does not fit either
    int seen() const { return seen_; }
    const WristGaps& off() const { return off_; }  // how far each choice is off by now, in metres
    float worst() const { return worst_; }         // of the best one, since the numbers were asked for last
    void ForgetWorst() { worst_ = 0; }

private:
    WristGaps off_{};
    float worst_ = 0;
    int seen_ = 0;
};

class LimbBook {
public:
    // From the thread that poses, at every update, also when there is no arm: that is how a loss is known. `holds` is any number for what each hand is
    // led by, as its controller, a handle or an edge.
    void Posed(double seconds, LimbsPosed in_model, const BodyPlace& body, const std::array<unsigned, 2>& holds = {});
    void Numbered(std::uint32_t serial, double seconds);  // the render thread begins the picture `serial`
    LimbsPosed Of(std::uint32_t serial, LimbTie tie) const;  // in the world. Nothing for a number that it does not know
    std::uint32_t uneven() const;  // pictures that did not come exactly one update after the one before

private:
    static constexpr double kFresh = .2;  // seconds. An older pose is that of a body that is not posed any more
    struct Posing {
        double seconds = 0;
        LimbsPosed limbs{};
        BodyPlace body{};
    };
    struct Page {
        std::uint32_t serial = 0;
        double seconds = 0;
        std::uint64_t count = 0;  // of the updates by then
        bool even = false;        // one more than at the picture before. If not, nobody knows which of the two or three it shows
    };
    mutable std::mutex lock_;
    std::array<Posing, 32> poses_{};
    std::uint64_t count_ = 0, last_ = 0;
    std::array<unsigned, 2> holds_{};
    std::array<std::uint32_t, 2> epochs_{};
    std::uint32_t uneven_ = 0;
    std::array<Page, 16> pages_{};
};

}  // namespace core
