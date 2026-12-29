// Where his arms are in each picture, for the eye that the mod makes.
#include "ds2/drawn_body.h"

#include <utility>

#include "ds2/hand_cargo.h"
#include "ds2/limb_check.h"
#include "ds2/qpc.h"

namespace ds2 {
namespace {

core::LimbBook g_book;
constexpr float kShort = .05f;  // metres that a hand may stop short of its controller before nobody trusts its arm

std::optional<core::LimbPose> Limb(std::uintptr_t model, const decima::ArmJointMap& map, const HandsNow& hands, std::size_t side) {
    if (!LimbIsKnown(hands, side)) return {};
    const auto& knuckles = hands.glove_knuckles[side];
    core::LimbPose limb;
    for (std::size_t i = 0; i < limb.turns.size(); ++i) {
        const auto joint = decima::ReadModelJoint(model, map.indices[3 * side + i]);
        if (!joint) return {};
        limb.joints[i] = {joint->position.x, joint->position.y, joint->position.z}, limb.turns[i] = joint->orientation;
    }
    limb.joints[3] = {knuckles->x, knuckles->y, knuckles->z};
    return limb;
}

}  // namespace

bool LimbIsKnown(const HandsNow& hands, std::size_t side) {
    const auto& held = hands.palms[side];
    const auto& drawn = hands.drawn_palms[side];
    // With a gun in both hands the left palm may lie elsewhere along it than its controller does, and a hand whose controls are paused was just lost.
    return !hands.supporting && !(hands.paused >> side & 1) && hands.limbs[side] && held && drawn && hands.glove_knuckles[side] && core::Length(*held - drawn->at) <= kShort;
}

core::BodyPlace PlaceOf(const decima::BodyFrame& body) { return {body.position, core::FromAxes(body.right, body.forward, body.up)}; }

void NoteLimbs(const void* model, const std::optional<decima::ArmJointMap>& map, const HandsNow* hands, const std::optional<decima::BodyFrame>& body) {
    core::LimbsPosed limbs;
    std::array<unsigned, 2> holds{};
    static const void* posed = nullptr;  // only its own thread comes here
    static unsigned models = 0;
    if (std::exchange(posed, model) != model) ++models;
    if (hands) for (unsigned side = 0; side < 2; ++side) holds[side] = models << 1 | (hands->elsewhere >> side & 1);
    if (map && hands && body)
        for (std::size_t side = 0; side < limbs.size(); ++side) limbs[side] = Limb(reinterpret_cast<std::uintptr_t>(model), *map, *hands, side);
    g_book.Posed(QpcSeconds(), limbs, body ? PlaceOf(*body) : core::BodyPlace{}, holds);
}

void NumberLimbs(std::uint32_t serial) { g_book.Numbered(serial, QpcSeconds()); }

core::LimbsPosed LimbsOf(std::uint32_t serial, core::LimbTie tie) { return g_book.Of(serial, tie); }

core::LimbsPosed LimbsOf(std::uint32_t serial) {
    const auto tie = TieOfLimbs();
    return tie ? g_book.Of(serial, *tie) : core::LimbsPosed{};
}

std::uint32_t UnevenPictures() { return g_book.uneven(); }

}  // namespace ds2
