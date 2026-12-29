// A place of the player's room in the ship: first person goes on, with the buttons as the game names them there and no gesture of the
// world.
#include "body_fixture.h"

#include <cmath>
#include <cstdint>

namespace {

struct Rig {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    std::uint64_t time = 1000;
    bool turns = true;

    explicit Rig(core::MenuStick menu) {
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        hands.pose.left.grip = {true, true, {{}, {-.2f, 1.2f, -.4f}}};
        hands.pose.right.grip = {true, true, {{}, {.2f, 1.2f, -.4f}}};
        std::string why;
        Check(feed.Begin(time, 60000, why, true), "begin");
        feed.SetTurn(45, 90);
        feed.OnMenu(menu);
        for (int i = 0; i < 80; ++i) Step();
    }
    void Step(float height = 1.7f) {
        time += 10;
        auto frame = Frame(time);
        for (auto& view : frame.views) view.pose.position.y = height;
        feed.Send(frame, hands, turns);
    }
    float Heading() const {
        std::istringstream words(Sent(game, "head"));
        std::string token;
        for (int i = 0; i < 12; ++i) words >> token;
        float degrees = 0;
        return words >> degrees ? degrees : 0;
    }
    int Press(bool xr::HandInput::*button, bool right) {
        auto& hand = right ? hands.input.right : hands.input.left;
        hand.*button = true;
        Step();
        const int sent = Buttons(game);
        hand.*button = false;
        for (int i = 0; i < 80; ++i) Step();
        return sent;
    }
};

void NativeButtons() {
    Rig room(core::MenuStick::Room), page(core::MenuStick::Other);
    Check(room.feed.head_taken(), "the room takes first person by itself, and keeps it");
    Check(!page.feed.head_taken(), "a page of the game does not");
    using Hand = xr::HandInput;
    Check(room.Press(&Hand::primary, true) == core::kPadA && room.Press(&Hand::secondary, true) == core::kPadB &&
          room.Press(&Hand::primary, false) == core::kPadX && room.Press(&Hand::secondary, false) == core::kPadY,
          "each button is the one that the game draws beside the words");
    room.hands.input.left.stick_y = .5f;
    room.Step();
    Check(Sent(room.game, "pad xr").ends_with(" 0 16384 0 0"), "the left stick is the game's");
    room.hands.input.left.stick_y = 0;
    room.Step();
}

// A choice on the D-pad, which the controllers lack: the stick of a hand beside its ear has it there, as in the game's menus.
void Arrows() {
    for (const bool right : {false, true}) {
        Rig room(core::MenuStick::Room);
        (right ? room.hands.pose.right : room.hands.pose.left).grip.pose.position = {right ? .14f : -.14f, 1.66f, .07f};
        for (int i = 0; i < 80; ++i) room.Step();
        auto& hand = right ? room.hands.input.right : room.hands.input.left;
        const auto lean = [&](float x, float y) {
            hand.stick_x = x, hand.stick_y = y;
            room.Step();
            const int sent = Buttons(room.game);
            hand.stick_x = hand.stick_y = 0;
            for (int i = 0; i < 10; ++i) room.Step();
            return sent;
        };
        Check(lean(0, 1) == core::kPadUp && lean(0, -1) == core::kPadDown && lean(-1, 0) == core::kPadLeft && lean(1, 0) == core::kPadRight,
              "each direction of the stick beside the ear is that of the D-pad, and nothing else is pressed");
        Check(room.feed.head_taken(), "and first person goes on");
    }
}

// The setting is turned on in the VR panel, which holds the controls: the flat screen stays behind it, and first person comes by itself
// as it closes.
void PanelCloses() {
    Rig room(core::MenuStick::Other);
    room.feed.Hold(true);
    room.feed.OnMenu(core::MenuStick::Room);
    for (int i = 0; i < 500; ++i) room.Step();
    Check(!room.feed.head_taken(), "no first person under the open panel, however long it stays");
    room.feed.Hold(false);
    for (int i = 0; i < 150; ++i) room.Step();
    Check(room.feed.head_taken(), "and within a second and a half of its end");
}

void NothingOfTheWorld() {
    Rig room(core::MenuStick::Room), world(core::MenuStick::Analog);
    room.game.crouched = world.game.crouched = false;
    int crouches = 0, ducks = 0;
    for (int i = 0; i < 60; ++i) {
        room.Step(1.2f);
        world.Step(1.2f);
        crouches += (Buttons(room.game) & core::kPadRightShoulder) != 0;
        ducks += (Buttons(world.game) & core::kPadRightShoulder) != 0;
    }
    Check(!crouches && ducks, "leaning over in the room is no crouch, as it is on foot");
}

void Turning() {
    Rig room(core::MenuStick::Room);
    room.hands.input.right.stick_x = 1;
    for (int i = 0; i < 50; ++i) room.Step();
    Check(std::abs(room.Heading()) > 30, "the right stick turns the view");
    Check(Sent(room.game, "pad xr").ends_with(" 0 0 0 0"), "and the game's own camera does not turn on top");
    room.hands.input.right.stick_x = 0;
    room.Step();
    const float before = room.Heading();
    room.turns = false;  // what lies on the table is what turns
    room.hands.input.right.stick_x = 1;
    for (int i = 0; i < 50; ++i) room.Step();
    Check(room.Heading() == before && Sent(room.game, "pad xr").ends_with(" 0 0 32767 0"),
          "where the game turns a thing, the stick is all its own");
}

}  // namespace

int main() {
    NativeButtons();
    Arrows();
    PanelCloses();
    NothingOfTheWorld();
    Turning();
    return 0;
}
