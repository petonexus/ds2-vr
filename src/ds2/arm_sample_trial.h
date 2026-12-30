#pragma once

#include <cstdint>
#include <string_view>

#include "core/aim_weight.h"
#include "core/barrel_hold.h"
#include "core/hand_curl.h"
#include "core/ladder_hold.h"
#include "core/magazine_fit.h"
#include "core/throw_motion.h"
#include "decima/gun_aim.h"
#include "ds2/arm_retarget.h"
#include "ds2/board_calm.h"
#include "ds2/body_lift.h"
#include "ds2/cab_lever.h"
#include "ds2/strap_hands.h"
#include "ds2/support_hold.h"

namespace ds2 {

struct Equipment {
    std::uintptr_t entity = 0;  // identity only, never dereferenced
    decima::WeaponGrip grip = decima::WeaponGrip::Other;
    bool grenade_launcher = false;
    std::uint16_t id = 0;
    bool aimed = false;  // by the game, which has both hands on it then. Not a part of what it is.
    bool heavy = false;  // a machine gun that hangs from the right fist, its barrel along the thumb
    std::optional<core::BarrelLine> barrel{};  // of a long gun, in the axes of the right grip, once the game has aimed it
    std::optional<core::Pose> mark{};  // the place of the left hand that the gun's model gives, in the same axes
    bool CanFitMagazine() const {
        return entity && id && !grenade_launcher && !heavy &&
               (grip == decima::WeaponGrip::LongGun || grip == decima::WeaponGrip::Pistol);
    }
    bool operator==(const Equipment& other) const {
        return entity == other.entity && grip == other.grip && grenade_launcher == other.grenade_launcher && id == other.id;
    }
};

struct ArmPacket {
    std::uint64_t id, tick;
    GripPoses grips;
    std::array<core::HandCurl, 2> curls{};
    std::optional<core::Pose> head{};
    std::array<std::optional<core::Swing>, 2> swings{};
    std::optional<float> floor{};  // metres from the neutral eyes down to the real floor
    unsigned paused = 0;  // pressure not available to cargo, bits 0 left and 1 right
    std::optional<core::Pose> aim_right{};
    bool lever = false;  // the right hand holds the truck's lever
    unsigned bars = 0;   // hands that hold the motorcycle's handlebar or an edge, bits 0 left and 1 right
    unsigned straps = 0;    // hands on the straps of the backpack, the same bits
    unsigned raised = 0;    // hands that show a thumb up, the same bits
    bool magazine = false;  // the left hand carries a magazine, so its fingers are drawn round it
    core::LadderHolds ladder{};  // where each hand holds a ladder
};

std::optional<std::uint64_t> ParseArmId(std::string_view text);
std::optional<ArmPacket> ParseArmPacket(std::string_view arguments);
// "[ms]" up to kMaximumMs, or five seconds.
std::optional<std::uint64_t> ParseArmDuration(std::string_view arguments);

enum class ArmPacketReply { Accepted, Stale, Expired };

struct ArmTrialFrame {
    std::uint64_t tick, input_tick;
    RetargetedArms arms;
    std::array<core::HandCurl, 2> curls{};  // where the fingers are now, on their way to the controller's
    std::optional<Torso> torso{};
    std::array<float, 2> own{1, 1};  // how far the fingers are the player's, and not those of the game
    std::array<std::optional<core::Vec3>, 2> grips{};  // where each controller is in the model, though no arm reach it
    std::array<std::optional<core::Swing>, 2> swings{};  // release velocity in model axes
    std::optional<core::Quat> gun_orientation;  // the wrist that was posed, in the XR anchor's axes
    core::Vec3 gun_aside{};  // and how far it went from the controller to keep a launcher off the face, in the model
    ArmAnchor anchor{};
    std::optional<BodyLift> lift{};  // already part of the moves above; the hips and the legs are its own
};
// What to write for this frame. `firearm` is one that takes the trigger finger, and a board rider lifts a sleeve with a high reach.
decima::BodyMoves MovesOf(const ArmTrialFrame& frame, bool board, bool firearm);
struct SupportTransition {
    std::uint64_t tick;
    const char* reason;
    std::optional<float> distance;
};
struct ArmTrialReport {
    unsigned packets = 0;
    std::array<unsigned, 2> solved{};
    std::optional<ArmTrialFrame> first, last, current;
    std::optional<SupportTransition> support_open, support_close, support_block, support_confirm;
    std::optional<SupportPlace> hold;  // the game's own hold of the long gun in the hands, once it is known
    std::optional<SupportPlace> barrel;  // where the left hand holds its barrel instead, while it does
};

// The arm probe serializes the stream with its native model observation.
class ArmSampleTrial {
public:
    static constexpr std::uint64_t kMaximumMs = 120'000, kFreshnessMs = 150;
    bool Begin(std::uint64_t now, std::uint64_t id_seed, std::uint64_t duration_ms);
    bool Refresh(std::uint64_t now);
    ArmPacketReply Submit(const ArmPacket& packet, std::uint64_t now);
    bool End(std::uint64_t id);
    void Cancel();
    void ModelUnavailable();
    // True when report().current belongs to this pose. The trunk needs a tracked head, but not both hands.
    // A hand that `holding` names has something of the game in it, and gets the game's fingers.
    // On a firearm a fresh left grip near the support point holds it until the grip opens, with the fingers the game puts on
    // a long gun. A cord has independent ends.
    // `lever` is the truck's lever in the model, in this very pose. The hand that holds it is drawn there.
    // `handles` are the controllers that a motorcycle's handlebar, a ladder, or an edge to climb would have in this pose, for
    // each hand that can hold it.
    bool Observe(const decima::ArmPoseSample& pose, const ArmAnchor& anchor, std::array<bool, 2> holding, std::uint64_t now,
                 Equipment weapon = {}, ArmView view = ArmView::OnFoot, std::optional<Lever> lever = {},
                 const std::array<std::optional<core::Pose>, 2>& handles = {},
                 const std::optional<core::MagazineReading>& magazine = {});
    bool carrying_magazine() const { return magazine_; }
    bool LeavesMagazineGun(const Equipment& next) const {
        return equipped_.CanFitMagazine() && (equipped_ != next || !next.CanFitMagazine());
    }
    std::uint64_t id() const { return id_; }
    std::uint64_t until() const { return until_; }  // each sample moves it
    const ArmTrialReport& report() const { return report_; }
    const std::array<core::HandCurl, 2>& grip_input() const { return curls_; }
    const std::optional<core::Pose>& head() const { return head_; }  // from the neutral headset, in its axes
    const std::optional<core::Pose>& right_input() const { return grips_[1]; }
    const std::optional<core::Pose>& right_aim() const { return aim_right_; }
    const core::LadderHolds& ladder() const { return ladder_; }
    bool on_lever() const { return on_lever_; }
    bool on_bar(std::size_t side) const { return on_bar_[side] == 1; }  // all the way
    unsigned bars() const { return bars_; }  // the hands that the last sample has on a handle or an edge
    unsigned straps() const { return straps_; }  // and on the straps of the backpack
    const GripPoses& grips() const { return grips_; }
    bool Supports(Equipment current) const { return support_ && current == equipped_; }
    bool Supporting() const { return support_; }  // the left hand holds the gun
    // While the bolt waits, a hand that closes beside the receiver is there to pull it, and is drawn on it
    // with its palm half up. It takes the gun afterwards if it stays.
    void WaitForBolt(bool waits) { bolt_ = waits; }
    // The rock that the player climbs by a rope with walking steps, in the very pose that comes next.
    void Climb(const std::optional<Wall>& wall) { wall_ = wall; }
    // And the ladder, which the hips keep off.
    void ClimbLadder(const std::optional<Rungs>& rungs) { rungs_ = rungs; }
    // How far the fingers of each hand close round the piece of cargo in it. The game has one hand for every piece.
    void HoldCargo(const std::array<std::optional<core::HandCurl>, 2>& round) { cargo_ = round; }
    // Both hands have the pod of the care action, so they are drawn at the handles of the pose that comes next.
    void HoldPod(bool holds) { pod_ = holds; }

private:
    void ClearTracking();
    void UpdateSupport();
    bool HandleBeside() const;
    std::optional<core::Pose> HoldPlace(const Equipment& gun) const;  // of the left hand, once anything tells it
    std::optional<core::BarrelHold> OnBarrel() const;
    std::optional<float> AtBolt() const;
    void DrawBoltHand(GripPoses& reaching, float elapsed);
    core::Pose OnBarrelNow(const ArmAnchor& anchor, const core::Pose& right, float elapsed);
    void SwingElbow(const RetargetedArms& arms, bool on_barrel, const ArmAnchor& anchor, const GripPoses& drawn, float elapsed);
    void BlockSupport(const char* reason);
    core::Pose GunGrip() const { return {grips_[1]->orientation, grips_[1]->position + aside_}; }  // the right grip where the gun is drawn
    std::uint64_t id_ = 0, until_ = 0, lease_ms_ = 0;
    std::optional<std::uint64_t> tick_;
    GripPoses grips_;
    std::optional<core::Pose> aim_right_;
    std::array<bool, 2> tracked_wrists_{};
    std::array<std::optional<core::Swing>, 2> swings_{};
    Equipment equipped_{};
    bool support_ = false;  // the left hand holds the gun or the other end of the cord
    bool wants_support_ = false;  // latched by controller input, applied only by the matching model pose
    bool gripped_ = false;  // its grip was closed in the last controller sample
    bool resume_ = false;   // support was lost to a tracking gap while the hand stayed closed: take the gun back when it returns
    std::uint64_t left_seen_ = 0;  // tick of the last sample with the left hand in it
    bool bolt_ = false;
    std::optional<float> bolt_from_;  // how far ahead of the right hand the left one closed on the bolt
    float on_bolt_ = 0;               // how far the drawn hand has come from its controller to the bolt
    float bolt_slide_ = 0;
    bool magazine_ = false;
    core::MagazineFit magazine_fit_;
    std::optional<float> fore_end_;  // separation along the gun when the support closed
    std::optional<core::Vec3> support_line_;  // in the right hand's axes: the barrel, or where the hand closed on a handle beside it
    SupportHolds holds_;                    // of every long gun aimed so far, for as long as the mod runs
    std::optional<core::Pose> on_barrel_;   // where the hand closed on the barrel, until it opens
    bool crossed_ = false;                  // the arm reaches it from the other side of the gun by now
    float over_ = 0;                        // how far the wrist has followed it there, and the elbow hangs instead of following the wrist
    core::Quat crossing_;                   // what turns that wrist over, in the hand's own axes
    // Where the hand closed around the gun, away from the place where it is drawn. What it moves from there on steers.
    std::optional<core::Vec3> taken_at_;
    core::Vec3 barrel_line_;                // from the right hand to the left one at that moment, in the right hand's axes
    float elbow_swing_ = 0;                 // of the left arm about its reach, in radians, so that its sleeve passes the gun
    std::optional<core::Pose> hold_;        // where the left hand is on this gun, on its way to the measured place
    core::Vec3 aside_{};  // of a launcher that would go through the face: beside_head.h
    core::Quat aim_offset_;  // shortest turn from the raw shooting wrist to the two handed aim
    core::AimWeight aim_weight_;
    std::optional<core::Pose> head_;
    std::optional<float> floor_;
    unsigned paused_ = 0;
    bool on_lever_ = false;
    unsigned bars_ = 0;
    unsigned straps_ = 0;
    unsigned raised_ = 0;
    StrapHands on_straps_;
    bool pod_ = false;
    core::LadderHolds ladder_{};
    std::array<float, 2> on_bar_{};  // how far each hand has come from its controller to the handle
    std::array<core::HandCurl, 2> curls_{};
    std::array<core::CurlSmoother, 2> fingers_;
    std::array<float, 2> own_{1, 1};
    std::array<std::optional<core::HandCurl>, 2> cargo_{};
    std::uint64_t observed_ = 0;
    float board_grips_ = 0;
    BoardCalm calm_;
    float leans_ = 0;  // how much of the lean of his board is taken out before he is stood up under his eyes
    std::optional<std::uint64_t> standing_;  // when the trunk last moved, and how far up it has come
    float upright_ = 0;
    float behind_ = 1;  // how far the neck hangs from the drawn eyes: on foot and in the cab all the way, on another ride not at all
    float seated_ = 0;  // milliseconds in the cab
    float legs_ = 1;    // how much of the legs that a body of his height has. In the cab they are the game's.
    std::optional<Wall> wall_;
    std::optional<Rungs> rungs_;
    ArmTrialReport report_;
};

}  // namespace ds2
