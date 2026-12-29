// The label on a held box: when it shows and hides, and that it lies on the face that he sees.
#include "core/cargo_label.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <optional>

#include "core/cargo_facts.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "cargo label: %s\n", why);
    std::exit(1);
}

core::Quat Yaw(float degrees) {
    const float half = degrees * std::numbers::pi_v<float> / 360;
    return {0, std::sin(half), 0, std::cos(half)};
}

struct Player {
    unsigned ms;
    std::uint64_t now = 1000;
    core::Pose head{{}, {0, 1.6f, 0}};
    std::optional<core::Vec3> face;
    bool calm = true;
    core::CargoLabel label;

    explicit Player(unsigned frame) : ms(frame) {}
    void Hold(float ahead, float up = -.1f) { face = head.position + core::Vec3{0, up, -ahead}; }
    void For(unsigned total) { for (unsigned t = 0; t < total; t += ms) label.Follow(now += ms, head, face, calm); }
    void Show() {
        Hold(.35f);
        For(700);
        Check(label.shown(), "a box at rest before his eyes shows its label");
    }
};

void Shows(unsigned ms) {
    Player p(ms);
    p.Hold(.35f);
    p.For(400);
    Check(!p.label.shown(), "not before half a second");
    p.For(200);
    Check(p.label.shown(), "but then");
    p.For(5000);
    Check(p.label.shown(), "and for as long as he looks");
    Player far(ms);
    far.Hold(.50f, 0);
    far.For(3000);
    Check(!far.label.shown(), "a box at 50 cm is carried and not looked at");
    // He walks with it. The box and his head go at the same speed.
    Player walks(ms);
    walks.Hold(.35f);
    for (unsigned t = 0; t < 1000; t += ms) {
        const core::Vec3 step{0, 0, -.0015f * static_cast<float>(ms)};
        walks.head.position = walks.head.position + step;
        walks.face = *walks.face + step;
        walks.For(ms);
    }
    Check(walks.label.shown(), "a walk does not count as a movement of the box");
    // It arrives in his view at 60 cm a second and stops there.
    Player comes(ms);
    float ahead = .85f;
    for (; ahead > .35f; ahead -= .0006f * static_cast<float>(ms)) comes.Hold(ahead), comes.For(ms);
    Check(!comes.label.shown(), "nothing on the way");
    comes.For(400);
    Check(!comes.label.shown(), "nor as it stops");
    comes.For(500);
    Check(comes.label.shown(), "but once it has rested");
}

void Hides(unsigned ms) {
    const auto ends = [&](const char* why, unsigned within, auto change) {
        Player p(ms);
        p.Show();
        change(p);
        p.For(within);
        Check(!p.label.shown(), why);
    };
    ends("a box farther than 52 cm", ms, [](Player& p) { p.Hold(.55f, 0); });
    ends("a look 45 degrees to the side", ms, [](Player& p) { p.head.orientation = Yaw(45); });
    ends("a box that goes behind the head", ms, [](Player& p) { p.Hold(-.25f); });
    ends("a hand that opens, or a box that is about to be stowed", ms, [](Player& p) { p.calm = false; });
    ends("a box put down", ms, [](Player& p) { p.face.reset(); });
    ends("a time without frames", 1, [](Player& p) { p.now += 400; });
    // Still near and in view, but on its way.
    Player p(ms);
    p.Show();
    unsigned moved = 0;
    for (float side = 0; p.label.shown() && side < .3f; side += .0008f * static_cast<float>(ms), moved += ms) {
        p.face = p.head.position + core::Vec3{side, -.1f, -.35f};
        p.For(ms);
    }
    Check(!p.label.shown() && moved < 250, "a box that moves at 80 cm a second");
    // A small movement, as of a hand that turns the box, and a look that wanders keep it.
    Player q(ms);
    q.Show();
    for (float side = 0; side < .1f; side += .0002f * static_cast<float>(ms)) {
        q.face = q.head.position + core::Vec3{side, -.1f, -.35f};
        q.For(ms);
    }
    q.head.orientation = Yaw(-20);
    q.For(500);
    Check(q.label.shown(), "20 cm a second and a look 20 degrees aside leave it there");
}

void LiesOnTheFace() {
    const core::Vec3 eyes{0, 1.6f, 0};
    // A case of 40 x 30 x 20 cm, 50 cm before him and a little lower, with its own axes along the room's.
    const core::CargoBox box{{0, 1.4f, -.5f}, {1, 0, 0}, {0, 0, -1}, {0, 1, 0}, {-.2f, -.15f, -.1f}, {.2f, .15f, .1f}};
    const auto face = core::FaceToward(box, eyes);
    Check(face && std::abs(face->z + .35f) < .001f && face->y > 1.4f && face->y < 1.5f, "the near face, between its middle and the eyes");
    Check(core::CargoGap(*face, box) < .001f, "on the box and not in it");
    // Its origin at the bottom, as the game has it for some.
    const core::CargoBox stands{{0, 1.3f, -.5f}, {1, 0, 0}, {0, 0, -1}, {0, 1, 0}, {-.2f, -.15f, 0}, {.2f, .15f, .2f}};
    const auto same = core::FaceToward(stands, eyes);
    Check(same && core::Length(*same - *face) < .001f, "wherever its origin is");
    Check(!core::FaceToward(box, {0, 1.4f, -.5f}), "none from inside the box");

    const core::Pose head{Yaw(0), eyes};
    const auto plane = core::LabelOnBox(head, *face, 2);
    Check(plane && std::abs(plane->width / plane->height - 2) < .001f && plane->width > .1f && plane->width < .2f, "a card of its size");
    const auto to_eyes = eyes - plane->pose.position;
    const auto front = core::Rotate(plane->pose.orientation, {0, 0, 1});
    Check(core::Dot(front, to_eyes) / core::Length(to_eyes) > .999f, "turned to the eyes");
    Check(std::abs(core::Length(plane->pose.position - *face) - .01f) < .001f, "one centimetre before the face");
    Check(std::abs(core::Rotate(plane->pose.orientation, {1, 0, 0}).y) < .001f, "level");
    // The head on its side tips nothing.
    const float half = 40 * std::numbers::pi_v<float> / 360;
    const auto tilted = core::LabelOnBox({{0, 0, std::sin(half), std::cos(half)}, eyes}, *face, 2);
    Check(tilted && std::abs(core::Rotate(tilted->pose.orientation, {1, 0, 0}).y) < .001f, "level for a head on its side too");
    Check(!core::LabelOnBox(head, eyes + core::Vec3{0, 0, -.1f}, 2), "none at the nose");
}

void Percents() {
    Check(core::PercentLeft(75, 100) == 75 && core::PercentLeft(0, 100) == 0 && core::PercentLeft(100, 100) == 100, "the plain ones");
    Check(core::PercentLeft(99.9f, 100) == 99 && core::PercentLeft(.2f, 100) == 1, "never 100 for a scratched one, nor 0 for one that holds");
    Check(!core::PercentLeft(50, 0) && !core::PercentLeft(-1, 100) && !core::PercentLeft(130, 100), "a dash for what cannot be");
}

}  // namespace

int main() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Shows(ms);
        Hides(ms);
    }
    LiesOnTheFace();
    Percents();
    return 0;
}
