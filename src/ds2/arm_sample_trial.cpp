#include "ds2/arm_sample_trial.h"

#include <algorithm>
#include <charconv>
#include <cmath>

#include "core/floor_reach.h"
#include "core/sleeve_clear.h"
#include "core/steady_eye.h"
#include "core/support_grip.h"
#include "decima/gun_holds.h"
#include "ds2/beside_head.h"
#include "ds2/level_frame.h"
#include "ds2/player_fit.h"
#include "ds2/virtual_stock.h"

namespace ds2 {
namespace {

std::string_view Take(std::string_view& arguments) {
    const auto first = arguments.find_first_not_of(" \t");
    if (first == arguments.npos) {
        arguments = {};
        return {};
    }
    arguments.remove_prefix(first);
    const auto size = std::min(arguments.find_first_of(" \t"), arguments.size());
    const auto word = arguments.substr(0, size);
    arguments.remove_prefix(size);
    return word;
}

bool Number(std::string_view word, auto& value) {
    if (word.empty()) return false;
    const auto end = word.data() + word.size();
    const auto parsed = std::from_chars(word.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

// "lost" or seven numbers.
bool ReadPose(std::string_view& remaining, std::optional<core::Pose>& read) {
    const auto first = Take(remaining);
    if (first == "lost") return true;
    core::Pose pose;
    auto& [q, position] = pose;
    if (!Number(first, position.x)) return false;
    for (float* value : {&position.y, &position.z, &q.x, &q.y, &q.z, &q.w}) if (!Number(Take(remaining), *value)) return false;
    const float norm = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!std::isfinite(core::Length(position)) || !(std::abs(norm - 1) < 0.01f)) return false;
    q = {q.x / norm, q.y / norm, q.z / norm, q.w / norm};
    read = pose;
    return true;
}

// A hand that is there also says how far its fingers are closed.
bool ReadHand(std::string_view& remaining, std::optional<core::Pose>& grip, core::HandCurl& curl) {
    if (!ReadPose(remaining, grip)) return false;
    if (!grip) return true;
    for (float* part : {&curl.index, &curl.grip, &curl.thumb}) {
        if (!Number(Take(remaining), *part) || !(*part >= 0 && *part <= 1)) return false;
    }
    return true;
}

// "lost", or the kind of the bar with the place on it and the way of the thumb.
bool ReadHold(std::string_view& remaining, std::optional<core::LadderHold>& read) {
    const auto kind = Take(remaining);
    if (kind == "lost") return true;
    core::LadderHold hold{.rail = kind == "rail"};
    if ((!hold.rail && kind != "rung") || !Number(Take(remaining), hold.along) || !Number(Take(remaining), hold.aside) ||
        !Number(Take(remaining), hold.way) || !(std::abs(hold.along) < 200) || !(std::abs(hold.aside) < 2) ||
        std::abs(hold.way) != 1) return false;
    read = hold;
    return true;
}

}  // namespace

std::optional<std::uint64_t> ParseArmId(std::string_view text) {
    std::uint64_t id = 0;
    if (!Number(Take(text), id) || !id || !Take(text).empty()) return {};
    return id;
}

std::optional<ArmPacket> ParseArmPacket(std::string_view arguments) {
    ArmPacket packet{};
    if (!Number(Take(arguments), packet.id) || !packet.id || !Number(Take(arguments), packet.tick)) return {};
    if (auto rest = arguments; Take(rest) == "neutral") return Take(rest).empty() ? std::optional{packet} : std::nullopt;
    if (!ReadPose(arguments, packet.head) || !ReadHand(arguments, packet.grips[0], packet.curls[0]) ||
        !ReadHand(arguments, packet.grips[1], packet.curls[1])) return {};
    auto extra = Take(arguments);
    if (extra == "floor") {
        float down = 0;
        if (!Number(Take(arguments), down) || !(down > 0 && down < 3)) return {};
        packet.floor = down;
        extra = Take(arguments);
    }
    if (extra == "pause") {
        if (!Number(Take(arguments), packet.paused) || !packet.paused || packet.paused > 3 ||
            ((packet.paused & 1) && !packet.grips[0]) || ((packet.paused & 2) && !packet.grips[1])) return {};
        extra = Take(arguments);
    }
    if (extra == "lever") {
        if (!packet.grips[1]) return {};
        packet.lever = true;
        extra = Take(arguments);
    }
    if (extra == "bars") {
        if (packet.lever || !Number(Take(arguments), packet.bars) || !packet.bars || packet.bars > 3 ||
            ((packet.bars & 1) && !packet.grips[0]) || ((packet.bars & 2) && !packet.grips[1])) return {};
        extra = Take(arguments);
    }
    if (extra == "ladder") {
        auto& [left, right] = packet.ladder;
        if (packet.lever || packet.bars || !ReadHold(arguments, left) || !ReadHold(arguments, right) || (!left && !right) ||
            (left && !packet.grips[0]) || (right && !packet.grips[1])) return {};
        extra = Take(arguments);
    }
    if (extra == "straps") {
        if (packet.lever || packet.ladder[0] || packet.ladder[1] || !Number(Take(arguments), packet.straps) || !packet.straps || packet.straps > 3 || (packet.straps & packet.bars) ||
            ((packet.straps & 1) && !packet.grips[0]) || ((packet.straps & 2) && !packet.grips[1])) return {};
        extra = Take(arguments);
    }
    if (extra == "raised") {
        if (!Number(Take(arguments), packet.raised) || !packet.raised || packet.raised > 3 || (packet.raised & (packet.straps | packet.bars)) ||
            ((packet.raised & 1) && !packet.grips[0]) || ((packet.raised & 2) && !packet.grips[1])) return {};
        extra = Take(arguments);
    }
    if (extra == "magazine") {
        if (!packet.grips[0]) return {};
        packet.magazine = true;
        extra = Take(arguments);
    }
    if (extra == "aim") {
        if (!packet.grips[1] || !ReadPose(arguments, packet.aim_right) || !packet.aim_right) return {};
        extra = Take(arguments);
    }
    if (extra.empty()) return packet;
    if (extra != "swing" || !packet.head) return {};
    for (std::size_t i = 0; i < packet.grips.size(); ++i) {
        const auto stamp = Take(arguments);
        if (stamp == "lost") continue;
        core::Swing swing{};
        auto& v = swing.velocity;
        // The right hand may open around a grenade just after the cameras lose it.
        if ((!packet.grips[i] && i == 0) || (packet.paused & (1u << i)) || !Number(stamp, swing.tick) || !swing.Pending(packet.tick) ||
            !Number(Take(arguments), v.x) || !Number(Take(arguments), v.y) || !Number(Take(arguments), v.z) ||
            !(core::Length(v) <= core::Swing::kMostSpeed + .01f) || core::Length(v) < 1.49f) return {};
        packet.swings[i] = swing;
    }
    if (!packet.swings[0] && !packet.swings[1]) return {};
    extra = Take(arguments);
    if (extra.empty()) return packet;
    if (extra != "spin") return {};
    for (auto& swing : packet.swings) {
        const auto x = Take(arguments);
        if (x == "lost") continue;
        if (!swing || !Number(x, swing->spin.x) || !Number(Take(arguments), swing->spin.y) ||
            !Number(Take(arguments), swing->spin.z) || !(core::Length(swing->spin) <= core::Swing::kMaxSpin)) return {};
    }
    return Take(arguments).empty() ? std::optional{packet} : std::nullopt;
}

std::optional<std::uint64_t> ParseArmDuration(std::string_view arguments) {
    std::uint64_t duration = 5000;
    const auto word = Take(arguments);
    if (!word.empty() && !Number(word, duration)) return {};
    if (!duration || duration > ArmSampleTrial::kMaximumMs || !Take(arguments).empty()) return {};
    return duration;
}

void ArmSampleTrial::ModelUnavailable() {
    magazine_fit_ = {};
    aim_weight_.Reset();
    if (support_) report_.support_block = SupportTransition{tick_.value_or(0), "model unavailable", {}};
    report_.current.reset();
    support_ = false;
}

void ArmSampleTrial::BlockSupport(const char* reason) {
    if (wants_support_ || support_) report_.support_block = SupportTransition{tick_.value_or(0), reason, {}};
    wants_support_ = support_ = resume_ = false;
    on_barrel_.reset();
    taken_at_.reset();
    fore_end_.reset();
    support_line_.reset();
}

void ArmSampleTrial::ClearTracking() {
    aim_weight_.Reset();
    equipped_ = {};
    support_ = wants_support_ = gripped_ = resume_ = false;  // a new lease starts with the hands off the gun
    on_barrel_.reset();
    taken_at_.reset();
    fore_end_.reset();
    support_line_.reset();
    aim_offset_ = {};
    aside_ = {};
    bolt_from_.reset();
    on_bolt_ = bolt_slide_ = elbow_swing_ = over_ = 0;
    magazine_ = false;
    magazine_fit_ = {};
    paused_ = 0;
    on_lever_ = false;
    bars_ = straps_ = raised_ = 0;
    on_straps_ = {};
    ladder_ = {};
    on_bar_ = {};
    grips_ = {};
    aim_right_.reset();
    tracked_wrists_ = {};
    swings_ = {};
    board_grips_ = 0;
    head_.reset();
    floor_.reset();
    standing_.reset();
    seated_ = 0;
    for (auto& fingers : fingers_) fingers.Reset();
    ModelUnavailable();
}

// Whether the support hand holds the gun so far from the barrel's line that the line between the hands is not the barrel's.
bool ArmSampleTrial::HandleBeside() const {
    if (equipped_.grip != decima::WeaponGrip::LongGun) return false;
    const auto place = HoldPlace(equipped_);
    return equipped_.grenade_launcher || (place && std::hypot(place->position.x, place->position.z) > .08f);
}

// As the game's own hands hold this gun. Until it has shown that, as its model says, and a heavy machine gun where the
// maintainer held it.
std::optional<core::Pose> ArmSampleTrial::HoldPlace(const Equipment& gun) const {
    const auto place = holds_.Of(gun.id);
    return place ? place : gun.heavy ? std::optional(core::kHeavyGunHold) : gun.mark;
}

// Not on a launcher, which has a handle, nor on a heavy gun, which has two places of its own. A magazine in the hand goes in first.
std::optional<core::BarrelHold> ArmSampleTrial::OnBarrel() const {
    if (equipped_.grip != decima::WeaponGrip::LongGun || equipped_.grenade_launcher || equipped_.heavy || !equipped_.barrel ||
        magazine_ || !grips_[0] || !grips_[1]) return {};
    const auto back = core::Conjugate(grips_[1]->orientation);
    const core::Pose hand{core::Multiply(back, grips_[0]->orientation), core::Rotate(back, grips_[0]->position - grips_[1]->position)};
    return core::HoldBarrel(*equipped_.barrel, hand, HoldPlace(equipped_).value_or(core::SupportGrip({}, true)), decima::SightAhead(equipped_.id));
}

void ArmSampleTrial::UpdateSupport() {
    constexpr float kHolds = 0.6f, kLets = 0.4f;
    constexpr float kNear = 0.2f;
    constexpr std::uint64_t kUnseenMs = 2000;  // as long as a magazine waits for a lost hand
    const bool cord = equipped_.grip == decima::WeaponGrip::Cord;
    const bool long_gun = equipped_.grip == decima::WeaponGrip::LongGun;
    const bool supported = cord || long_gun || equipped_.grip == decima::WeaponGrip::Pistol;
    const bool left_tracked = grips_[0] && !(paused_ & 1);
    const bool both = left_tracked && grips_[1] && !(paused_ & 2);
    const bool before = gripped_;
    if (grips_[0]) left_seen_ = *tick_;
    gripped_ = !left_tracked || curls_[0].grip >= (before ? kLets : kHolds);
    if (before && !gripped_) report_.support_open = SupportTransition{*tick_, "opened", {}};
    if (!both || !long_gun || equipped_.grenade_launcher || !wants_support_ ||
        curls_[0].grip < kLets || curls_[0].index < .7f || curls_[1].index > .06f)
        fore_end_.reset();
    if (!both || !equipped_.entity || !supported) {
        const auto* reason = !left_tracked ? "left tracking" : !both ? "right tracking" : "equipment unavailable";
        if (left_tracked && gripped_ && !before) report_.support_close = SupportTransition{*tick_, reason, {}};
        // A tracking gap or a missing weapon for a frame is no release: a hand that never opened takes the gun back. The grip of a
        // hand out of sight cannot be read, so after a while there it has let go.
        const bool hold = (wants_support_ || support_ || resume_) && !(paused_ & 1) && gripped_ && *tick_ - left_seen_ <= kUnseenMs;
        const auto taken = taken_at_;
        BlockSupport(reason);
        resume_ = hold;
        if (hold) taken_at_ = taken;
        return;
    }
    if (!gripped_ || !bolt_) bolt_from_.reset();
    if (!gripped_) {
        support_ = wants_support_ = resume_ = false;
        taken_at_.reset();
    } else if (!before || resume_) {
        if (!before) bolt_from_ = AtBolt();
        // Capture the position at the close. The corresponding model evaluation decides whether the hand is occupied.
        const auto gun = GunGrip();
        auto distance = core::SupportDistance(gun, grips_[0]->position, long_gun, equipped_.grenade_launcher);
        if (const auto place = long_gun ? HoldPlace(equipped_) : std::nullopt) {
            const auto axis = core::BarrelTowards(place->position);
            const auto there = core::DistanceAlongGun(gun, grips_[0]->position, core::Placed(gun, *place).position, axis);
            distance = axis.z < 0 ? there : std::min(distance, there);  // nothing to hold along the knuckles of a heavy gun
        }
        // Anywhere around the gun, before the first aim too, and the hand is drawn at the game's own place. One that was out of
        // sight keeps steering from where it closed.
        const bool plain = long_gun && !equipped_.grenade_launcher && !equipped_.heavy && !magazine_;
        if (plain && core::AroundLongGun(*grips_[1], grips_[0]->position)) {
            if (!before && (distance > kNear || OnBarrel()))
                taken_at_ = core::Rotate(core::Conjugate(grips_[1]->orientation), grips_[0]->position - grips_[1]->position);
            distance = std::min(distance, kNear);
        } else if (taken_at_) distance = std::min(distance, kNear);
        const bool at_bolt = bolt_ && long_gun && distance <= kNear && core::AtReceiver(*grips_[1], grips_[0]->position);
        // The far handle of a heavy gun is easy to miss with the arm stretched out.
        const float near = equipped_.heavy ? .28f : kNear;
        wants_support_ = cord || (distance <= near && !at_bolt);
        if (!before) report_.support_close = SupportTransition{*tick_, wants_support_ ? "near" : "too far", distance};
        resume_ = at_bolt;
        if (!wants_support_ && !resume_) taken_at_.reset();
        if (long_gun && !equipped_.grenade_launcher && wants_support_ && curls_[0].index >= .7f && curls_[1].index <= .06f)
            fore_end_ = core::ForeEndStart(*grips_[1], grips_[0]->position);
    }
    // Settled once in each hold. The measured place moves a little with the game's own hands, and the aim must not swing with it.
    if (!wants_support_) support_line_.reset();
    else if (!support_line_ && (equipped_.grenade_launcher || HoldPlace(equipped_)))
        support_line_ = HandleBeside() ? core::Rotate(core::Conjugate(grips_[1]->orientation), grips_[0]->position - grips_[1]->position)
                                       : core::Vec3{0, -1, 0};
}

bool ArmSampleTrial::Begin(std::uint64_t now, std::uint64_t id_seed, std::uint64_t duration_ms) {
    if (Refresh(now) || !duration_ms || duration_ms > kMaximumMs || now > UINT64_MAX - duration_ms || id_ == UINT64_MAX) return false;
    id_ = std::max(id_ + 1, id_seed);
    until_ = now + duration_ms;
    lease_ms_ = duration_ms;
    tick_.reset();
    report_ = {};
    ClearTracking();
    return true;
}

bool ArmSampleTrial::Refresh(std::uint64_t now) {
    if (until_ && now >= until_) Cancel();
    if (until_ && tick_ && (*tick_ > now || now - *tick_ >= kFreshnessMs)) ClearTracking();
    if (report_.current && (report_.current->input_tick > now || now - report_.current->input_tick >= kFreshnessMs)) {
        ModelUnavailable();
    }
    return until_ != 0;
}

ArmPacketReply ArmSampleTrial::Submit(const ArmPacket& packet, std::uint64_t now) {
    if (!Refresh(now) || packet.id != id_) return ArmPacketReply::Expired;
    if (packet.tick > now || now - packet.tick >= kFreshnessMs || (tick_ && packet.tick <= *tick_)) return ArmPacketReply::Stale;
    if (tick_ && packet.tick - *tick_ >= kFreshnessMs) ClearTracking();
    grips_ = packet.grips;
    aim_right_ = packet.aim_right;
    swings_ = packet.swings;
    curls_ = packet.curls;
    head_ = packet.head;
    floor_ = packet.floor;
    paused_ = packet.paused;
    on_lever_ = packet.lever;
    bars_ = packet.bars;
    straps_ = packet.straps;
    raised_ = packet.raised;
    ladder_ = packet.ladder;
    magazine_ = packet.magazine;
    if (paused_ || !head_ || !grips_[0] || !grips_[1]) magazine_fit_ = {};
    if (magazine_ || paused_ || !head_ || !grips_[0] || !grips_[1]) aim_weight_.Reset();
    if (!head_) {
        standing_.reset();
        if (report_.current) report_.current->torso.reset();
    }
    tick_ = packet.tick;
    until_ = now + lease_ms_;
    ++report_.packets;
    UpdateSupport();
    for (std::size_t side = 0; side < grips_.size(); ++side) {
        if (grips_[side]) continue;
        fingers_[side].Reset();
        if (report_.current) {
            report_.current->arms[side].reset();
            report_.current->grips[side].reset();
        }
    }
    if (report_.current && !report_.current->arms[0] && !report_.current->arms[1] && !report_.current->torso) report_.current.reset();
    return ArmPacketReply::Accepted;
}

bool ArmSampleTrial::End(std::uint64_t id) {
    if (!until_ || id != id_) return false;
    Cancel();
    return true;
}

void ArmSampleTrial::Cancel() {
    until_ = 0;
    ClearTracking();
}

decima::BodyMoves MovesOf(const ArmTrialFrame& frame, bool board, bool firearm) {
    decima::BodyMoves moves;
    if (frame.lift) moves.lower = frame.lift->lower;
    if (frame.torso) {
        moves.spine = frame.torso->spine;
        moves.clavicles = frame.torso->clavicles;
    }
    for (std::size_t side = 0; side < moves.arms.size(); ++side) {
        const auto& arm = frame.arms[side];
        if (!arm) continue;
        const auto& curl = frame.curls[side];
        moves.arms[side] = decima::ArmMove{arm->ik, decima::FingersAt(curl), frame.own[side], side == 1 && firearm ? curl.index : 0};
        if (frame.torso) {
            // The sleeve goes out with the arm that hangs on it.
            moves.arms[side]->shoulder_glide = (board ? arm->rider_glide : arm->glide) + arm->away;
            moves.arms[side]->socket_turn = arm->socket_turn;
        }
    }
    return moves;
}

// How far ahead of the right hand the left one is, while the bolt waits for it and it is as near as core::BoltPull reaches.
std::optional<float> ArmSampleTrial::AtBolt() const {
    if (!bolt_ || equipped_.grip != decima::WeaponGrip::LongGun || !grips_[0] || !grips_[1] ||
        !core::AtReceiver(*grips_[1], grips_[0]->position)) return {};
    const auto off = grips_[0]->position - grips_[1]->position;
    const auto barrel = core::Rotate(grips_[1]->orientation, {0, -1, 0});
    const float ahead = core::Dot(off, barrel);
    return ahead > -.16f && core::Length(off - barrel * ahead) < .24f ? std::optional(ahead) : std::nullopt;
}

// The hand that pulls the bolt goes onto it and off again in a moment. Input keeps reading the controller.
void ArmSampleTrial::DrawBoltHand(GripPoses& reaching, float elapsed) {
    constexpr float kGlideMs = 120, kSlideMs = 25;
    const bool pulls = bolt_from_ && grips_[0] && grips_[1] && !wants_support_;
    on_bolt_ = std::clamp(on_bolt_ + (pulls ? elapsed : -elapsed) / kGlideMs, 0.f, 1.f);
    if (on_bolt_ <= 0) bolt_slide_ = 0;
    if (on_bolt_ <= 0 || !reaching[0] || !reaching[1] || wants_support_) return;
    if (pulls) {
        const auto& right = *grips_[1];
        const float along = core::Dot(grips_[0]->position - right.position, core::Rotate(right.orientation, {0, -1, 0}));
        bolt_from_ = std::max(*bolt_from_, along);
        bolt_slide_ = core::Eased(bolt_slide_, core::BoltSlide(*bolt_from_ - along), elapsed, kSlideMs);
    }
    const auto on_gun = core::Placed(*reaching[1], core::BoltHold(bolt_slide_));
    auto& hand = *reaching[0];
    hand = {core::Between(hand.orientation, on_gun.orientation, on_bolt_), hand.position + (on_gun.position - hand.position) * on_bolt_};
}

constexpr float kOverMs = 150;  // of a wrist on its way over the barrel, and back when the hand lets go

// Where the hand is drawn on the barrel: where it closed, with the wrist on the side that the arm comes from.
core::Pose ArmSampleTrial::OnBarrelNow(const ArmAnchor& anchor, const core::Pose& right, float elapsed) {
    if (!equipped_.barrel || !report_.current || !report_.current->arms[0]) return *on_barrel_;
    const auto off = report_.current->arms[0]->shoulder - anchor.eyes;
    const core::Vec3 shoulder{core::Dot(off, anchor.right), core::Dot(off, anchor.up), core::Dot(off, anchor.back)};
    crossed_ = core::ComesAcross(*equipped_.barrel, *on_barrel_, core::Rotate(core::Conjugate(right.orientation), shoulder - right.position), crossed_);
    over_ = core::Eased(over_, crossed_ ? 1.f : 0.f, elapsed, kOverMs);
    crossing_ = core::Multiply(core::Conjugate(on_barrel_->orientation), core::CrossedOver(*equipped_.barrel, *on_barrel_).orientation);
    return {core::Multiply(on_barrel_->orientation, core::Between({}, crossing_, over_)), on_barrel_->position};
}

// The rest is the elbow's: it comes round until the sleeve passes the gun, and goes back when the hand lets go.
void ArmSampleTrial::SwingElbow(const RetargetedArms& arms, bool on_barrel, const ArmAnchor& anchor, const GripPoses& drawn, float elapsed) {
    constexpr float kSwingMs = 200, kRest = .005f;
    float wanted = 0;
    if (on_barrel && arms[0] && drawn[1] && equipped_.barrel) {
        const auto axes = core::FromAxes(anchor.right, anchor.up, anchor.back);
        const core::GunBody gun(core::Placed({axes, anchor.eyes}, *drawn[1]), *equipped_.barrel);
        wanted = core::SleeveSwing({arms[0]->ik.solved_shoulder, arms[0]->ik.solved_elbow, arms[0]->ik.solved_wrist}, gun, anchor.up, elbow_swing_);
    }
    elbow_swing_ = core::Eased(elbow_swing_, wanted, elapsed, kSwingMs);
    if (wanted == 0 && std::abs(elbow_swing_) < kRest) elbow_swing_ = 0;
    if (!on_barrel) over_ = over_ > kRest ? core::Eased(over_, 0, elapsed, kOverMs) : 0;
}

bool ArmSampleTrial::Observe(const decima::ArmPoseSample& native, const ArmAnchor& anchor, std::array<bool, 2> holding, std::uint64_t now,
                             Equipment weapon, ArmView view, std::optional<Lever> lever,
                             const std::array<std::optional<core::Pose>, 2>& handles,
                             const std::optional<core::MagazineReading>& magazine) {
    if (!Refresh(now) || !tick_) return false;
    const bool cord = weapon.entity && weapon.grip == decima::WeaponGrip::Cord;
    if (cord) holding = {true, true};
    constexpr float kStandMs = 120, kTakeMs = 80;
    const auto elapsed = static_cast<float>(now - std::min(now, observed_));
    // Every rifle has a fore-end. A launcher may have a handle beside it, or none: only the game's own hands tell where.
    const bool unknown = weapon.grenade_launcher && !HoldPlace(weapon);
    const bool on_gun = support_ && weapon.aimed && !unknown && weapon == equipped_ && weapon.grip == decima::WeaponGrip::LongGun && (weapon.grenade_launcher || weapon.heavy);
    for (std::size_t side = 0; side < own_.size(); ++side) {
        own_[side] = core::Eased(own_[side], (holding[side] && !cargo_[side]) || (side == 0 && on_gun) ? 0.0f : 1.0f, elapsed, kTakeMs);
    }
    observed_ = now;
    const float upright = core::Eased(standing_ ? upright_ : 0, 1, standing_ ? static_cast<float>(now - *standing_) : 0, kStandMs);
    // Getting on or off moves the shoulders 10 cm under the same head. A trunk that is already up glides there. In the cab he sat
    // so far under his eyes that a look down went into the open neck (23 December, 37:59). There his trunk grows to his size too, out
    // of the seat. The eyes learn their place from the game's camera first (steady_camera.cpp), and that goes along with his head.
    constexpr float kSeatKnownMs = 1000, kGrowsMs = 300;
    const bool cab = view == ArmView::Cab, on_foot = view == ArmView::OnFoot;
    seated_ = cab ? std::min(seated_ + std::min(elapsed, 100.f), 2 * kSeatKnownMs) : 0;
    const bool grown = on_foot || seated_ > kSeatKnownMs;
    const auto stands = cab ? grown ? ArmView::OnFoot : ArmView::Vehicle : view;
    const float hangs = grown ? 1.f : 0.f;
    behind_ = standing_ ? core::Eased(behind_, hangs, elapsed, cab && grown ? kGrowsMs : kStandMs) : hangs;
    legs_ = standing_ ? core::Eased(legs_, cab ? 0.f : 1.f, elapsed, kStandMs) : cab ? 0.f : 1.f;
    // A body of the player's height first, and then its trunk and arms. On another ride the seat holds the hips.
    const auto fit = PlayerFit();
    const float lower = fit.Get(core::FitKey::ShouldersLower) / 100;
    auto size = SizeFor(static_cast<float>(core::SteadyEye::kStanding) + fit.Get(core::FitKey::CameraHeight) / 100, lower);
    size.legs *= legs_;
    const float made = upright * behind_;
    if (!head_) calm_ = {};
    // A board that leans into a bend takes the model with it, and the eyes stay level (level_frame.h).
    const float rides = view == ArmView::Board ? 1.f : 0.f;
    leans_ = standing_ ? core::Eased(leans_, rides, elapsed, kStandMs) : rides;
    constexpr core::Vec3 kUp{0, 0, 1};
    const LevelFrame level{leans_ > .005f ? kUp + (anchor.up - kUp) * leans_ : kUp};
    const auto stood = level.Into(native);
    auto eyes = level.Into(anchor);
    eyes.shoulders_lower = lower;
    auto calm = calm_.Follow(stood, eyes, head_.value_or(core::Pose{}), view == ArmView::Board && head_, elapsed);
    if (cab) calm.hips = LowSeat(stood, eyes, size).hips * made;
    auto lift = head_ ? LiftBody(stood, eyes, *head_, size, made, wall_, rungs_, calm) : std::nullopt;
    auto torso = head_ ? StandUnderHead(lift ? Lifted(stood, *lift) : stood, eyes, *head_, upright, stands, behind_, lift ? made : 0, lift ? calm.part : 0)
                       : std::nullopt;
    if (lift) lift = level.Back(*lift);
    if (torso) torso = level.Back(*torso);
    const auto pose = lift ? Lifted(native, *lift) : native;
    if (torso) {
        standing_ = now;
        upright_ = upright;
    } else {
        standing_.reset();
    }
    auto drawn = grips_;
    // The model stands on the game's ground, so the height of the eyes in it is that of the view over the ground.
    if (floor_ && on_foot)
        for (auto& grip : drawn) if (grip) grip->position.y -= core::FloorDrop(*floor_ + grip->position.y, *floor_, anchor.eyes.z);
    const bool on_lever = on_lever_ && lever && drawn[1];
    auto places = handles;
    if (lever) places[1] = GripOn(*lever, anchor);
    // The straps lie on the chest that is drawn, so their place is not known before the trunk is.
    const unsigned straps = on_foot && !pod_ ? straps_ : 0;
    on_straps_.Follow(pose, anchor, torso, drawn, straps, elapsed);
    for (std::size_t side = 0; side < places.size(); ++side)
        if (const auto& strap = on_straps_.handles()[side]; strap && !(bars_ >> side & 1)) places[side] = strap;
    const unsigned held = on_lever ? 2u : pod_ ? 3u : bars_ | straps | (ladder_[0] ? 1u : 0u) | (ladder_[1] ? 2u : 0u);
    for (std::size_t side = 0; side < drawn.size(); ++side) {
        auto& part = on_bar_[side];
        if (!places[side] || !drawn[side]) {
            part = 0;
            continue;
        }
        // Onto the handle and off it again in a moment, and between the two nothing of the controller's own movement.
        const float step = elapsed / kTakeMs;
        part = held >> side & 1 ? std::min(1.f, part + step) : std::max(0.f, part - step);
        if (part <= 0) continue;
        const auto& handle = *places[side];
        auto& hand = *drawn[side];
        hand = part >= 1 ? handle : core::Pose{core::Between(hand.orientation, handle.orientation, part),
                                              hand.position + (handle.position - hand.position) * part};
    }
    auto reaching = drawn;
    if (weapon != equipped_) {
        magazine_fit_ = {};
        aim_weight_.Reset();
        equipped_ = weapon;
        aim_offset_ = {};
        hold_.reset();
        BlockSupport("equipment changed");
        gripped_ = true;  // changing weapons with a closed grip cannot transfer the support
        UpdateSupport();
    }
    equipped_.heavy = weapon.heavy;
    equipped_.barrel = weapon.barrel;
    equipped_.mark = weapon.mark;
    const bool left_busy = holding[0];
    if (left_busy && !cord) BlockSupport("left hand occupied");
    const bool rifle = weapon.entity && weapon.grip == decima::WeaponGrip::LongGun && reaching[1];
    const bool steady = rifle && weapon.aimed && on_foot && head_ && grips_[0] && !paused_ && !held && !left_busy &&
                        !magazine_ && !bolt_ && !bolt_from_ && !on_bolt_;
    if (!steady) aim_weight_.Reset();
    if (rifle) {
        // Keep smoothing a voluntary opening. An occupied or untracked hand relinquishes aim immediately.
        if (left_busy || paused_ || !grips_[0]) aim_offset_ = {};
        core::Quat target;
        if (wants_support_) {
            const auto& right = *grips_[1];
            auto span = grips_[0]->position - right.position;
            const auto front = HoldPlace(weapon);
            const auto barrel = core::Rotate(right.orientation, front ? core::BarrelTowards(front->position) : core::Vec3{0, -1, 0});
            // Taken somewhere else on the gun, the hand steers as if it had closed at the place where it is drawn.
            std::optional<core::Vec3> from;
            if (taken_at_) {
                const auto at = front.value_or(core::SupportGrip({}, true)).position;
                from = at * (1.f / core::Length(at));
                span = span + core::Rotate(right.orientation, at - *taken_at_);
            }
            const float length = core::Length(span);
            // Keep the shooting hand's roll and ease back to its own direction as the grips come together.
            constexpr float kClose = .08f, kSupport = .265f;
            const float forward = core::Dot(span, barrel);
            if (length > kClose && forward > kClose) {
                // With a handle beside the barrel, as a launcher's, the line between the hands is not the barrel's. Turning the
                // gun by how far that line has moved since the hand closed steadies the wrist without pulling the shot aside.
                const auto line = from ? core::Rotate(right.orientation, *from) : support_line_ ? core::Rotate(right.orientation, *support_line_) : barrel;
                const auto turn = core::RotationBetween(line, span * (1.f / length));
                target = core::Between({}, turn, std::min(1.f, (forward - kClose) / (kSupport - kClose)));
            }
        }
        aim_offset_ = core::Between(aim_offset_, target, core::Eased(0.f, 1.f, elapsed, kTakeMs));
        auto& right = *reaching[1];
        right.orientation = core::Multiply(aim_offset_, right.orientation);
        // Both the IK and the muzzle reference use this pose. Gestures continue to use grips_.
        if (steady) {
            // Use one angular filter for the saved preference and the Dev trial. The stock
            // changes only its strength, never the target direction or either hand's position.
            float weight = fit.On(core::FitKey::AimWeight) ? 1.f : 0.f;
            if (weight == 0 && virtual_stock.On() && support_ && wants_support_ && torso && !weapon.grenade_launcher && !weapon.heavy) {
                const auto shoulder = core::Apply(torso->shoulders, pose.joints[3].model);
                weight = StockContact(weapon.id, right, anchor.FromEyes(shoulder));
            }
            if (weight > 0) right.orientation = aim_weight_.Follow(right.orientation, now, wants_support_, *tick_, weight);
            else aim_weight_.Reset();
        }
        const auto box = head_ ? decima::ShoulderBox(weapon.id) : std::nullopt;
        aside_ = aside_ + ((box ? BesideHead(*box, right, *head_) : core::Vec3{}) - aside_) * core::Eased(0.f, 1.f, elapsed, kTakeMs);
        right.position = right.position + aside_;
        holds_.See(weapon.id, weapon.aimed && !left_busy, pose, now);
    } else aim_offset_ = {}, aside_ = {};
    const auto measured = rifle ? holds_.Of(weapon.id) : std::nullopt;
    report_.hold = measured ? std::optional(SupportPlace{weapon.id, *measured}) : std::nullopt;
    const auto known = rifle ? HoldPlace(weapon) : std::nullopt;
    const bool on_barrel = rifle && wants_support_ && on_barrel_ && reaching[0];
    // A hand that has let go brings its wrist back by itself, and one that closes starts from there.
    if (over_ > 0 && reaching[0]) reaching[0]->orientation = core::Multiply(reaching[0]->orientation, core::Between({}, crossing_, over_));
    const auto place = on_barrel ? OnBarrelNow(anchor, *reaching[1], elapsed) : known.value_or(core::SupportGrip({}, rifle, weapon.grenade_launcher));
    if (rifle && taken_at_ && wants_support_ && !support_ && reaching[0]) {  // from its controller
        const auto back = core::Conjugate(reaching[1]->orientation);
        hold_ = core::Pose{core::Multiply(back, reaching[0]->orientation), core::Rotate(back, reaching[0]->position - reaching[1]->position)};
    } else if (!support_ || !hold_) hold_ = place;
    else {
        const float part = core::Eased(0.f, 1.f, elapsed, kTakeMs);
        hold_ = core::Pose{core::Between(hold_->orientation, place.orientation, part),
                           hold_->position + (place.position - hold_->position) * part};
    }
    if (wants_support_) {
        if (cord) {
            reaching[0] = core::CordGrip(*grips_[0], *grips_[1], false);
            reaching[1] = core::CordGrip(*grips_[1], *grips_[0], true);
        } else {
            if (unknown) {  // the hand stays at its controller, and glides from there once a place is known
                const auto back = core::Conjugate(reaching[1]->orientation);
                hold_ = core::Pose{core::Multiply(back, reaching[0]->orientation),
                                   core::Rotate(back, reaching[0]->position - reaching[1]->position)};
            }
            reaching[0] = core::Placed(*reaching[1], *hold_);
            // Slide only the visual palm along the posed barrel. Preserve the raw hand and aim for input.
            if (fore_end_) {
                const auto& right = *grips_[1];
                const auto back = core::Rotate(right.orientation, {0, 1, 0});
                const float pull = *fore_end_ + core::Dot(grips_[0]->position - right.position, back);
                const auto posed_back = core::Rotate(reaching[1]->orientation, {0, 1, 0});
                reaching[0]->position = reaching[0]->position + posed_back * std::clamp(pull - .01f, 0.f, .14f);
            }
        }
    }
    if (rifle && !left_busy) DrawBoltHand(reaching, elapsed);
    // Only the solver sees the calibrated grip. Preserve both incoming controllers for all gestures and gun handling.
    if (!weapon.CanFitMagazine() || !drawn[1] || !on_foot || !head_ || paused_ || held || wants_support_ || left_busy || !reaching[0] || bolt_from_) {
        magazine_fit_ = {};
    } else if (magazine_ && magazine) {
        const core::Pose room{core::FromAxes(anchor.right, anchor.up, anchor.back), anchor.eyes};
        // The guide followed the right controller before the rifle moved aside to clear the head.
        const auto guide = core::MagazineGuide(*drawn[1], rifle && decima::RearMagazine(weapon.id));
        magazine_fit_.Draw(now, *magazine, room, guide, *reaching[0], rifle, fit.On(core::FitKey::PhysicalReload));
    } else if (!magazine_ && !gripped_) {
        magazine_fit_.Open(now, *drawn[1], *reaching[0]);
    } else magazine_fit_ = {};
    const bool board = view == ArmView::Board;
    // Board reach is relative to the rider's shoulders. The next posture has a different anchor.
    board_grips_ = board ? core::Eased(board_grips_, 1.f, elapsed, kStandMs) : 0.f;
    // As much lower as they are drawn, as in Stand. Where a seat or the room holds the hips that is nothing.
    const ArmAnchor his{anchor.eyes, anchor.right, anchor.up, anchor.back, lift && torso ? lower * std::max(made, calm.part) : 0};
    const auto grip_anchor = torso && board_grips_ > 0 ? BoardGripAnchor(pose, his, *torso, board_grips_) : his;
    for (std::size_t side = 0; side < tracked_wrists_.size(); ++side) tracked_wrists_[side] |= pose.hands[side].has_value();
    const auto reach = [&](float swing) {
        return ReachGrips(pose, grip_anchor, reaching, torso, wants_support_ && !cord, tracked_wrists_, on_lever, {swing, over_});
    };
    auto arms = reach(0);
    SwingElbow(arms, on_barrel, grip_anchor, reaching, elapsed);
    if (elbow_swing_ != 0) arms = reach(elbow_swing_);
    if (board && torso) AimBoardSleeves(pose, *torso, arms);
    const bool confirmed = wants_support_ && arms[0] && arms[1];
    if (confirmed && !support_) report_.support_confirm = SupportTransition{*tick_, "both wrists solved", {}};
    if (!confirmed && wants_support_) report_.support_block = SupportTransition{*tick_, "wrist solve unavailable", {}};
    support_ = confirmed;
    report_.barrel = taken_at_ && support_ ? std::optional(SupportPlace{weapon.id, place}) : std::nullopt;
    if (!arms[0] && !arms[1] && !torso) {
        ModelUnavailable();
        return false;
    }
    if (lift) {
        if (torso) torso = FromNative(*torso, *lift);
        for (auto& arm : arms) {
            if (!arm) continue;
            for (auto* move : {&arm->ik.upper, &arm->ik.forearm, &arm->ik.hand}) *move = FromNative(*move, lift->chest());
        }
    }
    report_.current = ArmTrialFrame{now, *tick_, arms, {}, torso, own_};
    if (torso) report_.current->lift = lift;
    report_.current->anchor = grip_anchor;
    if (rifle && arms[1]) {
        report_.current->gun_orientation = reaching[1]->orientation;
        report_.current->gun_aside = grip_anchor.right * aside_.x + grip_anchor.up * aside_.y + grip_anchor.back * aside_.z;
    }
    for (std::size_t side = 0; side < grips_.size(); ++side) {
        if (const auto& grip = drawn[side]) {
            const auto& at = grip->position;
            report_.current->grips[side] = grip_anchor.eyes + grip_anchor.right * at.x + grip_anchor.up * at.y + grip_anchor.back * at.z;
            if (const auto& swing = swings_[side]) {
                const auto into_model = [&](core::Vec3 v) { return anchor.right * v.x + anchor.up * v.y + anchor.back * v.z; };
                report_.current->swings[side] = core::Swing{swing->tick, into_model(swing->velocity), into_model(swing->spin)};
            }
        }
    }
    for (std::size_t side = 0; side < arms.size(); ++side) {
        if (!arms[side]) continue;
        ++report_.solved[side];
        // Round the lever the whole hand is closed, as far as the shaft leaves room, also with the index off the trigger.
        constexpr core::HandCurl kRound{.85f, .85f, .85f};
        auto curl = on_lever && side ? kRound : curls_[side];
        if (ladder_[side]) curl = core::Around(curl, core::kAroundRung);
        else if (on_foot && on_bar_[side] > 0 && !on_straps_.handles()[side]) curl = core::Around(curl, core::kOverLedge);
        else if (cargo_[side]) curl = core::Around(curl, *cargo_[side]);
        else if (side == 0 && magazine_) curl = core::Around(curl, core::kAroundMagazine);
        else if (side == 0 && support_ && rifle && !weapon.grenade_launcher && !weapon.heavy) curl = core::Around(curl, core::kAroundBarrel);
        else if (side == 0 && (bolt_from_ || AtBolt())) curl = core::Around(curl, core::kAroundBolt);
        else if (raised_ >> side & 1) curl = core::kThumbUpCurl;
        report_.current->curls[side] = fingers_[side].Step(now, curl);
    }
    if (!report_.first) report_.first = report_.current;
    report_.last = report_.current;
    return true;
}

}  // namespace ds2
