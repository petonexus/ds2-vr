// A ladder that both hands hold: where it points, and when opening them lays it.
#include "core/two_hand_aim.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <utility>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "two hand aim: %s\n", why);
    std::exit(1);
}

bool Near(core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < .002f; }

// The left hand nearer and higher, the right one 40 cm farther ahead and lower: a ladder that points down at the ground before him.
struct Player {
    core::TwoHandAim aim;
    core::TwoHandAim::Sample now{1000, {0, 1.6f, 0}, {core::Vec3{-.05f, 1.2f, -.25f}, core::Vec3{.05f, 1.0f, -.65f}}, {1, 1},
                                 core::Pose{{}, {.05f, 1.0f, -.65f}}, true, true};
    int presses = 0, held = 0;  // frames with the trigger down, and frames in which the preview stays up without his finger

    void For(unsigned ms) {
        for (unsigned t = 0; t < ms; t += 11) {
            now.time += 11;
            aim.Follow(now);
            presses += aim.Presses(now.time);
            held += aim.aim() && !now.trigger;
        }
    }
    core::Vec3 Way() const { return core::Rotate(aim.aim()->orientation, {0, 0, -1}); }
    void OpenLeft() { now.grips[0] = 0, now.trigger = false, now.own.reset(); }  // the finger goes with the hand
    void OpenRight() { now.grips[1] = 0; }
};

void Direction() {
    Player p;
    p.For(50);
    Check(p.aim.two() && Near(p.aim.aim()->position, {0, 1.1f, -.45f}), "the middle between the hands");
    const float length = std::sqrt(.1f * .1f + .2f * .2f + .4f * .4f);
    Check(Near(p.Way(), {.1f / length, -.2f / length, -.4f / length}), "along the line from the near hand to the far one, with its tilt");
    Check(std::abs(core::Rotate(p.aim.aim()->orientation, {1, 0, 0}).y) < .001f, "and no roll");
    std::swap(p.now.hands[0], p.now.hands[1]);
    Player other;
    other.now.hands = p.now.hands;
    other.For(50);
    Check(Near(other.Way(), {.1f / length, -.2f / length, -.4f / length}), "whichever hand is the near one");
}

void OneHand() {
    Player across;
    across.now.hands = {core::Vec3{-.2f, 1.1f, -.45f}, core::Vec3{.2f, 1.1f, -.45f}};
    across.now.own = core::Pose{{}, {.2f, 1.1f, -.45f}};
    across.For(50);
    Check(!across.aim.two() && Near(across.aim.aim()->position, {.2f, 1.1f, -.45f}), "hands side by side leave the aim to the right one");
    across.now.hands = {core::Vec3{-.02f, .9f, -.45f}, core::Vec3{.02f, 1.4f, -.46f}};
    across.For(50);
    Check(!across.aim.two(), "as does a ladder held upright");
    Player close;
    close.now.hands = {core::Vec3{0, 1.1f, -.40f}, core::Vec3{0, 1.1f, -.55f}};
    close.For(50);
    Check(!close.aim.two(), "and hands too near each other to tell a direction");
    // Turning out of the line does not flicker about one angle.
    Player turns;
    turns.For(50);
    turns.now.hands = {core::Vec3{-.17f, 1.1f, -.35f}, core::Vec3{.17f, 1.1f, -.55f}};
    turns.For(50);
    Check(turns.aim.two(), "a line that was taken is kept to 65 degrees");
    Player fresh;
    fresh.now.hands = turns.now.hands;
    fresh.For(50);
    Check(!fresh.aim.two(), "and taken only within 50");
    Player one;
    one.now.grips[0] = 0;
    one.For(300);
    Check(!one.aim.aim() && !one.presses, "one hand with the trigger is none of this");
    one.now.trigger = false;
    one.now.grips[1] = 0;
    one.For(300);
    Check(!one.aim.aim() && !one.presses, "and lets go as it always did");
}

