#include "ds2/arm_report.h"

#include <array>
#include <cstddef>
#include <cstdio>

#include "core/json.h"
#include "decima/camera_look.h"
#include "decima/ride_offer.h"
#include "ds2/blow_gate.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

std::string Vector(core::Vec3 point) {
    char value[100];
    std::snprintf(value, sizeof value, "[%.9g,%.9g,%.9g]", point.x, point.y, point.z);
    return value;
}

std::string Axes(const ArmAnchor& anchor) {
    return core::Json().Raw("eyes", Vector(anchor.eyes)).Raw("right", Vector(anchor.right)).Raw("up", Vector(anchor.up))
        .Raw("back", Vector(anchor.back)).Text();
}

}  // namespace

std::string Describe(const std::optional<Observation>& observation) {
    if (!observation) return "null";
    constexpr std::array labels{"left_shoulder", "left_elbow", "left_wrist", "right_shoulder", "right_elbow", "right_wrist"};
    core::Json joints, tips, sockets, spine, knuckles;
    const auto& [tick, pose, eyes] = *observation;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const auto& point = pose.joints[i];
        joints.Raw(labels[i], core::Json().Add("index", pose.map.indices[i])
                                        .Raw("from_local", Vector(point.from_local)).Raw("model", Vector(point.model))
                                        .Add("difference", point.difference).Text());
    }
    constexpr std::array sides{"left", "right"};
    constexpr std::array<const char*, decima::kFingers> fingers{"thumb", "index", "middle", "ring", "little"};
    for (std::size_t side = 0; side < sides.size(); ++side) {
        if (pose.sockets[side]) sockets.Raw(sides[side], Vector(*pose.sockets[side]));
        if (!pose.hands[side]) continue;
        const auto& points = *pose.hands[side];
        knuckles.Raw(sides[side], core::Json().Raw("index", Vector(points.index)).Raw("middle", Vector(points.middle))
            .Raw("little", Vector(points.little)).Text());
        core::Json hand;
        for (std::size_t i = 0; i < fingers.size(); ++i) {
            const auto& tip = pose.hands[side]->tips[i];
            hand.Raw(fingers[i], core::Json().Raw("model", Vector(tip.model)).Add("difference", tip.difference).Text());
        }
        tips.Raw(sides[side], hand.Text());
    }
    if (pose.spine) {
        for (std::size_t i = 0; i < pose.spine->size(); ++i)
            spine.Raw(std::to_string(i), Vector((*pose.spine)[i]));
    }
    core::Json legs;
    constexpr std::array parts{"_thigh", "_shin", "_foot"};
    if (pose.legs) legs.Raw("hips", Vector(pose.legs->hips));
    for (std::size_t i = 0; pose.legs && i < 6; ++i) legs.Raw(std::string(sides[i / 3]) + parts[i % 3], Vector(pose.legs->joints[i / 3][i % 3]));
    return core::Json().Add("tick", tick).Add("layout", pose.map.layout).Add("joint_count", pose.map.joint_count)
        .Raw("spine", spine.Text()).Raw("legs", legs.Text())
        .Raw("joints", joints.Text()).Raw("fingertips", tips.Text()).Raw("knuckles", knuckles.Text())
        .Raw("sockets", sockets.Text()).Raw("anchor", eyes ? Axes(*eyes) : "null").Text();
}

std::string DescribeTrialFrame(const std::optional<ArmTrialFrame>& sample) {
    if (!sample) return "null";
    const auto arm = [](const std::optional<RetargetedArm>& value) {
        if (!value) return std::string("null");
        return core::Json().Add("state", value->ik.status == core::ArmIkStatus::Clamped ? "clamped" : "ok")
            .Raw("shoulder", Vector(value->shoulder)).Raw("elbow", Vector(value->ik.solved_elbow))
            .Raw("wrist", Vector(value->ik.solved_wrist)).Raw("glide", Vector(value->glide)).Raw("away", Vector(value->away))
            .Add("turns_socket", value->socket_turn.has_value()).Text();
    };
    return core::Json().Add("tick", sample->tick).Add("input_tick", sample->input_tick)
        .Add("collar_turn", sample->torso ? sample->torso->collar_turn : 0.f).Add("lift", sample->lift ? sample->lift->chest().z : 0.f)
        .Raw("anchor", Axes(sample->anchor))
        .Raw("left", arm(sample->arms[0])).Raw("right", arm(sample->arms[1]))
        .Raw("gun_axis", sample->gun_orientation ? Vector(core::Rotate(*sample->gun_orientation, {0, -1, 0})) : "null")
        .Raw("left_grip", sample->grips[0] ? Vector(*sample->grips[0]) : "null")
        .Raw("right_grip", sample->grips[1] ? Vector(*sample->grips[1]) : "null").Text();
}

std::string Describe(const std::optional<decima::HandState>& held, bool board) {
    if (!held) return "null";
    const auto holding = decima::HoldingHands(*held);
    std::string flags;
    for (const auto word : held->flags) {
        char text[12];
        std::snprintf(text, sizeof text, "%s%08x", flags.empty() ? "" : " ", word);
        flags += text;
    }
    return core::Json().Add("left", holding[0]).Add("right", holding[1]).Add("cargo_left", held->cargo[0])
        .Add("cargo_right", held->cargo[1]).Add("action", held->action).Add("board", board).Add("flags", flags).Text();
}

std::string Describe(const std::optional<SupportTransition>& event) {
    if (!event) return "null";
    core::Json json;
    json.Add("input_tick", event->tick).Add("reason", event->reason);
    if (event->distance) json.Add("distance_m", *event->distance);
    return json.Text();
}

std::string Describe(const std::optional<NativeSupportHand>& sample) {
    if (!sample) return "null";
    const auto straps = decima::StrapHands(sample->hands);
    return core::Json().Add("tick", sample->tick).Add("preserved", sample->preserved).Add("left_strap", straps[0])
        .Add("weapon_state", sample->weapon_state).Raw("hands", Describe(sample->hands, false)).Text();
}

std::string DescribeMelee(const FightingReport& melee, const EscapeChoices& choices) {
    const auto gate = core::Json().Add("chosen", choices.chosen).Add("restricted", choices.restricted)
        .Add("unreadable", choices.unreadable).Add("filtered", choices.filtered).Add("last", choices.last).Text();
    return core::Json().Add("count", melee.count).Add("tick", melee.tick)
        .Add("move", decima::FightingMoveName(melee.request)).Add("native", melee.request).Raw("gate", gate).Text();
}

std::string DescribeOffers(const decima::MechanicsOffers& state, std::uintptr_t base, const std::string& ride) {
    std::string rows = "[";
    for (const auto& record : state.selected) {
        if (!record) continue;
        if (rows.size() > 1) rows += ',';
        auto row = core::Json().Add("function", record->function).Add("key", record->key).Add("ticket", record->ticket)
            .Add("hold_flag", record->hold).Add("tap_flag", record->tap).Add("disabled", record->disabled);
        if (base && record->owner_table >= base) row.Add("owner_table_rva", std::to_string(record->owner_table - base));
        rows += row.Text();
    }
    return core::Json().Add("ok", true).Add("action", state.action).Raw("offers", rows + ']').Raw("ride", ride).Text();
}

}  // namespace ds2
