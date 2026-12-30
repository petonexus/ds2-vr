// When the player's room is seen in first person, and where the eyes are there.
#include "ds2/room_view.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <thread>
#include <utility>

#include "ds2/player_fit.h"
#include "ds2/room_action.h"
#include "ds2/room_ring.h"
#include "ds2/smooth_projection.h"
#include "ds2/steady_camera.h"
#include "render/panel_ui.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "room view: %s\n", why);
    std::exit(1);
}

using ds2::RoomStay;

void RoomCaptions() {
    using Word = decima::RoomWord;
    decima::RoomMarks marks{};
    decima::ViewFrustum lens{{100, 50, 1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, .2f, 1000, .08f, -.08f, -.19f, .19f, 0};
    const auto read = [&] { return ds2::FindRoomCaption(marks, lens); };
    marks.words[0] = Word::Sleep;
    marks.at[0] = {307, {100, 51, 0}};
    Check(!read(), "no offer means no caption");
    marks.shown = 1;
    const auto bed = read();
    Check(bed && bed->guide == render::Interaction::RoomSleep && bed->y < 0 && bed->y > -.32f, "a low bed is readable from ahead");
    const auto plane = bed->Plane({{}, {1, 2, -8}}, 8);
    Check(plane.pose.position.z == -8 && plane.pose.position.x == 1 && plane.pose.position.y < 2 && plane.width > 3,
          "the name sits on the marks' plane and stays below the eye line");
    lens.top = .04f;
    lens.bottom = -.04f;
    Check(!read(), "no clipped text on a narrow lens");
    lens.top = .08f;
    lens.bottom = -.08f;
    marks.at[0].place = {100, 49, 1};
    Check(!read(), "no caption behind the head");
    marks.at[0].place = {100.2, 51, 1};
    marks.words[0] = Word::Pack;
    Check(!read(), "the wall requires native focus");
    marks.focus = 1;
    const auto pack = read();
    Check(pack && pack->guide == render::Interaction::RoomPack && pack->x > 0 && pack->x < .25f, "the label stays on the backpack side");
    marks.shown = 2;
    marks.at[1] = {307, {100.2, 51, 1. + pack->y}};
    const auto moved = read();
    Check(moved && moved->y * pack->y < 0, "another mark occupies the preferred row");
    marks.shown = 3;
    marks.at[2] = {308, {100.2, 51, 1. + moved->y}};
    Check(!read(), "both rows occupied, leave native words alone");
    marks.shown = 2;
    marks.at[1].place[1] = std::numeric_limits<double>::quiet_NaN();
    Check(!read(), "an unknown position cannot prove a free row");
    marks.shown = 1;
    marks.at[0].place = {101, 51, 1};
    Check(!read(), "no label pulled in from the edge of the view");
    marks.at[0].place = {100.2, 51, 1};
    marks.shown = 2;
    marks.at[1] = {307, {100, 51, 1}};
    marks.words[1] = Word::Sleep;
    marks.focus = 3;
    Check(!read(), "two focused targets are ambiguous");
    marks.words[1] = Word::None;
    Check(!read(), "an unknown focused neighbour is just as ambiguous");
    marks.words[1] = Word::Sleep;
    marks.focus = 1;
    Check(read() && read()->guide == render::Interaction::RoomPack, "focus takes priority over a second offer");
    marks.shown = 1;
    marks.at[0].action = -1;
    Check(!read(), "a visible label without an action is not an offer");
    marks.at[0].action = 307;
    marks.words[0] = Word::None;
    Check(!read(), "another choice on the same button is not the backpack");
    marks.shown = 33;
    Check(!read(), "an invalid offer count does not index the marks");
}

void BedTimes() {
    using Word = decima::RoomWord;
    using enum render::Interaction;
    decima::RoomMarks marks{};
    decima::ViewFrustum lens{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, .2f, 1000, .1f, -.1f, -.19f, .19f, 0};
    const auto read = [&] { return ds2::FindRoomCaption(marks, lens); };
    marks.shown = 2;
    marks.at[0] = {310, {-.04, 1, -.28}};
    marks.at[1] = {308, {.04, 1, 0}};
    marks.words[0] = Word::SleepNight;
    marks.words[1] = Word::SleepMorning;
    marks.named = 2;
    const auto both = read();
    Check(both && both->guide == RoomMorningNight && std::abs(both->x) < .001f && both->y > 0,
          "two times share one caption above both marks, in the same vertical order");
    std::swap(marks.words[0], marks.words[1]);
    Check(read() && read()->guide == RoomNightMorning, "the order comes from the marks, independent of buttons and slots");
    std::swap(marks.words[0], marks.words[1]);
    marks.focus = 1;
    Check(read() && read()->guide == RoomNight, "native focus on night");
    marks.focus = 2;
    Check(read() && read()->guide == RoomMorning, "native focus on morning");
    marks.focus = 3;
    Check(!read(), "two focused labels stay native");
    marks.focus = 0;
    marks.at[0].place[2] = -.03;
    marks.at[1].place[2] = .25;
    Check(read() && read()->y < 0 && read()->guide == RoomMorningNight, "looking lower leaves the row below the bed clear");
    marks.shown = 3;
    marks.at[2] = {308, {0, 1, -.22}};
    Check(!read(), "two occupied rows leave both choices native");
    marks.at[2].place[2] = 0;
    marks.focus = 4;
    Check(!read(), "an unrelated focused mark sharing a button blocks the bed");
    marks.words[2] = Word::Pack;
    Check(read() && read()->guide == RoomPack, "backpack focus still takes priority");
    marks.focus = 0;
    marks.words[2] = Word::SleepMorning;
    Check(!read(), "a third bed offer is ambiguous");
    marks.shown = 2;
    marks.words[1] = Word::SleepNight;
    Check(!read(), "duplicates do not imply two different times");
    marks.words[1] = Word::Sleep;
    Check(!read(), "a generic offer cannot supply the other time");
    marks.words[1] = Word::None;
    marks.named = 1;
    Check(!read(), "a lost title cannot turn a pair into one apparent choice");
    marks.words[1] = Word::SleepMorning;
    marks.named = 2;
    marks.at[1].action = 0;
    Check(!read(), "do not present a pair if a timed mark lacks an action");
    marks.at[1].action = 308;
    marks.at[1].place[0] = .5;
    Check(!read(), "a second time outside the centre cannot turn the first into a selection");
    marks.at[1].place = {.04, 1, -.03};
    Check(!read(), "coincident rows have no reliable order");
    marks.shown = 1;
    marks.named = 1;
    Check(read() && read()->guide == RoomNight, "a single offer keeps its original time");
    marks.shown = 0;
    Check(!read(), "withdrawn offers disappear");
}

// A focused time at eye level and a second mark at 91% of the picture height, inside the subtitle detector.
void BedBand() {
    using Word = decima::RoomWord;
    using enum render::Interaction;
    decima::RoomMarks marks{};
    marks.shown = marks.named = 2;
    marks.focus = 2;
    marks.quiet = true;
    marks.words[0] = Word::SleepNight;
    marks.words[1] = Word::SleepMorning;
    marks.at[0] = {310, {.247, 1, -.332}};
    marks.at[1] = {308, {.204, 1, -.006}};
    const decima::ViewFrustum lens{{}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, .2f, 1000, .0816f, -.0816f, -.145f, .145f, 0};
    xr::StereoFrame frame{};
    for (auto& eye : frame.views) {
        eye.pose.orientation.w = 1;
        eye.fov = {-.94f, .77f, .96f, -.96f};
    }
    frame.views[0].pose.position.x = -.0315f;
    frame.views[1].pose.position.x = .0315f;
    frame.views[1].fov = {-.77f, .94f, .96f, -.96f};
    xr::Overlay hud{}, corner{};
    hud.plane = {{{0, 0, 0, 1}, {0, 0, -8}}, 11.612f, 6.532f};
    hud.width = 3584;
    hud.height = 2016;
    const auto read = [&] { return ds2::FindRoomCaption(marks, lens); };
    const auto show = [&](bool band = true) {
        const auto card = read();
        return card ? card->Place(hud, 8, band, frame, corner) : std::nullopt;
    };
    Check(read() && read()->guide == RoomMorning && show(false), "the game supplies a single focused time");
    const auto time = show();
    Check(time && time->pose.position.y - time->height / 2 > hud.plane.height / 2 + .1f,
          "a focused time clears the entire native picture, including any actual subtitle");
    Check(time->pose.position.z == -8 && std::abs(time->pose.position.x / 8 - .204f) < .001f &&
          time->width == show(false)->width, "keep the same mark, depth and type size");
    Check(show(false)->pose.position.y == time->pose.position.y,
          "a second time in the strip reserves the same row before its first readback");
    marks.focus = 1;
    const auto night = show();
    Check(night && show(false) && show(false)->pose.position.y == night->pose.position.y,
          "a focused time in the strip also reserves the same row before its first readback");
    marks.focus = 2;
    const auto straight = frame;
    const auto look = ds2::TurnYaw(16);
    for (auto& eye : frame.views) {
        const auto p = core::Rotate(look, {eye.pose.position.x, 0, 0});
        eye.pose = {{look.x, look.y, look.z, look.w}, {p.x, p.y, p.z}};
    }
    const auto after = [&](float degrees) {
        return read()->Place(hud, 8, true, frame, corner, core::Pose{ds2::TurnYaw(degrees), {}});
    };
    Check(show() && !after(-6), "a late turn can clip an otherwise safe caption in just one eye");
    const auto visible = after(4);
    Check(visible && visible->pose.position.x == time->pose.position.x && visible->pose.position.z == -8,
          "the compositor turns a safe caption only once");
    marks.words[1] = Word::Pack;
    const auto wall = [&] { return read()->Place(hud, 8, false, frame, corner, core::Pose{ds2::TurnYaw(-6), {}}); };
    Check(show(false) && !wall(), "the same late turn can clip the backpack in just one eye");
    frame = straight;
    Check(wall().has_value(), "the wall caption returns as soon as both eyes have room");
    marks.at[0].place[2] = -.32;
    corner.draw = [](ID3D12Resource*) { return true; };
    corner.plane = {{{0, 0, 0, 1}, {.527f, .357f, -1.7f}}, .425f, .137f};
    corner.width = 504;
    corner.height = 162;
    Check(!show(false), "the counter covers the preferred row and a bed mark occupies the other one");
    marks.shown = marks.named = 1;
    marks.words[0] = Word::Pack;
    marks.at[0].place = {.204, 1, -.006};
    marks.focus = 1;
    Check(show(false) && show(false)->pose.position.y < 0, "move the backpack to the second clear row below the counter");
    corner.plane.pose.position.x = -1;
    Check(show(false) && show(false)->pose.position.y > 0, "an unrelated counter leaves the preferred row alone");
    corner.draw = nullptr;
    marks.shown = marks.named = 2;
    marks.words[0] = Word::SleepNight;
    marks.words[1] = Word::SleepMorning;
    marks.at[0].place = {.247, 1, -.332};
    marks.focus = 0;
    frame.views[0].fov.angleRight = .3f;
    Check(!show(false), "the combined times also need room in both eyes");
    frame = straight;
    marks.focus = 2;
    marks.at[0].place[2] = -.25;
    marks.at[1].place[2] = .22;
    Check(show() && show(false) && show(false)->pose.position.y > hud.plane.height / 2,
          "two occupied rows do not prevent a verified time from clearing the entire interface");
    marks.quiet = false;
    Check(!show() && !show(false), "a busy room has no extra row");
    marks.quiet = true;
    marks.at[0].place[2] = -.332;
    marks.at[1].place[2] = -.006;
    marks.shown = marks.named = 3;
    marks.words[2] = Word::SleepNight;
    marks.at[2] = {310, {.203, 1, -.35}};
    Check(show(false) && show(false)->pose.position.y < 0, "two possible other marks cannot predict a strip change");
    marks.shown = marks.named = 2;
    marks.at[0].place[2] = -.08;
    Check(show(false) && show(false)->pose.position.y < 0, "without a mark in the strip use the usual row");
    marks.at[0].place[2] = -.332;
    marks.at[0].place[0] = .6;
    Check(show(false) && show(false)->pose.position.y < 0, "a mark beside the strip cannot move the caption");
    marks.at[0].place[0] = .247;
    marks.quiet = false;
    Check(!show() && show(false), "no extra row without confirmed silence");
    marks.quiet = true;
    marks.named = 1;
    Check(!show(), "unresolved names keep the lit interface native");
    marks.named = 2;
    marks.focus = 0;
    Check(!show() && show(false), "an unfocused pair cannot use the extra row");
    marks.shown = marks.named = 1;
    Check(!show() && show(false), "a single offer alone is not focus");
    marks.shown = marks.named = 2;
    marks.focus = 3;
    Check(!show(), "two focused times are ambiguous");
    marks.focus = 2;
    marks.words[1] = Word::Pack;
    Check(!show() && show(false), "the wall keeps its own rules");
    marks.words[1] = Word::Sleep;
    Check(!show(), "a generic bed mark cannot identify a time");
    std::swap(marks.words[0], marks.words[1]);
    Check(show() && read()->guide == RoomNight, "a focused night uses exactly the same placement rule");
    frame.views[1].fov.angleUp = .45f;
    Check(!show() && show(false), "clipped in the right eye, keep the normal row only when the strip is dark");
    frame.views[1].fov.angleUp = .96f;
    frame.views[0].fov.angleRight = .3f;
    Check(!show(), "clipped in the left eye");
    frame.views[0].fov.angleRight = .77f;
    frame.views[1].pose.orientation = {0, 1, 0, 0};
    Check(!show(), "behind the second eye");
    frame.views[1].pose.orientation = {0, 0, 0, 1};
    frame.views[1].fov.angleUp = std::numeric_limits<float>::quiet_NaN();
    Check(!show(), "a missing eye field cannot authorize placement");
    frame.views[1].fov.angleUp = .96f;
    hud.plane.height = 0;
    Check(!show(), "unknown native area");
    hud.plane.height = 11;
    Check(!show(), "the auxiliary label cannot move arbitrarily far from the focused time");
    hud.plane.height = 6.532f;
    corner.draw = [](ID3D12Resource*) { return true; };
    corner.plane = {{{0, 0, 0, 1}, {.527f, .357f, -1.7f}}, .425f, .137f};
    corner.width = 504;
    corner.height = 162;
    Check(show().has_value(), "the frame counter can stay below the separated label");
    corner.plane.pose.position.y = .81f;
    Check(!show(), "the counter or a raised photo already occupies that row");
    corner.draw = nullptr;
    // Turning the entire setup together preserves a gap measured on the actual plane.
    for (auto& view : frame.views) {
        view.pose.orientation = {0, 1, 0, 0};
        view.pose.position = {-view.pose.position.x, 1.6f, 2};
    }
    hud.plane.pose = {{0, 1, 0, 0}, {0, 1.6f, 10}};
    const auto turned = show();
    Check(turned && turned->pose.position.z == 10 && turned->pose.position.x < 0 &&
          turned->pose.position.y - turned->height / 2 > 1.6f + hud.plane.height / 2, "the label follows the turned interface");
}

void Stay() {
    RoomStay stay;
    Check(!stay.Follow(std::nullopt, 1000), "outside the room there is nothing to show");
    Check(!stay.Follow(0, 1010) && !stay.Follow(0, 1010 + RoomStay::kSettleMs - 1), "a place that has just begun waits for its camera");
    Check(stay.Follow(0, 1010 + RoomStay::kSettleMs) == 0, "and is shown after a moment");
    Check(!stay.Follow(std::nullopt, 2000), "a choice ends it at once: the body gets up on the flat screen");
    Check(!stay.Follow(9, 6000) && stay.Follow(9, 6000 + RoomStay::kSettleMs) == 9, "the next place begins the same way");
    Check(!stay.Follow(0, 7000) && !stay.Follow(0, 7100), "also when one follows the other without a gap");
}

// The worker of the headset can end by itself while the session is still asked for. The place stayed published then, and with it the
// game's own prompt of the menu button stayed out of the flat picture, with no ring at the wrist to ask instead.
void SessionEnds() {
    constexpr struct { int first = 0, action = decima::kMenuAction, words = 218; } menu{};
    RoomStay stay;
    const auto frame = [&](bool drawing, bool clear, std::uint64_t now) {
        const auto room = stay.Look(drawing, clear, std::uint8_t{0}, now);
        ds2::PublishRoom(room.shown);
        return room;
    };
    Check(frame(true, true, 1000).waits && frame(true, true, 1400).shown == 0, "a place is shown while the headset draws");
    Check(ds2::TakesRoomPrompt(&menu, 1400) && ds2::TakesRoomPrompt(&menu, 9000), "and the game's prompt stays out, also behind the mod's panel");
    const auto ended = frame(false, true, 9100);
    Check(!ended.shown && !ended.waits && !ds2::RoomShown(), "the session ends by itself: the place is let go at once");
    Check(!ds2::TakesRoomPrompt(&menu, 9100) && !ds2::RingOffered(9100), "and the game has its prompt back");
    Check(frame(true, true, 9200).waits && frame(true, true, 9600).shown == 0, "a new start shows the same place, after its moment");
    Check(!frame(true, false, 9700).shown && !frame(true, false, 9700).waits, "under a menu there is no place");
    ds2::PublishRoom(std::nullopt);
}

// A camera over a body, looking `below` degrees down, moved ahead and lower by that as the game does.
decima::ViewFrustum Camera(double x, double y, double z, double below) {
    const double down = below * 3.14159265358979 / 180;
    decima::ViewFrustum view{};
    view.position = {x, y + 0.55 * below / 80, z - 0.21 * below / 80};
    view.axis_forward = {0, static_cast<float>(std::cos(down)), static_cast<float>(-std::sin(down))};
    view.axis_right = {1, 0, 0};
    view.axis_up = {0, static_cast<float>(std::sin(down)), static_cast<float>(std::cos(down))};
    view.near_plane = .2f;
    view.far_plane = 1000;
    view.top = view.right = .2f;
    view.bottom = view.left = -.2f;
    return view;
}

bool At(const decima::ViewFrustum& view, double x, double y, double z, double within = 1e-4) {
    return std::hypot(view.position[0] - x, view.position[1] - y, view.position[2] - z) < within;
}

void AtTheTable() {
    static constexpr decima::BodyFrame body{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    decima::RoomFields place{1, 1, 3, true, false};
    ds2::RoomAction action;
    const auto at = [&](std::uint64_t now, std::optional<decima::BodyFrame> pose = body) {
        return action.Follow(place, std::uint8_t{1}, &body, pose, now);
    };
    const auto start = [&] {
        place.chosen = false;
        Check(!at(1000), "the commands still own an unchosen place");
        place.chosen = true;
        Check(at(1020) == 1, "a choice in front of the same body keeps the room");
    };
    place.chosen = true;
    Check(!at(990), "an already running action cannot start first person");
    start();
    for (unsigned ms = 1040; ms <= 40'000; ms += 20)
        Check(at(ms) == 1, "a seated action can finish without forcing a screen");
    place.chosen = false;
    Check(!at(40'020), "choices are back on the first waiting sample");
    start();
    auto walks = body;
    for (int step = 1; step <= 5; ++step) {
        walks.position[1] = step * .02;
        Check(at(1020 + step * 20, walks) == 1, "a small shift at the table is tolerated");
    }
    walks.position[1] = .15;
    Check(!at(1140, walks) && !at(1160), "a slow walk leaves the original anchor, even if the body returns");
    start();
    walks = body;
    walks.forward = {1, 0, 0};
    Check(!at(1040, walks), "turning the body away ends it");
    start();
    Check(!at(1040, {}) && !at(1060), "losing the body immediately ends it");
    start();
    Check(!action.Follow(place, std::uint8_t{1}, &place, body, 1040), "another player cannot inherit the choice");
    start();
    Check(!action.Follow(place, {}, &body, body, 1040) && !at(1060), "menu, scene or setting change drops the lease");
    start();
    Check(!at(2000), "a stale owner cannot continue");
    start();
    Check(!at(900), "clock reversal drops the lease");
    start();
    place.waiting = 0;
    Check(!at(1040), "a place that has ended gives up its camera even before the body moves");
    place.waiting = 1;
    start();
    place.state = 2;
    Check(!at(1040), "entering another place requires a fresh camera");
    place.state = 1;
    start();
    for (unsigned ms = 1040; ms <= 50'000; ms += 20) at(ms);
    Check(!at(50'020), "a stuck choice cannot own the camera forever");
}

void ActionCamera() {
    ds2::SteadyCamera steady;
    const decima::BodyFrame body{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const auto follow = [&](double now, const decima::ViewFrustum& camera, core::Pose head = {}) {
        return steady.Follow(camera, body, head, 0, true, now, 7, ds2::CameraPosture::Room, 0, 0);
    };
    ds2::PublishRoom(std::uint8_t{1});
    follow(1, Camera(0, .24, 1.18, 0));
    constexpr struct { int first = 0, action = decima::kMenuAction, words = 218; } menu{};
    Check(ds2::TakesRoomPrompt(&menu, 1000), "terminal prompt before the action");
    ds2::PublishRoom(std::uint8_t{1}, true);
    Check(ds2::RoomShown() == 1 && ds2::RoomActing() && ds2::RoomHands({}) == std::array{true, true},
          "the game animates both hands in first person");
    Check(!ds2::RingOffered(1020) && !ds2::TakesRoomPrompt(&menu, 1020), "commands for old offers no longer intercept the menu");
    const core::Pose head{{0, .38268343f, 0, .92387953f}, {}};
    auto animation = Camera(1, -2, 3, 55);
    animation.axis_forward = {1, 0, 0};
    const auto view = follow(1.02, animation, head);
    Check(At(view, 0, .24, 1.18) && std::abs(view.axis_forward[1] - 1) < .001,
          "animated camera motion leaves the seated origin and the headset's own turn alone");
    ds2::PublishRoom(std::uint8_t{1});
    Check(!ds2::RoomActing() && ds2::RoomHands({}) == std::array{false, false} && !ds2::RingOffered(1040) && ds2::TakesRoomPrompt(&menu, 1050),
          "the hands and the next terminal prompt work again");
    Check(At(follow(1.06, animation), 0, .24, 1.18), "the last frame of the animation cannot pull the viewer out of the seat");
    Check(At(follow(1.08, Camera(0, .24, 1.18, 0)), 0, .24, 1.18), "the view resumes at the same seat");
    Check(At(follow(1.10, Camera(1, 1, 1.8, 0)), 1, 1, 1.8), "after resuming, another place is followed immediately");
    ds2::PublishRoom({});
}

// His own report: in the ship the head was far above the shoulders. The height of the walk went on top of the seated eyes.
void EyesOfTheBody() {
    core::Fit tall;
    tall.Set(core::FitKey::CameraHeight, 20);
    ds2::SetPlayerFit(tall);
    ds2::SteadyCamera steady;
    // Seated on a bed: the eyes 1.18 m over the root, and 24 cm ahead of it.
    const decima::BodyFrame body{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    constexpr auto kRoom = ds2::CameraPosture::Room;
    double now = 1;
    const auto follow = [&](const decima::ViewFrustum& camera) {
        return steady.Follow(camera, body, {}, 0, true, now += .03, 7, kRoom, 0, 0);
    };
    Check(At(follow(Camera(0, .24, 1.18, 0)), 0, .24, 1.18), "the eyes are the body's own, without the height of the walk");
    for (double below = 0; below <= 70; below += 2)
        Check(At(follow(Camera(0, .24, 1.18, below)), 0, .24, 1.18, .005), "a look down does not move them: the player's neck does");
    for (int frame = 0; frame < 200; ++frame) {
        const auto view = follow(Camera(0, .24, 1.18 + .01 * std::sin(frame * .05), 0));
        Check(At(view, 0, .24, 1.18, .011), "a breath stays a breath");
    }
    decima::ViewFrustum view{};
    for (int frame = 0; frame < 100; ++frame) view = follow(Camera(.05, .24, 1.10, 0));
    Check(At(view, .05, .24, 1.10, .002), "a body that leans takes them along");
    // A camera that cannot go ahead in the bed keeps its place, whole or in part, however far down the player looks.
    for (const double part : {0., .5}) {
        for (double below = 0; below <= 80; below += 5) {
            auto blocked = Camera(.05, .24, 1.10, below);
            blocked.position = {.05, .24 + part * .55 * below / 80, 1.10 - part * .21 * below / 80};
            Check(At(follow(blocked), .05, .24, 1.10, .005), "nor does a look down from a camera without room to go ahead");
        }
        follow(Camera(.05, .24, 1.10, 0));
    }
    Check(At(follow(Camera(.4, .6, 1.72, 30)), .4, .6, 1.72, .001), "and one that is suddenly somewhere else is followed at once");
    Check(!steady.placed() && !steady.crouched(now), "nothing of the walk is left on them: no drop to 1.72 m and no crouch");
    const auto height = ds2::LastHeight(now);
    Check(height.Posture() == core::CalibrationPosture::Room, "the panel centres the seated player apart from the standing one");

    const auto on_foot = steady.Follow(Camera(0, 0, 1.72, 0), body, {}, 0, true, now += .03, 7, ds2::CameraPosture::OnFoot);
    Check(At(on_foot, 0, 0, 1.92, .001), "outside, the player's height is back");
    ds2::SetPlayerFit({});
}

// The game's camera stands 43 cm over the shoulders of the body on the bed, and the eyes come down to 28 cm.
void DownToTheBody() {
    constexpr auto kRoom = ds2::CameraPosture::Room;
    const decima::BodyFrame body{{0, 0, 10}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    double now = 1;
    const auto follow = [&](ds2::SteadyCamera& steady, double below, double height = 11.18) {
        return steady.Follow(Camera(0, .24, height, below), body, {}, 0, true, now += .03, 7, kRoom, 0, 0);
    };
    ds2::PublishRoom(std::uint8_t{0});
    ds2::NoteRoomShoulders(.75f);
    ds2::SteadyCamera steady;
    Check(At(follow(steady, 0), 0, .24, 11.03), "the eyes come down to the body from the first frame that knows it");
    for (double below = 0; below <= 70; below += 2) Check(At(follow(steady, below), 0, .24, 11.03, .005), "and stay there through a look down");
    ds2::NoteRoomShoulders(.80f);
    const double next = follow(steady, 0).position[2];
    Check(next > 11.03 && next < 11.05, "a body that sits up takes them along, and not in one step");
    for (int frame = 0; frame < 100; ++frame) follow(steady, 0);
    Check(At(follow(steady, 0), 0, .24, 11.08, .002), "until they are over its shoulders again");
    for (const auto [shoulders, eyes] : {std::pair{1.05f, 11.18}, std::pair{.4f, 10.98}}) {
        ds2::NoteRoomShoulders(shoulders);
        ds2::SteadyCamera other;
        Check(At(follow(other, 0), 0, .24, eyes), "a body that lies has its eyes where the camera is, and no body pulls them down by more than 20 cm");
    }
    ds2::PublishRoom({});
    Check(!ds2::RoomShoulders(), "the next place begins without the shoulders of the last one");
    ds2::SteadyCamera unknown;
    Check(At(follow(unknown, 0), 0, .24, 11.18), "and without any the eyes are the camera's");
}

void Elsewhere() {
    const auto now = ds2::SampleRoom(true, true, 1000);
    Check(!now.shown && !now.waits && !ds2::RoomShown(), "another program has no such room");
    Check(ds2::RoomHands({true, false}) == std::array{true, false} && !ds2::RoomTurnsThing(), "and nothing changes there");
    Check(ds2::FollowRoomWay(ds2::PlayerFit().On(core::FitKey::RoomEyes), {true, true}, 1000) && !*ds2::RoomFlat(), "a new player has the room in first person");
    Check(!ds2::FollowRoomWay(false, {true, true}, 1020) && !*ds2::RoomFlat(), "not wanted, the room is as it was before");
    Check(ds2::RoomReport(false, 0).find("\"known\": false, \"place\": null, \"shown\": false") != std::string::npos, "the report says so");
    using enum render::Interaction;
    ds2::RoomCaptionShown(RoomSleep);
    ds2::RoomCaptionShown(RoomMorningNight);
    ds2::RoomCaptionShown(RoomNightMorning);
    ds2::RoomCaptionShown(RoomMorning);
    ds2::RoomCaptionShown(RoomNight);
    ds2::RoomCaptionShown(Truck);
    const auto report = ds2::RoomReport(false, 0);
    Check(report.find("\"focus_mask\": 0, \"sleep_mask\": 0, \"pack_mask\": 0") != std::string::npos &&
          report.find("\"sleep_frames\": 5, \"pack_frames\": 0") != std::string::npos &&
          report.find("\"morning_frames\": 1, \"night_frames\": 1, \"paired_frames\": 2") != std::string::npos,
          "each displayed card counts once, with separate evidence for the pair and each single time");
    Check(ds2::TakeRoomLoss().empty() && ds2::RoomReport(false, 0).find("\"losses\": 0") != std::string::npos, "and nothing was lost there");
}

// A game that stands still for a while is still in the room: the place goes only when it is taken back.
void Published() {
    ds2::PublishRoom(std::uint8_t{0});
    Check(ds2::RoomShown() == 0, "the first of the places is a place too");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    Check(ds2::RoomShown() == 0, "and it stays through a slow frame");
    ds2::PublishRoom({});
    Check(!ds2::RoomShown(), "until it is taken back");
}

}  // namespace

int main() {
    RoomCaptions();
    BedTimes();
    BedBand();
    Stay();
    SessionEnds();
    AtTheTable();
    ActionCamera();
    EyesOfTheBody();
    DownToTheBody();
    Elsewhere();
    Published();
    return 0;
}