// He holds no trigger: closing shows the ladder, and letting go lays it.
void GripsAlone() {
    const auto start = [](bool side_by_side) {
        Player p;
        p.now.trigger = false;
        if (side_by_side) p.now.hands = {core::Vec3{-.2f, 1.1f, -.45f}, core::Vec3{.2f, 1.1f, -.45f}}, p.now.own = core::Pose{{}, {.2f, 1.1f, -.45f}};
        return p;
    };
    for (const bool side_by_side : {true, false}) {
        auto p = start(side_by_side);
        p.For(300);
        Check(!p.aim.aim(), "hands that were closed before the ladder came out show nothing");
        p.now.grips[0] = 0;
        p.For(100);
        Check(!p.aim.aim(), "nor does one hand");
        p.now.grips[0] = 1;
        p.For(100);
        Check(p.aim.aim() && p.aim.two() != side_by_side, "the second one that closes shows it");
        p.now.hands[0]->x -= .3f;  // pulled long
        p.For(200);
        const auto spot = p.aim.aim()->position;
        p.now.grips = {0, 0};
        p.now.hands[1]->y -= .2f;
        p.For(100);
        Check(p.presses > 0 && Near(p.aim.aim()->position, spot), "and letting go lays it there");
        p.For(1500);
        Check(p.presses >= 12 && p.presses <= 15 && !p.aim.aim(), "once");
        p.now.grips = {1, 1};
        p.For(100);
        Check(p.aim.aim().has_value(), "the next one needs no more than that");
    }
    auto pulls = start(true);
    pulls.now.grips[0] = 0;
    pulls.For(50);
    for (int pull = 0; pull < 3; ++pull) {
        pulls.now.grips[0] = 1;
        pulls.For(700);
        pulls.now.grips[0] = 0;
        pulls.For(700);
        Check(!pulls.presses && pulls.aim.aim(), "a hand that lets go to pull anew leaves it standing");
    }
    pulls.For(900);
    Check(!pulls.presses && !pulls.aim.aim(), "and one that stays away puts it back");
    pulls.now.grips[1] = 0;
    pulls.For(300);
    Check(!pulls.presses, "without laying it");
    auto lost = start(false);
    lost.now.grips = {0, 0};
    lost.For(50);
    lost.now.grips = {1, 1};
    lost.For(100);
    const auto hand = std::exchange(lost.now.hands[0], std::nullopt);
    lost.For(200);
    Check(!lost.aim.aim(), "a hand out of sight holds nothing");
    lost.now.hands[0] = hand;
    lost.For(50);
    Check(lost.aim.aim().has_value(), "and holds it again when it is back, still closed");
    // His hands on the straps in S024: level with the eyes, 20 cm under them.
    auto straps = start(true);
    straps.now.hands = {core::Vec3{-.15f, 1.4f, .02f}, core::Vec3{.13f, 1.39f, .03f}};
    straps.now.grips = {0, 0};
    straps.For(50);
    straps.now.grips = {1, 1};
    straps.For(500);
    straps.now.hands = {core::Vec3{-.2f, 1.1f, -.45f}, core::Vec3{.2f, 1.1f, -.45f}};
    straps.For(500);
    Check(!straps.aim.aim(), "hands that closed at the chest straps show no ladder, wherever they go");
    straps.now.grips = {0, 0};
    straps.For(300);
    Check(!straps.presses, "and lay none as they open");
    straps.now.grips = {1, 1};
    straps.For(100);
    Check(straps.aim.aim().has_value(), "closed anew before him they show it");
}

void Lays() {
    Player p;
    p.For(200);
    const auto spot = *p.aim.aim();
    p.OpenLeft();
    p.OpenRight();
    p.now.hands[1]->y -= .2f;  // hands that open fall
    p.For(100);
    Check(p.presses > 0 && Near(p.aim.aim()->position, spot.position), "opening both presses the trigger, at the spot from before");
    p.For(1000);
    Check(p.presses >= 12 && p.presses <= 15 && !p.aim.aim(), "once and for 150 ms, and then the preview is let go");
    p.For(1000);
    Check(p.presses <= 15, "and never again without a new hold");

    for (const bool left_first : {true, false}) {
        Player after;
        after.For(200);
        left_first ? after.OpenLeft() : after.OpenRight();
        after.For(300);
        Check(!after.presses && after.aim.aim(), "one open hand alone lays nothing and takes nothing away");
        Check(!!after.held == left_first, "the preview stays up without the finger that opened with the hand");
        left_first ? after.OpenRight() : after.OpenLeft();
        after.For(200);
        Check(after.presses > 0, "the second one lays it");
    }
    Player refused;
    refused.now.accepted = false;
    refused.For(200);
    refused.OpenLeft();
    refused.OpenRight();
    refused.For(290);
    Check(!refused.presses && refused.aim.aim(), "where the game refuses the spot nothing is pressed");
    refused.For(50);
    refused.now.accepted = true;
    refused.For(300);
    Check(!refused.presses && !refused.aim.aim(), "and he keeps the ladder");
}

