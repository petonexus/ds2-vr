#include "ds2/trigger_pair.h"

#include <cmath>
#include <cstdio>

#include "core/gun_feel.h"
#include "core/json.h"
#include "ds2/arm_sample_trial.h"

namespace ds2 {
namespace {

std::optional<IndexPose> Read(const decima::ArmPoseSample& pose, std::size_t side) {
    if (!pose.hands[side]) return {};
    const auto& hand = *pose.hands[side];
    const auto wrist = pose.joints[3 * side + 2].model;
    const auto index = hand.tips[decima::kIndexFinger];
    if (!std::isfinite(core::Length(index.model - wrist)) || !std::isfinite(index.difference)) return {};
    for (const auto& tip : hand.tips)
        if (!std::isfinite(core::Length(tip.model - index.model))) return {};
    return IndexPose{wrist, hand};
}

std::string Point(core::Vec3 point) {
    char value[100];
    std::snprintf(value, sizeof value, "[%.9g,%.9g,%.9g]", point.x, point.y, point.z);
    return value;
}

std::string Describe(const IndexPose& pose) {
    const auto& tips = pose.hand.tips;
    const auto& tip = tips[decima::kIndexFinger];
    const auto distance = [&](decima::Finger finger) { return core::Length(tips[finger].model - tip.model); };
    auto spans = core::Json().Add("wrist", core::Length(tip.model - pose.wrist)).Add("thumb", distance(decima::kThumb))
        .Add("middle", distance(decima::kMiddleFinger)).Add("ring", distance(decima::kRingFinger))
        .Add("little", distance(decima::kLittleFinger)).Text();
    return core::Json().Raw("tip_model", Point(tip.model)).Raw("wrist_model", Point(pose.wrist))
        .Raw("index_distances_m", spans).Add("joint_difference", tip.difference).Text();
}

}  // namespace

bool TriggerPair::Current(std::uint64_t now, std::uintptr_t player, decima::Gun gun) const {
    return source.input_tick && source.input_tick <= source.tick && source.tick <= now &&
           now - source.input_tick < ArmSampleTrial::kFreshnessMs && player && source.player == player &&
           gun.weapon && gun.id && gun.weapon == source.gun.weapon && gun.id == source.gun.id &&
           core::GunCanShoot(source.gun.state) && core::GunCanShoot(gun.state);
}

std::string TriggerPair::Json() const {
    const auto support = left ? core::Json().Raw("native", Describe(left->native)).Raw("written", Describe(left->written)).Text()
                              : std::string("null");
    return core::Json().Add("ok", true).Add("available", true).Add("tick", source.tick).Add("input_tick", source.input_tick)
        .Add("weapon", source.gun.id).Add("state", source.gun.state).Add("kind", source.long_gun ? "long" : "pistol")
        .Add("input", source.input).Add("visual_pull", source.visual).Add("native_weight", 1.f - source.own)
        .Add("supported", source.supported).Raw("native", Describe(right.native)).Raw("written", Describe(right.written))
        .Raw("support", support).Text();
}

std::optional<TriggerPair> ReadTriggerPair(TriggerInput source, const decima::ArmPoseSample& before,
                                            const decima::ArmPoseSample& after) {
    if (before.map.layout != after.map.layout || before.map.joint_count != after.map.joint_count ||
        before.map.indices != after.map.indices || before.map.fingers != after.map.fingers) return {};
    for (float value : {source.input, source.visual, source.own})
        if (!(value >= 0 && value <= 1)) return {};
    auto first = Read(before, 1), last = Read(after, 1);
    if (!first || !last) return {};
    TriggerPair pair{source, {*first, *last}, {}};
    if (!pair.Current(source.tick, source.player, source.gun)) return {};
    first = Read(before, 0);
    last = Read(after, 0);
    if (first && last) pair.left = IndexChange{*first, *last};
    return pair;
}

}  // namespace ds2
