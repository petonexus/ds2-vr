#include "ds2/steady_camera.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "core/crouch_press.h"
#include "ds2/cab_lever.h"
#include "ds2/head_pulse.h"
#include "ds2/player_fit.h"
#include "ds2/room_view.h"

namespace ds2 {
namespace {

constexpr float kSameLook = 0.35f;  // radians, 20 degrees
constexpr float kGlance = 0.6f;     // radians, 34 degrees
constexpr float kBeside = 1.05f;    // radians, 60 degrees: farther no trunk turns on a seat
constexpr double kGap = 0.25;  // seconds without a frame: a menu, a loading screen, or the start
constexpr double kOverBody = 0.15, kLowest = 0.3, kHighest = 2.3;
constexpr double kReach = 1;  // metres that the native camera may leave the eyes of a driver or a climber and still be theirs
constexpr double kFresh = 0.3;  // seconds that a crouch that was seen is still said to be so

// The game holds its camera over the middle of the body, and moves it ahead and lower as it looks down: 0.55 and 0.21 m at
// 80 degrees. The player's own neck does that in a headset. Gives the height without it, or nothing when the camera is
// somewhere else.
std::optional<double> EyeHeight(const decima::ViewFrustum& camera, const std::array<double, 3>& body, bool tracked) {
    const auto& ahead = camera.axis_forward;
    const double level = std::hypot(ahead[0], ahead[1]);
    if (!(level > 0)) return {};
    const double down = std::max(0.0, -std::atan2(static_cast<double>(ahead[2]), level)) * 180 / std::numbers::pi / 80;
    const double east = ahead[0] / level, north = ahead[1] / level;
    const double x = camera.position[0] - body[0], y = camera.position[1] - body[1];
    const double expected = 0.55 * down;
    const auto near = [&](double along) { return std::hypot(x - along * east, y - along * north) < kOverBody; };
    double travel = expected;
    if (!near(expected)) {
        // A confirmed view on foot or on a ladder can run out of room for its forward motion as it pitches down.
        // Keep the position check along that same segment between the root and the expected view.
        if (!tracked) return {};
        travel = std::clamp(x * east + y * north, 0., expected);
        if (!near(travel)) return {};
    }
    const double height = camera.position[2] + (0.21 / 0.55) * travel;
    if (!(height > body[2] + kLowest && height < body[2] + kHighest)) return {};
    return height;
}

// Metres from the driver's root to the native camera at a level look. It goes 2 mm lower for each degree that it looks down
// past the ten of a player who looks ahead (S069/003: .93 at 32 degrees, .855 at 72).
double LevelSeat(double height, const std::array<float, 3>& forward) {
    const double down = -std::asin(std::clamp(static_cast<double>(forward[2]), -1., 1.)) * 180 / std::numbers::pi;
    return height + .002 * std::max(0., down - 10);
}

// Metres from the motorcyclist's root to the native camera, along his own axis and without what it travels as it looks down.
// The root leans with the motorcycle, so the place over it in the world says nothing. Nothing for a camera that is not his.
std::optional<double> SaddleEyes(const decima::ViewFrustum& camera, const decima::BodyFrame& rider) {
    constexpr double kBesideRider = .35;
    const auto at = rider.Point(camera.position);
    const double down = std::asin(std::clamp(-static_cast<double>(camera.axis_forward[2]), 0., 1.)) * 180 / std::numbers::pi / 80;
    const double out = std::hypot(at.x, at.y), travel = std::min(out, .55 * down);
    const double height = at.z + .21 / .55 * travel;
    if (!(out - travel < kBesideRider && height > kLowest && height < kHighest)) return {};
    return height;
}

float Heading(const std::array<float, 3>& forward) { return std::atan2(-forward[0], forward[1]); }

// Where the body points. Empty while it stands on its nose or its back, which gives no direction.
std::optional<float> Front(const decima::BodyFrame& body) {
    if (!(std::hypot(body.forward.x, body.forward.y) > 0.25f)) return {};
    return Heading({body.forward.x, body.forward.y, 0});
}

// Whether a body at a place of the player's room still sits, lies or stands there as it did.
bool AsItWas(const decima::BodyFrame& before, const decima::BodyFrame& now) {
    constexpr double kThere = .3;  // metres
    return std::hypot(now.position[0] - before.position[0], now.position[1] - before.position[1], now.position[2] - before.position[2]) < kThere &&
           core::Dot(now.forward, before.forward) > std::cos(kSameLook);
}

// The turn of the head alone, to the left.
float Turn(const core::Pose& head) {
    const auto ahead = core::Rotate(head.orientation, {0, 0, -1}), top = core::Rotate(head.orientation, {0, 1, 0});
    const auto level = ahead + top * -ahead.y;
    return std::atan2(-level.x, -level.z);
}

float Wrapped(float angle) { return std::remainder(angle, 6.2831853f); }

core::ActHold::Step StepOf(CameraPosture posture, bool seen) {
    using enum core::ActHold::Step;
    if (!seen || posture == CameraPosture::Unspecified) return Unknown;
    if (posture == CameraPosture::StepUp) return Climbs;
    return posture == CameraPosture::Jump ? Jumps : posture == CameraPosture::OnFoot || posture == CameraPosture::Lands ? Walks : Ends;
}

}  // namespace

decima::CameraLook LookOf(const decima::ViewFrustum& neutral, const core::Pose& head) {
    const float up = core::Rotate(head.orientation, {0, 0, -1}).y;
    return {std::asin(std::fmin(std::fmax(up, -1.f), 1.f)), Wrapped(Heading(neutral.axis_forward) + Turn(head))};
}

bool KeepLens(decima::ViewFrustum& camera, const decima::ViewFrustum& first, CameraUse use) {
    if (use == CameraUse::Native) return false;
    const float zoom = camera.right / first.right;
    const auto scaled = [&](float now, float then) { return std::abs(now - then * zoom) <= 1e-4f * std::abs(then); };
    // The game's own zoom of the player's view keeps every plane and proportion; only a view that is the player's may take it.
    const bool scope = use == CameraUse::Scope, player = use == CameraUse::Player || scope;
    const float least = scope ? 0.01f : player ? 0.2f : 0.8f, most = player ? 5.f : 1.25f;
    const bool nearer = scope && camera.near_plane > 0 && camera.near_plane < first.near_plane;
    if (!(zoom > least && zoom < most) || (camera.near_plane != first.near_plane && !nearer) || camera.far_plane != first.far_plane ||
        camera.projection_mode != first.projection_mode || !scaled(camera.left, first.left) ||
        !scaled(camera.top, first.top) || !scaled(camera.bottom, first.bottom)) return false;
    camera.near_plane = first.near_plane;
    camera.top = first.top;
    camera.bottom = first.bottom;
    camera.left = first.left;
    camera.right = first.right;
    return true;
}

// The turn that the board, the cab or a ladder gives the view in this frame. `to_front` is what is missing to its front, and
// `then_aside` how far that is from the player's look afterwards.
float SteadyCamera::Carrier::Turn(CameraPosture on, std::optional<float> now, float to_front, float then_aside, double seconds,
                                  bool unseen, double at) {
    const bool gap = seconds >= kGap;
    constexpr float kSpin = 0.35f;  // radians: no vehicle turns that far in a frame, so it was put somewhere else
    constexpr float kRate = 2.1f, kEase = 0.15f;  // radians a second, and seconds
    if (on == CameraPosture::Unspecified) {
        front.reset();
        dark.Take(false, at);
        if (!gap) off += seconds;
        return 0;
    }
    float turn = 0;
    if (now) {
        if (!On(on)) left = to_front, aside = then_aside, turning = false, still = 0;
        else if (front) {
            turn = Wrapped(*now - *front);
            still = std::abs(turn) > .35f * static_cast<float>(seconds) ? 0 : still + seconds;
            // The body spins round to a ladder in its first moments, and the eyes come after it at their own pace.
            if ((!gap && std::abs(turn) > kSpin) || on == CameraPosture::Ladder) left = Wrapped(left + turn), turn = 0;
        }
        kind = on;
        front = now;
        off = 0;
    }
    // Rungs that the player looks at turn nobody. Only a body that has come round to them says where they are. Where the head and
    // the stick go later is the player's own.
    constexpr double kCameRound = .15;  // seconds
    if (on == CameraPosture::Ladder && !turning) turning = (unseen || still >= kCameRound) && std::abs(Wrapped(left + aside)) > kGlance;
    if (on == CameraPosture::Ladder && !turning) return turn;
    // Nobody sees it turn behind a menu or a loading screen. After a slow frame the player does.
    // He sits down in the truck looking at its door, so there it is a long turn, and the view takes it whole in the dark.
    constexpr float kLong = 0.09f;  // radians, 5 degrees
    const bool in_the_dark = on == CameraPosture::Truck && !unseen && std::abs(left) > kLong;
    const bool whole = dark.Take(in_the_dark, at) || unseen;
    const float most = kRate * static_cast<float>(std::min(seconds, 0.05));
    const float eased = std::clamp(left * -std::expm1(-static_cast<float>(seconds) / kEase), -most, most);
    const float step = whole ? left : in_the_dark ? 0 : eased;
    left -= step;
    if (std::abs(left) < .001f) turning = false;
    return turn + step;
}

// The native seat already includes the descent into the truck. Match the room once as the driver gets in.
// Recomputing this on every sample would raise the entire cab whenever the driver leaned towards the controls.
double SteadyCamera::Seat::Overlap(double now, double seating) {
    if (entered < 0) entered = now;
    constexpr double settle = 0.15;  // seconds, one level response of the seat filter
    if (now - entered < settle) lift = seating;
    return lift;
}

// At the bottom, follow the deeper of the physical bend and the animation. On the way back, lift the same fraction
// of that distance as the head has risen. The game's camera can be half a second late and spring past standing.
double SteadyCamera::Bend::Overlap(float y, float depth, bool crouched, double below, double now, double seconds, bool on_foot) {
    const double room = std::max(0.0, -static_cast<double>(y));
    head.SetDepth(depth);
    const bool bent = head.Follow(y);
    // The stance can still be lower while its animation is finishing a rise. Give a new head movement its own
    // travel before another native crouch starts to overlap it.
    constexpr double still = 0.02, short_bend = 0.12, fade_seconds = 0.12;
    if (!on_foot) before_bend = 0;
    else if (room < still && !peak && !crouched) before_bend = std::max(0.0, below);
    else if (bent || crouched) before_bend *= std::exp(-std::max(0.0, seconds) / fade_seconds);
    before_bend = std::min(before_bend, std::max(0.0, below));
    const double travel = std::min({room, before_bend, short_bend});
    const auto keep_travel = [&](double overlap) { return overlap - std::min(travel, std::max(0.0, overlap)); };
    const double ordinary = std::min(room, std::max(0.0, below));
    if (bent && !down && !crouched) peak = room;  // a bend over a stick crouch cannot lift it
    down = bent;
    // A crouch that began without a physical bend belongs to the game. Once the animation has
    // confirmed it, the head can lean farther and return without pushing the cargo away.
    if (!on_foot || peak || below <= 0) stick.reset();
    else if (crouched && !stick) stick = keep_travel(ordinary);
    if (!on_foot || !crouched || !peak) resting = 0;
    if (stick) return std::min(*stick, below);
    if (peak == 0) return keep_travel(ordinary);
    // Once the knees and the animation have settled together, reaching farther is a lean,
    // not a new depth to share. Leave the same room on the way up before starting to stand.
    constexpr double settle = 0.4;
    if (bent) {
        if (resting < settle) {
            // Compare with the start of the quiet interval, not just the previous frame.
            if (std::abs(rest_depth - room) >= still || peak - room >= still) {
                rest_depth = room;
                resting = 0;
            } else if (on_foot && crouched) resting += seconds;
            peak = std::max(peak, room);
        }
        lifted = now;
    }
    // Hand back a crouch the game kept after the stand request, without snapping down in one frame.
    constexpr double hold = core::CrouchPress::kWaitMs / 1000.0, fade = 0.6;
    const double release = std::clamp((now - lifted - hold) / fade, 0.0, 1.0);
    const double rise = resting >= settle ? std::max(peak - short_bend, peak / 2) : peak;
    const double follow = below - std::max(0.0, below - peak) * std::min(1.0, room / rise);
    if (release == 1) peak = 0;
    return keep_travel(std::lerp(follow, ordinary, release));
}

// From the motorcyclist's root to his eyes, `up` along his own axis and `ahead` of it. A motorcycle leans into a bend and with the
// ground, and his body with it. Eyes that stayed upright over the root had the body come forward into them (S015,
// 38:59 of the voice). The jolts of the wheels are eased, and never take the eyes far from that place.
core::Vec3 SteadyCamera::InTheSaddle(const decima::BodyFrame& rider, float up, float ahead, double seconds) {
    constexpr float kEaseSeconds = .12f, kMostOff = .06f;
    const auto seat = rider.forward * ahead + rider.up * up;
    const float level = std::hypot(rider.forward.x, rider.forward.y);
    const auto front = level > .25f ? core::Vec3{rider.forward.x / level, rider.forward.y / level, 0} : core::Vec3{0, 1, 0};
    const core::Vec3 right{front.y, -front.x, 0}, own{core::Dot(seat, front), core::Dot(seat, right), seat.z};
    auto off = lean_ && seconds < kGap ? (*lean_ - own) * std::exp(-static_cast<float>(seconds) / kEaseSeconds) : core::Vec3{};
    if (const float far = core::Length(off); far > kMostOff) off = off * (kMostOff / far);
    lean_ = own + off;
    return front * lean_->x + right * lean_->y + core::Vec3{0, 0, lean_->z};
}

decima::ViewFrustum SteadyCamera::Follow(decima::ViewFrustum camera, const std::optional<decima::BodyFrame>& body,
                                         const core::Pose& head, float turned, bool steered, double now, std::uint64_t stream,
                                         CameraPosture posture, std::uint64_t room_epoch, float raised, bool crouches,
                                         bool stays_low) {
    // The rider of a board is held up under his eyes for the whole ride (ds2/board_calm.h), and the game's camera hangs on him there.
    // Only in the first moments is `raised` what is left of the taller walk.
    constexpr double kWalkGoes = .6;
    if (posture == CameraPosture::Board && mount_ == posture && now - mounted_ > kWalkGoes) raised = 0;
    camera.position[2] -= raised;
    const float game = Heading(camera.axis_forward);
    const double passed = last_ < 0 ? kGap : now - last_;
    const float head_turn = Turn(head), stick = turned * std::numbers::pi_v<float> / 180;
    const float turn = head_turn - stick;
    // An expired head packet may briefly fade towards neutral without ending the camera lease.
    // Keep the reference across that gap, never counting the fade as a fresh sample.
    const bool same_room = stream_ && (!stream || stream == stream_) && room_epoch == room_epoch_ &&
                           now >= last_fresh_ && now - last_fresh_ <= HeadPulse::kFreshnessMs / 1000.0;
    // A slow frame in the same live stream still takes the player's turn. A menu breaks that stream, so
    // on return the player looks where they did before, unless the game put them somewhere else.
    const bool live = stream && same_room && last_ == last_fresh_;
    const bool seated = posture == CameraPosture::Truck;
    const bool board = posture == CameraPosture::Board;
    // The care action bends the game's camera over the pod and turns it to where the body faces. The view takes neither.
    const bool care = posture == CameraPosture::Care, ladder = posture == CameraPosture::Ladder;
    const auto carrier = seated || board || ladder ? posture : CameraPosture::Unspecified;
    const auto front = carrier != CameraPosture::Unspecified && body ? Front(*body) : std::nullopt;
    if (!carrier_.On(CameraPosture::Truck)) cab_seat_.reset();
    const bool unseen = passed >= kGap && !live;
    if (carrier != CameraPosture::Unspecified && unseen) heading_ += stick - turned_;
    // The hands climb, so the rungs belong before the player. A head turned farther than a glance is a player who stands turned
    // in the room, and has them before the face.
    const float stands = ladder && std::abs(head_turn) > kGlance ? head_turn : 0;
    const float carried = carrier_.Turn(carrier, front, Wrapped(front.value_or(0) + stick - stands - heading_), stands - head_turn,
                                        passed, unseen, now);
    // The game's camera comes back from the ring terminal turned 90 degrees away from a body that sits as before
    // (S055/001). So the room stays where it was around the player, wherever the head is turned meanwhile.
    const bool at_place = posture == CameraPosture::Room, stays = at_place && body && room_body_ && AsItWas(*room_body_, *body);
    if (carrier != CameraPosture::Unspecified) heading_ = Wrapped(heading_ + carried);
    else if (stays) heading_ = Wrapped(heading_ + (unseen ? stick - turned_ : 0));
    else if (at_place && unseen) {
        // Turned like that it is no way to arrive either: the view stood 115 degrees beside the body (S070/002).
        const auto seat = body ? Front(*body) : std::nullopt;
        const bool aside = seat && std::abs(Wrapped(game - *seat)) > kBeside;
        heading_ = Wrapped((aside ? *seat : game) + stick);
        if (aside) room_body_ = body;
    }
    else if (passed >= kGap) {
        const bool same = last_ >= 0 && (care || std::abs(Wrapped(game - look_)) < kSameLook);
        if (!same || !(steered && live)) heading_ = Wrapped((same ? look_ : game) - turn);
    } else if (!steered && !care) heading_ = Wrapped(heading_ + game - game_);
    const bool motorcycle = posture == CameraPosture::Rider;
    const bool riding = motorcycle || seated || board;
    const auto mount = riding ? posture : CameraPosture::Unspecified;
    if (mount != mount_) {
        mount_ = mount;
        mounted_ = now;
        eye_.ChangeMount();
        rider_eye_.ChangeMount();
        bend_ = {};
        board_eye_level_.reset();
        if (motorcycle || board) cab_seat_.reset();
        saddle_eyes_.reset();
        lean_.reset();
    }
    // While the taller body of the walk still comes down, nothing says how much of `raised` the camera of a ride has. So its
    // seat is not kept before that. On wheels, once the seat is known, it is the rider's own trunk that grows (arm_sample_trial.cpp).
    const bool settled = seated ? cab_seat_ && now - seated_at_ > kWalkGoes : saddle_eyes_ && now - mounted_ > kWalkGoes;
    const bool coming_down = riding && raised > .005f && !settled;
    if (coming_down) rider_eye_.ChangeMount();
    auto& eye = riding ? rider_eye_ : eye_;
    if (!seated || !same_room) seat_ = {};
    if (!same_room) {
        bend_ = {};
        board_eye_level_.reset();
    }
    if (stream) {
        stream_ = stream;
        room_epoch_ = room_epoch;
        last_fresh_ = now;
    }
    look_ = heading_ + turn;
    turned_ = stick;
    game_ = game;
    last_ = now;

    if (!at_place) room_body_.reset();
    else if (steered && body) room_body_ = body;
    const bool acting = at_place && RoomActing();
    if (!at_place || (passed >= kGap && !acting)) room_eyes_.Reset();
    const auto shoulders = at_place && body ? RoomShoulders() : std::nullopt;
    const auto room_eyes = at_place ? room_eyes_.Follow(camera, passed, shoulders ? std::optional(body->position[2] + *shoulders) : std::nullopt, acting)
                                    : camera.position;
    const bool floater = posture == CameraPosture::Floater;
    const bool tracked = stream && steered && (posture == CameraPosture::OnFoot || ladder || floater);
    auto height = body && !seated && !at_place ? EyeHeight(camera, body->position, tracked) : std::nullopt;
    if (floater && body && !height) {
        // The rider bends his knees and leans, and the game's camera goes with his head. The eyes stay over his feet, or he would
        // see neither them nor the carrier under them.
        const auto native = body->Point(camera.position);
        if (std::hypot(native.x, native.y) < kReach && native.z > kLowest && native.z < kHighest) height = camera.position[2];
    }
    const auto over_root = body && height ? std::optional(*height - body->position[2]) : std::nullopt;
    const auto kept = act_.Follow(StepOf(posture, stream && body), over_root,
                                  standing_ && now - standing_->at <= 1 && !eye_.crouched().value_or(false) ? std::optional(standing_->level) : std::nullopt,
                                  crouches, now);
    if (kept) height = body->position[2] + *kept;
    // Through the care action, and a menu in it, the eyes stay as high as they stood when it began. After it they stay until the
    // game's camera has come back up.
    constexpr double kBegan = 1, kBack = 1, kThere = .05;  // seconds, seconds and metres
    bool back = false;
    if (held_ && !care && body && height) {
        const double level = *height - body->position[2];
        risen_ = std::max(risen_, level);
        back = std::abs(level - held_->level) <= kThere || level < risen_ - kThere;  // there, or down again: the player crouches
    }
    if (care && body) {
        if (!held_ && standing_ && now >= standing_->at && now - standing_->at <= kBegan) held_ = standing_;
        if (held_) {
            height = body->position[2] + held_->level;
            held_->at = now;
        }
        risen_ = 0;
    } else if (held_ && body && posture == CameraPosture::OnFoot && now - held_->at <= kBack && !back) {
        height = body->position[2] + held_->level;
    } else if (posture != CameraPosture::Unspecified) {
        held_.reset();
        if (height && posture == CameraPosture::OnFoot) standing_ = {*height - body->position[2], now};
    }
    auto origin = body ? body->position : camera.position;
    if (seated && body) {
        // The visible cab leans over the truck's own frame as it speeds up, brakes and steers, and the driver's root leans with
        // it (S042/024). So the eyes go by that root and its lever. The native camera gives their height once.
        // It may stay 25 cm behind the root after a way in without the game's cut-in (S069/003).
        constexpr double kBesideDriver = .35;
        const auto native = body->Point(camera.position);
        if ((!cab_seat_ || coming_down) && std::hypot(native.x, native.y) < kBesideDriver && native.z > kLowest && native.z < kHighest) {
            if (!cab_seat_) seated_at_ = now;
            cab_seat_ = LevelSeat(native.z, camera.axis_forward);
        }
        // It pulls back and sways, and keeps upright in a truck that rolls over, so only its distance counts.
        if (cab_seat_ && std::hypot(native.x, native.y, native.z) < *cab_seat_ + kReach) {
            origin = EyesOverLever(*body, *cab_seat_);
            height = origin[2];
        }
    }
    if (motorcycle && body) {
        // The game's camera gives the height as he sits down. Later it goes with a head that bends over the bar, and came within 15 cm
        // of the root only while the motorcycle stood upright: each time the eyes went from one place to the other in a frame.
        if (const auto eyes = SaddleEyes(camera, *body); eyes && (!saddle_eyes_ || now - mounted_ < kWalkGoes)) saddle_eyes_ = eyes;
        height.reset();
        if (saddle_eyes_ && core::Length(body->Point(camera.position)) < *saddle_eyes_ + kReach) height = body->position[2] + *saddle_eyes_;
    }
    // Looking down on a ladder takes the game's camera off its place over the climber, and a bend on the board takes it aside with
    // the rider's head. The eyes stay where they were.
    if (!ladder && !board) held_eyes_.reset();
    else if (body) {
        const auto native = body->Point(camera.position);
        if (height) held_eyes_ = *height - body->position[2];
        else if (held_eyes_ && std::hypot(native.x, native.y, native.z) < *held_eyes_ + kReach) height = body->position[2] + *held_eyes_;
    }
    // The bar of the motorcycle lay 45 cm before his resting eyes and 62 below them (S029, 50:41 to 51:40): for every
    // grip he stepped up to 12 cm to it. So the rider's eyes come to the bar, and leave it as he gets off.
    constexpr double kToBar = .20, kComes = .5;  // metres and seconds
    at_bar_ = unseen ? motorcycle : std::clamp(at_bar_ + (motorcycle ? passed : -passed) / kComes, 0., 1.);
    if (const double level = body ? std::hypot(body->forward.x, body->forward.y) : 0; at_bar_ > 0 && level > .25 && !motorcycle) {
        origin[0] += kToBar * at_bar_ * body->forward.x / level;
        origin[1] += kToBar * at_bar_ * body->forward.y / level;
    }
    constexpr double kStillMetresPerSecond = 0.06;
    const bool quiet = height && !kept && posture == CameraPosture::OnFoot && std::abs(head.position.y) < 0.05f &&
                       std::abs(camera.axis_forward[2]) < 0.25f && last_body_ && passed > 0 && passed < kGap &&
                       std::hypot(body->position[0] - (*last_body_)[0], body->position[1] - (*last_body_)[1],
                                  body->position[2] - (*last_body_)[2]) < kStillMetresPerSecond * passed;
    last_body_ = height ? std::optional(body->position) : std::nullopt;
    const float facing = look_ - head_turn;
    const float x = -std::sin(facing), y = std::cos(facing);
    camera.axis_forward = {x, y, 0};
    camera.axis_right = {y, -x, 0};
    camera.axis_up = {0, 0, 1};
    if (!height) {
        if (stream) CameraFit(now, {.known = at_place, .room = at_place});
        eye.Reset();
        seat_ = {};
        bend_ = {};
        board_eye_level_.reset();
        crouch_ = -1;
        if (at_place) camera.position = room_eyes;
        else camera.position[2] += raised;  // it keeps the place it has
        return camera;
    }
    using Motion = core::SteadyEye::Motion;
    const auto motion = seated || board ? Motion::Seat : motorcycle ? Motion::Saddle : posture == CameraPosture::Jump ? Motion::Jump : Motion::Ordinary;
    // The seated camera points down even when the player looks straight ahead.
    double level = *height;
    // In S071/084-103 the shoulders on the tilted board sat 1.16 m above the root.
    // Keep the eyes at most the hand reference (BoardGripAnchor, 41 cm) above that level. The
    // board may dip lower. Do not feed animation bob or the arm solver back into the camera.
    constexpr double kBoardEyes = 1.57;
    if (board) level = std::min(level, body->position[2] + kBoardEyes);
    const double filtered = eye.Follow(seated ? level - *cab_seat_ : body->position[2], level, passed, false, quiet, motion,
                                       stays_low && posture == CameraPosture::OnFoot);
    // The seat is a fixed point of the cab. Filtering its height would only make it lag behind the cab as it heaves.
    double rest = seated ? level : filtered;
    HeightReference reference{seated, {}, board, riding || care || posture == CameraPosture::OnFoot, motorcycle};
    if (const auto standing = eye_.standing()) reference.standing_cm = static_cast<int>(std::lround(*standing * 100));
    const auto fit = stream ? CameraFit(now, reference) : PlayerFit();
    double lift = fit.Get(reference.Key()) / 100.0;
    if (motorcycle) {
        // His own height belongs to the seat and leans with it: straight down, 9 cm of it would be 4 beside the seat in a bend.
        const auto up = static_cast<float>(*eye.height_above_ground());
        const auto eyes = InTheSaddle(*body, up + static_cast<float>(std::exchange(lift, 0)), static_cast<float>(kToBar * at_bar_), passed);
        origin = {body->position[0] + eyes.x, body->position[1] + eyes.y, 0};
        rest += eyes.z - up;
    }
    // TrackHead adds the room's full motion to this origin. Count only the deeper of the two crouches, and keep
    // the same origin for the hands. The ground filter and the player's height adjustment are independent of both.
    const auto below = eye.below_standing();
    double overlap = std::clamp(-static_cast<double>(head.position.y), 0.0, std::max(0.0, below));
    if (board) {
        // Moving the upper body can lower the board's native camera before XR adds the room motion. Share that
        // descent against the parked rider's own eye level, independent of the board's changing ground height.
        const double level_above_ground = eye.height_above_ground().value_or(kBoardEyes);
        const double room = std::max(0.0, -static_cast<double>(head.position.y));
        if (stream && std::abs(head.position.y) < .02f && !bend_.peak) board_eye_level_ = level_above_ground;
        const double drop = std::clamp(board_eye_level_.value_or(level_above_ground) - level_above_ground,
                                       0.0, std::max(room, bend_.peak));
        constexpr float kBoardBend = .14f;  // early enough to keep the overlap through the rider's return
        overlap = stream ? bend_.Overlap(head.position.y, kBoardBend, false, drop, now, passed, false) : drop;
    } else if (stream && seated) overlap = seat_.Overlap(now, overlap);
    else if (stream) overlap = bend_.Overlap(head.position.y, fit.Get(core::FitKey::CrouchDepth) / 100,
                                             *eye.crouched(), below, now, passed, care || posture == CameraPosture::OnFoot);
    // The return to neutral can give back the shared descent, but cannot increase it.
    else if (seat_.entered >= 0) overlap = std::min(overlap, seat_.lift);
    else if (bend_.stick) overlap = std::min(overlap, *bend_.stick);
    camera.position = {origin[0], origin[1], rest + overlap + lift};
    crouch_at_ = now;
    // TakeABreak sits in the same height range as a crouch, but is not the Basic action's crouch toggle. Neither care nor a
    // carrier takes one, nor does any ride.
    crouch_ = riding || care || floater || posture == CameraPosture::Rest ? -1 : static_cast<int>(*eye.crouched());
    return camera;
}

std::optional<bool> SteadyCamera::crouched(double now) const {
    const int seen = crouch_;
    if (seen < 0 || !(now - crouch_at_ < kFresh)) return {};
    return seen != 0;
}

}  // namespace ds2
