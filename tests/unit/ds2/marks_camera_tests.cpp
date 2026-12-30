// The game's markings lie on what they mark while the head looks elsewhere than the game's own camera.
#include "ds2/marks_camera.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

#include "core/interface_over.h"
#include "render/panel_ui.h"

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "marks camera: %s\n", what);
    std::exit(1);
}

core::Quat About(core::Vec3 axis, float degrees) {
    const float half = degrees * std::numbers::pi_v<float> / 360, s = std::sin(half);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

core::Quat Look(float left, float up, float roll) {
    return core::Multiply(core::Multiply(About({0, 1, 0}, left), About({1, 0, 0}, up)), About({0, 0, 1}, roll));
}

// A direction in the world as a camera sees it: right, up and back.
core::Vec3 Seen(const decima::ViewFrustum& camera, core::Vec3 world) {
    const auto axis = [](const std::array<float, 3>& v) { return core::Vec3{v[0], v[1], v[2]}; };
    return {core::Dot(world, axis(camera.axis_right)), core::Dot(world, axis(camera.axis_up)),
            -core::Dot(world, axis(camera.axis_forward))};
}

float Degrees(core::Vec3 a, core::Vec3 b) {
    return std::acos(std::min(1.f, core::Dot(a, b) / (core::Length(a) * core::Length(b)))) * 180 / std::numbers::pi_v<float>;
}

constexpr float kAcross = .1988748f / .2f, kUp = .0832499f / .2f;  // of the game's lens, run S072, trial 001

// The most that a marking is away from its thing, in degrees, with the game's camera and the eyes' turned as given in the world.
float Off(core::Quat game, core::Quat eyes, bool told) {
    const decima::ViewFrustum level{{100, 200, 30}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, .2f, 10000, .0832499f, -.0832499f,
                                    -.1988748f, .1988748f, 0};
    ds2::views::Construction made;
    made.input = *decima::TransformView(level, {game, {}});
    made.built.emplace().frustum = *decima::TransformView(level, {eyes, {}});
    const auto camera = ds2::MarksCameraOf(made);
    Check(camera && std::fabs(camera->across - kAcross) < 1e-5f, "the game's lens is read");
    // The headset's own space has nothing to do with the game's world.
    const core::Pose head{Look(133, 20, -7), {.2f, 1.6f, -.1f}};
    const auto plane = core::InterfaceOver(head, told ? std::optional(camera->turn) : std::nullopt, kAcross, kUp / kAcross, 2);
    float worst = 0;
    for (const float x : {-.9f, 0.f, .6f}) {
        for (const float y : {-.8f, 0.f, .7f}) {
            const auto& g = *made.input;
            const auto along = [&](int i) { return g.axis_forward[i] + g.axis_right[i] * x * kAcross + g.axis_up[i] * y * kUp; };
            const auto thing = core::Rotate(head.orientation, Seen(made.built->frustum, {along(0), along(1), along(2)}));
            const auto mark = plane.pose.position - head.position +
                              core::Rotate(plane.pose.orientation, {x * plane.width / 2, y * plane.height / 2, 0});
            worst = std::max(worst, Degrees(thing, mark));
        }
    }
    return worst;
}

}  // namespace