void LaysNothing() {
    // After the length was chosen: both hands open with the finger still on the trigger, to go on with one.
    Player length;
    length.For(200);
    length.now.grips = {0, 0};
    length.For(600);
    Check(!length.presses && !length.aim.aim(), "with the trigger held both open hands lay nothing");
    length.now.trigger = false;
    length.For(300);
    Check(!length.presses, "nor does the trigger that comes up later");
    // Everything let go in one breath, or the left hand with its trigger first, is letting go of the ladder, however the hands stand.
    for (const bool from_the_line : {false, true}) {
        for (const bool at_once : {true, false}) {
            Player side;
            if (from_the_line) side.For(200);
            side.now.hands = {core::Vec3{-.2f, 1.1f, -.45f}, core::Vec3{.2f, 1.1f, -.45f}};
            side.now.own = core::Pose{{}, {.2f, 1.1f, -.45f}};
            side.For(200);
            Check(side.aim.aim() && !side.aim.two(), "both closed side by side, as for the length");
            side.OpenLeft();
            if (!at_once) side.For(100);
            side.OpenRight();
            side.For(1000);
            Check(side.presses >= 12 && side.presses <= 15 && !side.aim.aim(), "side by side, all let go lays it too");
        }
    }
    Player onto;
    onto.now.hands = {core::Vec3{-.2f, 1.1f, -.45f}, core::Vec3{.2f, 1.1f, -.45f}};
    onto.For(200);
    onto.now.hands = Player{}.now.hands;
    onto.For(200);
    onto.OpenLeft();
    onto.OpenRight();
    onto.For(200);
    Check(onto.presses > 0, "and from there onto one line they lay it");
    Player waits;
    waits.For(200);
    waits.OpenLeft();
    waits.For(1400);
    Check(waits.aim.aim().has_value(), "the right hand holds it for a while alone");
    waits.For(200);
    waits.OpenRight();
    waits.For(300);
    Check(!waits.aim.aim() && !waits.presses, "and later opens without laying it");
    Player finger;
    finger.For(200);
    finger.now.trigger = false;
    finger.For(2000);
    Check(finger.aim.aim() && !finger.presses, "a finger that leaves the trigger takes nothing from two closed hands");
    Player back;
    back.For(200);
    back.OpenLeft();
    back.For(300);
    back.now.grips[0] = 1, back.now.trigger = true;
    back.For(1000);
    back.OpenRight();
    back.For(200);
    Check(back.aim.aim() && !back.presses, "a hand that closes again holds on, and the count begins anew");
    Player lost;
    lost.For(200);
    lost.now.hands[0].reset();
    lost.For(20);
    lost.OpenLeft();
    lost.OpenRight();
    lost.For(300);
    Check(!lost.presses, "a hand out of sight lets go of nothing");
}

