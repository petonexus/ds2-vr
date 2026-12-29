#include "ds2/ledge_hands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ds2 {

float HookedBy(float above_eyes) {
    constexpr float kLow = -.60f, kHigh = .10f, kFlat = .44f, kHooked = 1.31f;  // 25 degrees at the hips, 75 from the eyes up
    return kFlat + (kHooked - kFlat) * std::clamp((above_eyes - kLow) / (kHigh - kLow), 0.f, 1.f);
}

std::optional<decima::StepUp> StepUpBefore(std::uintptr_t player) {
    static const auto tables = decima::ResolveRideTables();
    if (!tables) return {};
    const auto offer = decima::ReadStepUp(player, *tables);
    return offer ? offer : decima::ReadBarredStepUp(player, *tables);
}

void LedgeHands::Follow(const std::optional<decima::StepUp>& offer, const std::optional<decima::HandState>& held,
                        const decima::BodyFrame& body, const ArmAnchor& anchor, const GripPoses& grips, unsigned holding,
                        std::uint64_t now) noexcept {
    constexpr int kOnFoot = 1, kStepOn = 22;  // EDSPlayerActionStateExported
    // The offer goes away with the press, a few frames before the climb is the player's action.
    // A hand that holds the edge keeps it while the offer comes and goes.
    // For a second the light stays on as well: his went out now and then with an edge in front of him (23 December 2026, 13:53).
    constexpr std::uint64_t kSaidMs = 250, kGlideMs = 600, kShownMs = 1000, kHeldMs = 1500, kLongestClimbMs = 6000;
    constexpr float kInward = .02f, kUnder = .02f;  // the corner lies in the hollow of the hand, between the palm and the fingers
    // With a weapon out too: the hand that takes the edge has it put away first (xr::BodyFeed::PullLedge).
    const bool climbs = held && held->action == kStepOn, walks = held && held->action == kOnFoot;
    if (walks && offer) {
        edge_ = offer;
        seen_ = now;
        above_ = static_cast<float>(offer->edge[2] - body.position[2]);
    }
    const auto passed = now - std::min(now, seen_);
    holding_ = holding;
    ledge_.reset();
    handles_ = {};
    off_ = {};
    if (!edge_ || now < seen_ || (!climbs && !walks) || passed > (climbs ? kLongestClimbMs : holding ? kHeldMs : kShownMs)) {
        edge_.reset();
        places_ = {};
        return;
    }
    const auto axis = [&](core::Vec3 world) {
        const auto v = body.Direction(world);
        return core::Vec3{core::Dot(v, anchor.right), core::Dot(v, anchor.up), core::Dot(v, anchor.back)};
    };
    const auto& out = edge_->out;
    const core::Vec3 along{-out.y, out.x, 0};
    const core::Ledge ledge{anchor.FromEyes(body.Point(edge_->edge)), axis(along), climbs, climbs || passed <= kSaidMs};
    if (!std::isfinite(core::Length(ledge.at)) || !std::isfinite(core::Length(ledge.along))) return;
    if (climbs || passed <= kShownMs) ledge_ = ledge;
    if (!climbs && !holding && passed > kGlideMs) return void(places_ = {});
    for (std::size_t side = 0; side < handles_.size(); ++side) {
        if (grips[side]) off_[side] = ledge.Off(grips[side]->position);
        if (held->cargo[side] || (side && decima::WeaponOut(*held))) continue;  // the glove comes once the weapon has gone
        auto& place = places_[side];
        if (!(holding >> side & 1) || !place) {
            if (!grips[side]) continue;
            const double aside = std::clamp(core::Dot(grips[side]->position - ledge.at, ledge.along), -ledge.kAside, ledge.kAside);
            const auto& [x, y, z] = edge_->edge;
            place = std::array<double, 3>{x + along.x * aside - out.x * kInward, y + along.y * aside - out.y * kInward, z - kUnder};
        }
        // The palm on the face of the rock and the fingers up over its corner. The lower the edge, the more the palm comes down
        // on top of it. OpenXR: the fingers of a fist leave along -Y, the thumb is at -Z, and the palm faces +X of a left grip, -X
        // of a right.
        const auto at = anchor.FromEyes(body.Point(*place));
        const float tilt = HookedBy(at.y), c = std::cos(tilt), s = std::sin(tilt);
        const auto palm = axis({-out.x * s, -out.y * s, -c}), fingers = axis({-out.x * c, -out.y * c, s});
        const auto x = palm * (side ? -1.f : 1.f), y = fingers * -1.f;
        handles_[side] = core::Pose{core::FromAxes(x, y, core::Cross(x, y)), at};
    }
}

void LedgeHands::Say(core::Json& controls) const {
    if (!ledge_) return;
    char value[160];
    const auto& [at, along, climbing, offered] = *ledge_;
    std::snprintf(value, sizeof value, "[%.4f,%.4f,%.4f,%.4f,%.4f,%.4f]", at.x, at.y, at.z, along.x, along.y, along.z);
    controls.Raw("ledge", value).Add("ledge_climb", climbing);
    if (!offered) controls.Add("ledge_offered", false);
}

std::string LedgeHands::Report() const {
    core::Json json;
    json.Add("ok", true).Add("offered", ledge_ && ledge_->offered && !ledge_->climbing);
    json.Add("shown", ledge_.has_value()).Add("climbing", ledge_ && ledge_->climbing);
    if (above_) json.Add("last_above_feet_m", *above_);
    if (!edge_) return json.Text();
    char value[160];
    const auto& [x, y, z] = edge_->edge;
    std::snprintf(value, sizeof value, "[%.3f,%.3f,%.3f]", x, y, z);
    json.Raw("edge", value);
    std::snprintf(value, sizeof value, "[%.3f,%.3f]", edge_->out.x, edge_->out.y);
    json.Raw("out", value).Add("holding", holding_);
    if (ledge_) {
        std::snprintf(value, sizeof value, "[%.3f,%.3f,%.3f]", ledge_->at.x, ledge_->at.y, ledge_->at.z);
        json.Raw("grip", value);  // where a controller touches it, from the neutral eyes
    }
    constexpr std::array sides{"left_off_m", "right_off_m"};
    for (std::size_t side = 0; side < off_.size(); ++side) if (off_[side]) json.Add(sides[side], *off_[side]);
    return json.Text();
}

}  // namespace ds2