int main() {
    // On the board the camera of the game stays with the board: 40 degrees of the head took the markings 40 degrees away.
    Check(Off(Look(0, 0, 0), Look(40, 0, 0), false) > 35, "the head alone does not say where the game's camera looks");
    for (const float left : {0.f, 40.f, -40.f, 115.f, 180.f})
        for (const float up : {0.f, -35.f, 30.f})
            for (const float roll : {0.f, 15.f})
                Check(Off(Look(70, -8, 0), core::Multiply(Look(70, -8, 0), Look(left, up, roll)), true) < .1f,
                      "a marking lies on its thing wherever the head looks on a ride");
    // On foot the camera follows the look, level: nothing changes there, and a frame of delay is taken as it is.
    Check(Off(Look(25, 10, 0), Look(25, 10, 12), true) < .1f && Off(Look(25, 10, 0), Look(28, 9, 12), true) < .1f,
          "a marking lies on its thing on foot");

    ds2::views::Construction made;
    Check(!ds2::MarksCameraOf(made), "no camera, no place");
    made.input.emplace().near_plane = .2f;
    made.built.emplace();
    Check(!ds2::MarksCameraOf(made), "a camera without axes is no camera");

    ds2::MarksFrames frames;
    const auto at = [](float across) { return ds2::MarksCamera{across, {}}; };
    Check(!frames.Of(7, 1000), "nothing was read yet");
    for (std::uint64_t i = 1; i <= 40; ++i) frames.Note(i, 1000 + i * 8, at(static_cast<float>(i)));
    Check(frames.Of(38, 1330)->across == 38, "a picture gets the camera of its own frame, not the newest");
    Check(frames.Of(0, 1330)->across == 40 && frames.Of(3, 1330)->across == 40, "an unknown head gets the newest");
    Check(frames.Of(40, 1320 + 250) && !frames.Of(40, 1320 + 251), "an old camera is not used");
    // The hand comes back to the ear in another place: heads from before say nothing.
    frames.Note(41, 5000, at(41));
    Check(frames.Of(40, 5000)->across == 41, "a camera from before the pause is gone");
    auto room = at(42);
    using enum render::Interaction;
    room.caption = ds2::RoomCaption{RoomSleep, 0.f, -.22f, 0};
    frames.Note(42, 5020, room);
    Check(frames.Of(42, 5060)->caption.has_value(), "the room's mark has its own caption");
    Check(!frames.Of(0, 5060)->caption && !frames.Of(99, 5060)->caption, "a fallback camera cannot supply a room action");
    Check(!frames.Of(42, 5170)->caption, "an old caption expires even while the camera is usable");
    frames.Note(43, 5180, room);
    frames.Note(44, 5200, at(44));
    Check(!frames.Of(44, 5200)->caption && !frames.Of(43, 5200)->caption, "a withdrawn offer vanishes from pending frames too");
    frames.Note(45, 5220, room);
    Check(!frames.Of(43, 5220)->caption, "returning from a menu does not revive a caption from before it");
    room.caption->place = 1;
    frames.Note(46, 5240, room);
    Check(!frames.Of(45, 5240)->caption, "another place cancels the old action even if its words are the same");
    room.caption->guide = RoomPack;
    frames.Note(47, 5260, room);
    Check(!frames.Of(46, 5260)->caption && frames.Of(47, 5260)->caption->guide == RoomPack,
          "a different action at the same place replaces the old one");
    room.caption->guide = RoomMorningNight;
    frames.Note(48, 5280, room);
    room.caption->guide = RoomMorning;
    frames.Note(49, 5300, room);
    Check(!frames.Of(48, 5300)->caption && frames.Of(49, 5300)->caption->guide == RoomMorning,
          "a pending pair cannot outlive the change to a single time");
    room.caption->guide = RoomNight;
    frames.Note(50, 5320, room);
    Check(!frames.Of(49, 5320)->caption, "a change of focus retires the old time immediately");
    room.caption->quiet_focus = true;
    frames.Note(51, 5340, room);
    room.caption->quiet_focus = false;
    frames.Note(52, 5360, room);
    Check(!frames.Of(51, 5370)->caption && frames.Of(52, 5370)->caption,
          "ongoing speech or lost focus retires permission for the extra row even at the same time of day");

    // The mod's own frames show a pair a tenth of a second after the interface of a newer one has come. The markings go by their own head.
    struct Sent {
        std::uint64_t serial, lease;
    };
    const std::array<Sent, 4> sent{{{5, 1}, {6, 1}, {7, 1}, {8, 2}}};
    const auto drawn_over = [](std::uint64_t serial, std::uint64_t lease) {
        core::PictureHead head(serial);
        head.pose_lease = lease;
        return head;
    };
    const auto* own = ds2::HeadOfMarks(sent, drawn_over(7, 1));
    Check(own && own->serial == 7, "the interface is laid by the head that it was drawn for");
    Check(!ds2::HeadOfMarks(sent, drawn_over(8, 1)) && !ds2::HeadOfMarks(sent, drawn_over(4, 1)) && !ds2::HeadOfMarks(sent, {}),
          "a head of another session, a forgotten one and none at all leave it to the picture's");
    Check(std::fabs(ds2::TurnApart(Look(10, 0, 0), Look(16, 0, 0)) - 6) < .01f && ds2::TurnApart(Look(3, 2, 1), Look(3, 2, 1)) < .1f, "how far apart two heads look");
    std::puts("marks camera: ok");
}