// The left hand closes on the ladder that the right one carries, open or closed. The places are his, from the axes of his right hand
// turned to the room: S008 and S014.
void LeftAlone() {
    const core::Vec3 right{.12f, 1.05f, -.32f};
    const auto start = [&](core::Vec3 from_right) {
        Player p;
        p.now.trigger = false, p.now.left_alone = true;
        p.now.hands = {right + from_right, right};
        p.now.own = core::Pose{{}, right};
        p.now.grips = {0, 0};
        p.For(100);
        return p;
    };
    const core::Vec3 places[]{{-.15f, -.05f, -.25f}, {-.23f, .08f, -.22f}, {-.36f, .19f, -.11f}, {-.12f, .08f, -.17f}};
    for (const auto& place : places) {
        for (const bool right_closed : {false, true}) {
            auto p = start(place);
            p.now.grips[1] = right_closed;
            p.For(100);
            Check(!p.aim.aim(), "the right hand alone shows nothing");
            p.now.grips[0] = 1;
            p.For(11);
            Check(p.aim.aim() && p.aim.left(), "the left one shows the ladder as it closes on it");
            p.For(900);
            Check(p.aim.left() && !p.presses, "and stays on it");
            p.now.grips[0] = 0;
            p.For(100);
            Check(!p.aim.left() && (p.presses > 0) == !right_closed, "it lays it as it opens, if the right one is open");
            p.now.grips[1] = 0;
            p.For(100);
            Check(p.presses > 0, "or as that one opens too");
            p.For(1000);
            Check(p.presses <= 15 && !p.aim.aim(), "once");
        }
    }
    auto keeps = start(places[0]);
    keeps.now.grips = {1, 1};
    keeps.For(700);
    keeps.now.grips[0] = 0;
    keeps.For(1600);
    keeps.now.grips[1] = 0;
    keeps.For(300);
    Check(!keeps.presses && !keeps.aim.aim(), "the right one kept closed until the preview is gone keeps the ladder, as before");
    auto tap = start(places[0]);
    tap.now.grips[0] = 1;
    tap.For(300);
    tap.now.grips[0] = 0;
    tap.For(500);
    Check(!tap.presses && !tap.aim.aim(), "a short tap lays nothing");
    auto refused = start(places[0]);
    refused.now.accepted = false;
    refused.now.grips[0] = 1;
    refused.For(700);
    refused.now.grips[0] = 0;
    refused.For(600);
    Check(!refused.presses && !refused.aim.aim(), "nor does a spot that the game refuses");
    auto opens = start(places[0]);
    opens.now.grips = {1, 1};
    opens.For(700);
    const auto spot = opens.aim.aim()->position;
    opens.now.grips[1] = 0;
    opens.now.own->position.y = opens.now.hands[1]->y -= .2f;
    opens.For(300);
    Check(Near(opens.aim.aim()->position, spot), "a right hand that opens does not move the spot");
    opens.For(200);
    Check(opens.aim.left() && Near(opens.aim.aim()->position, spot - core::Vec3{0, .1f, 0}), "and then aims on, open");
    auto far = start({-.55f, 0, -.1f});
    far.now.grips[0] = 1;
    far.For(700);
    Check(!far.aim.aim(), "a hand that closes elsewhere is not on the ladder");
    far.now.hands[0] = right + places[0];
    far.For(700);
    Check(!far.aim.aim(), "nor is it when it comes there closed");
    auto chest = start(places[0]);
    chest.now.hands = {core::Vec3{-.13f, 1.35f, -.08f}, right};
    chest.now.grips[0] = 1;
    chest.For(700);
    Check(!chest.aim.aim(), "and one at the chest strap holds that");
    auto before = Player{};
    before.now = start(places[0]).now;
    before.now.grips[0] = 1;
    before.For(700);
    Check(!before.aim.aim(), "a hand that was closed before the ladder came out shows nothing");
    auto finger = start(places[0]);
    finger.now.trigger = true;
    finger.For(50);
    finger.now.grips[0] = 1;
    finger.For(700);
    finger.OpenLeft();
    finger.For(700);
    Check(!finger.presses, "with the trigger first it is the way with one hand, which lays nothing by letting go");
    auto lost = start(places[0]);
    lost.now.grips[0] = 1;
    lost.For(700);
    const auto hand = std::exchange(lost.now.hands[0], std::nullopt);
    lost.For(50);
    Check(!lost.aim.aim() && !lost.presses, "a hand out of sight lays nothing");
    lost.now.hands[0] = hand;
    lost.For(50);
    Check(lost.aim.left(), "and is on it again when it is back, still closed");
    auto off = start(places[0]);
    off.now.left_alone = false;
    off.now.grips[0] = 1;
    off.For(700);
    off.now.grips[0] = 0;
    off.For(300);
    Check(!off.aim.aim() && !off.presses, "and with the switch off one hand is none of this");
}

}  // namespace

int main() {
    Direction();
    OneHand();
    GripsAlone();
    Lays();
    LaysNothing();
    LeftAlone();
    std::puts("two hand aim: ok");
}
