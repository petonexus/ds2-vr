// The place the player's head moves in: over the body, level, and facing one way for as long as the player does not turn
// with the stick. The game's own camera adds the bob of the walk and a tilt, which make people sick in a headset.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

#include "core/act_hold.h"
#include "core/head_down.h"
#include "core/steady_eye.h"
#include "decima/arm_pose.h"
#include "decima/camera_look.h"
#include "decima/view_source.h"
#include "ds2/cab_turn.h"
#include "ds2/room_eyes.h"

namespace ds2 {

// Where a head in this neutral view looks, as the game says it. Straight down it is where the top of the head points.
decima::CameraLook LookOf(const decima::ViewFrustum& neutral, const core::Pose& head);

// Outside is the way back to the body after a death: the player's own eyes, with no body of his under them.
enum class CameraUse { Player, Scope, BoardTransition, Outside, Native };

// The eyes bring their own lens. Retain the first lens during a confirmed player zoom or a small change during a board
// transition. A native camera owns its lens even when it matches the player's. Behind a gun's scope the game narrows the player's own
// lens thirty times and brings its near plane closer (S043/004): that too goes back to the first.
bool KeepLens(decima::ViewFrustum& camera, const decima::ViewFrustum& first, CameraUse use = CameraUse::BoardTransition);

// Rider is on the motorcycle, Floater on top of a floating carrier, and StepUp on the way onto an edge.
// Lands is a stumble or a blow that such a climb or a jump runs into.
enum class CameraPosture { Unspecified, OnFoot, Rider, Rest, Jump, Truck, Board, Care, Ladder, Floater, StepUp, Lands, Room };

class SteadyCamera {
public:
    // Once per frame, with the game's own first-person camera, the head in the neutral view, how many degrees to the right
    // the stick has turned that view, and the time in seconds. `steered` says that the game's camera turns with the head,
    // so its turns are not the world's. Riding keeps the original filtering with no learned standing height.
    // `stream` identifies a fresh head sample's session, or is zero without one or on another camera.
    // The tracking space can change within one stream. On the board and in the cab the view starts out facing their front and
    // turns with the body, which rides with them. The game's own camera there sways, lags and pulls back with the speed.
    // On a ladder the body turns to the rungs, also to climb down with the back to the drop. The view turns there with it only when
    // the player does not have them before the eyes already.
    // At a place of the player's room the eyes are those of the game's own body (ds2/room_eyes.h). The view begins where the game's
    // camera looks, or where the body faces when that is behind its shoulder. Once the head has had the camera there the view keeps
    // its direction for as long as that body stays, also through the ring terminal.
    // `raised` is how far the mod holds the game's camera over its own place (ds2/body_lift.h), in metres.
    // `crouches` is the stance that he asked the game for. It matters only while holds_act(). `stays_low`: on foot the game keeps him
    // crouched, for he holds his breath, and the view stays down for as long.
    decima::ViewFrustum Follow(decima::ViewFrustum camera, const std::optional<decima::BodyFrame>& body, const core::Pose& head,
                               float turned, bool steered, double now, std::uint64_t stream = 0,
                               CameraPosture posture = CameraPosture::Unspecified, std::uint64_t room_epoch = 0, float raised = 0,
                               bool crouches = false, bool stays_low = false);
    // The result of the latest Follow on the camera thread, independent of whether the origin moved.
    bool placed() const { return last_body_.has_value(); }
    // Whether the game's animation had the player crouched in the last frame, as of `now` in seconds. Empty without a body
    // under the camera, or when the last frame is old. Any thread may ask: the command that answers a head does.
    std::optional<bool> crouched(double now) const;
    bool riding() const { return mount_ != CameraPosture::Unspecified; }  // a vehicle or the board, in the last frame. On the camera's thread
    // A jump or a climb keeps the eyes up until the body stands again, and whether it has folded under them. On the camera's thread.
    bool holds_act() const { return act_.on(); }
    bool folded() const { return act_.folded(); }
    // How light the picture is while the view comes to the truck's front: 1 but for that moment. Any thread may ask.
    float cab_light(double now) const { return carrier_.dark.Light(now); }

private:
    core::SteadyEye eye_, rider_eye_;
    CameraPosture mount_ = CameraPosture::Unspecified;  // while the player rides
    double mounted_ = 0;  // when that began
    std::optional<double> board_eye_level_;
    RoomEyes room_eyes_;
    std::optional<decima::BodyFrame> room_body_;  // that the view goes by at a place
    std::optional<std::array<double, 3>> last_body_;
    struct Seat {
        double entered = -1, lift = 0;
        double Overlap(double now, double seating);
    } seat_;
    struct Standing {
        double level, at;
    };
    std::optional<Standing> standing_;  // metres from the root to the eyes in the last walking frame, and when that was
    std::optional<Standing> held_;      // the same through a care action, and its last frame
    double risen_ = 0;                  // how high the game's own eyes have come since that action ended
    core::ActHold act_;                 // the same through a jump and a climb
    std::optional<double> cab_seat_;  // metres from the driver's root to the eyes, in a level cab
    double seated_at_ = 0;            // when that was read first
    std::optional<double> held_eyes_;    // and from the climber's, or from the rider's on the board
    double at_bar_ = 0;                  // how much of the way to the motorcycle's bar the eyes have come, up to 1
    std::optional<double> saddle_eyes_;  // metres from the motorcyclist's root to his eyes, along his own axis
    std::optional<core::Vec3> lean_;     // from that root to the eyes as they are drawn: ahead, to the right and up, level
    core::Vec3 InTheSaddle(const decima::BodyFrame& rider, float up, float ahead, double seconds);
    struct Carrier {
        CameraPosture kind = CameraPosture::Unspecified;
        std::optional<float> front;  // the heading of the last frame on it
        float left = 0;              // of the turn to its front
        float aside = 0;             // to the front from the player's look once all of that is made
        double still = 0;            // seconds since the body last spun
        bool turning = false;        // to a ladder
        double off = 0;              // seconds of frames away from it
        CabTurn dark;
        // Half a second away is another ride. A frame or two without a sample are the same one.
        bool On(CameraPosture mount) const { return kind == mount && off <= 0.5; }
        float Turn(CameraPosture on, std::optional<float> now, float to_front, float then_aside, double seconds, bool unseen,
                   double at);
    } carrier_;
    struct Bend {
        core::HeadDown head;
        bool down = false;
        double peak = 0, lifted = 0;
        double before_bend = 0, resting = 0, rest_depth = 0;
        std::optional<double> stick;
        double Overlap(float y, float depth, bool crouched, double below, double now, double seconds, bool on_foot);
    } bend_;
    // Radians to the left of the world's +Y: of the neutral view before the stick turned it, of the game's camera, and of
    // the player's look.
    float heading_ = 0, game_ = 0, look_ = 0, turned_ = 0;
    double last_ = -1, last_fresh_ = -1;
    std::uint64_t stream_ = 0, room_epoch_ = 0;
    std::atomic<int> crouch_ = -1;  // for crouched(): -1 not known, 0 standing, 1 crouched, in the frame at `crouch_at_`
    std::atomic<double> crouch_at_ = 0;
};

}  // namespace ds2
