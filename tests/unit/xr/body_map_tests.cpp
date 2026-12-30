// The game's map in closed hands, from the poses of the controllers to the stick, the triggers and the tabs that the game gets.
#include "body_fixture.h"

namespace {

struct Rig {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    unsigned time = 1000;
    std::array<core::Vec3, 2> at{core::Vec3{-.2f, 1.2f, -.4f}, core::Vec3{.2f, 1.2f, -.4f}};

    // The page comes up over the world, or on the flat screen with no camera of the mod.
    explicit Rig(bool world, core::MenuStick page = core::MenuStick::TerminalMap) {
        game.first_person = world;
        game.menu_open = !world;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        std::string why;
        Check(feed.Begin(time, 60000, why, true), "begin while navigating");
        feed.OnMenu(page);
        Run(3);
    }
    void Step() {
        game.requests.clear();
        hands.pose.left.grip = {true, true, {{}, at[0]}};
        hands.pose.right.grip = {true, true, {{}, at[1]}};
        feed.Send(Frame(time), hands);
        time += 10;
    }
    void Run(int frames) {
        for (int i = 0; i < frames; ++i) Step();
    }
    std::pair<int, int> Stick(int side = 0) const {
        std::istringstream words(Sent(game, "pad xr"));
        std::string word;
        std::pair<int, int> stick;
        for (int count = 1; words >> word; ++count) {
            if (count == 6 + 2 * side) stick.first = std::stoi(word);
            if (count == 7 + 2 * side) stick.second = std::stoi(word);
        }
        return stick;
    }
    bool Still() const { return Stick() == std::pair{0, 0} && Stick(1) == std::pair{0, 0} && !Buttons(game) && Triggers(game) == std::pair{0, 0}; }
};

void LostEarSqueeze() {
    Rig r(true, core::MenuStick::Analog);
    auto& left = r.hands.input.left;
    r.at[0] = {-.14f, 1.66f, .07f};
    left.squeeze = 1;
    r.Run(3);
    Check(r.feed.shows_interface(), "the ear owns this grip");
    left.squeeze_inactive = true;
    left.squeeze = 0;
    r.Step();
    Check(!r.feed.shows_interface(), "no visor with a missing squeeze binding");
    r.at[0] = {-.2f, 1.2f, -.4f};
    left.squeeze_inactive = false;
    left.squeeze = r.hands.input.right.squeeze = 1;
    r.Run(3);
    Check(Triggers(r.game) == std::pair{0, 0}, "a synthetic zero cannot hand the visor grip to the straps");
    left.squeeze = 0;
    r.Run(3);
    left.squeeze = 1;
    r.Run(3);
    Check(Triggers(r.game) == std::pair{255, 255}, "a real release and squeeze can hold both straps");
}

void Moves(bool world) {
    Rig r(world);
    Check(r.feed.taken() && r.feed.taken()->what == core::Taken::Map && !r.feed.TakeDeeds().doing, "the open map is the moment for what two hands do there");
    r.hands.input.right.squeeze = 1;
    r.Run(3);
    Check(!r.feed.TakeDeeds().doing, "a hand that only closes has not done yet what a tip says");
    Check(r.Still(), "a hand that closes does not change the tab yet");
    r.at[1].x += .1f;
    r.Step();
    Check(r.Stick().first < -9830 && !r.Stick().second && !Buttons(r.game), "it drags the map to the right");
    Check(r.feed.TakeDeeds().doing == core::LessonBit(core::Taken::Map, "MapDrag"), "which is what the second tip says");
    r.at[1].x -= .1f;
    r.at[1].y -= .1f;
    r.Step();
    Check(!r.Stick().first && r.Stick().second > 9830, "and down");
    r.hands.input.right.squeeze = 0;
    r.Step();
    Check(r.Still(), "and lets it go at once");
    r.Run(30);
    Check(r.Still(), "with no tab after it");

    r.hands.input.left.squeeze = r.hands.input.right.squeeze = 1;
    r.Step();
    Check(!r.feed.TakeDeeds().doing, "nor have two");
    r.at[0].x -= .05f, r.at[1].x += .05f;
    r.Run(2);
    Check(Triggers(r.game) == std::pair{0, 255} && r.Stick() == std::pair{0, 0} && !Buttons(r.game), "two hands apart zoom in");
    Check(r.feed.TakeDeeds().doing == core::LessonBit(core::Taken::Map, "MapBoth"), "which is what the first tip says");
    r.at[0].x += .1f, r.at[1].x -= .1f;
    r.Run(2);
    Check(Triggers(r.game) == std::pair{255, 0} && r.Stick() == std::pair{0, 0} && !Buttons(r.game), "and together zoom out");
    r.hands.input.left.squeeze = r.hands.input.right.squeeze = 0;
    r.Step();
    Check(r.Still(), "and open they stop");
    r.at = {core::Vec3{-.2f, 1.2f, -.4f}, core::Vec3{.2f, 1.2f, -.4f}};
    r.Run(3);
    r.hands.input.left.squeeze = r.hands.input.right.squeeze = 1;
    r.Run(2);
    r.at[0].y += .1f, r.at[1].y -= .1f;
    r.Run(2);
    Check(r.Stick(1).first < -9830 && !r.Stick(1).second && r.Stick() == std::pair{0, 0}, "turned like a wheel they turn the map by the other stick");
}

// The buttons of the page that the hands do not take.
void Keeps() {
    Rig r(true);
    r.hands.input.left.squeeze = 1;
    r.Run(10);
    r.hands.input.left.squeeze = 0;
    r.Step();
    Check(Buttons(r.game) == core::kPadLeftShoulder, "a short squeeze changes the tab");
    r.Run(20);
    Check(r.Still(), "once");
    r.hands.input.left.stick_y = 1;
    r.hands.input.right.trigger = 1;
    r.Step();
    Check(r.Stick() == std::pair{0, 32767} && Triggers(r.game) == std::pair{0, 255}, "the stick and the triggers do what they did");
}

// The mod's wheel over the map: the left hand comes to its ear and pushes the stick to the left.
void Wheel() {
    Rig r(true);
    r.at[0] = {-.14f, 1.66f, .07f};
    r.Run(3);
    r.hands.input.left.stick_x = -1;
    r.Step();
    Check(Buttons(r.game) == core::kPadLeft, "the wheel opens");
    r.hands.input.left.stick_x = 0;
    r.Step();
    r.hands.input.right.squeeze = 1;
    r.Step();
    Check(Buttons(r.game) == core::kPadRightShoulder, "with the wheel open a grip is its button at once");
    r.at[1].x += .2f;
    r.Step();
    Check(r.Stick() == std::pair{0, 0}, "and no hand moves the map under it");
}

// The gesture used for reading an entire choice is the same one that already gives the D-pad.
void SceneEar() {
    for (int side : {0, 1}) {
        Rig r(false, core::MenuStick::Other);
        auto& hand = side ? r.hands.input.right : r.hands.input.left;
        const auto below = r.at[side];
        Check(!r.feed.at_menu_ear(), "a resting hand does not ask to read");
        r.at[side] = {side ? .14f : -.14f, 1.66f, .07f};
        for (unsigned i = 0; i < 55; ++i) {
            r.Step();
            Check(r.feed.at_menu_ear() && r.Still(), "either hand asks to read before sending any input and without Grip");
        }
        for (const auto key : {core::kPadUp, core::kPadDown, core::kPadLeft, core::kPadRight}) {
            hand.stick_x = key == core::kPadRight ? 1.f : key == core::kPadLeft ? -1.f : 0.f;
            hand.stick_y = key == core::kPadUp ? 1.f : key == core::kPadDown ? -1.f : 0.f;
            r.Step();
            Check(r.feed.at_menu_ear() && Buttons(r.game) == key && r.Stick(side) == std::pair{0, 0},
                  "one direction without analog movement or confirmation");
            hand.stick_x = hand.stick_y = 0;
            r.Step();
            Check(r.Still(), "centering releases the direction");
        }
        r.feed.Hold(true);
        r.Step();
        Check(!r.feed.at_menu_ear(), "the VR panel has the hands");
        r.feed.Hold(false);
        r.hands.focused = false;
        r.Step();
        Check(!r.feed.at_menu_ear(), "no gesture without focus");
        r.hands.focused = true;
        r.Step();
        Check(r.feed.at_menu_ear() && r.Still(), "focus alone does not select an answer");
        r.at[side] = below;
        r.Step();
        Check(!r.feed.at_menu_ear() && r.Still(), "lowering the hand is silent");
        r.feed.End();
        Check(!r.feed.at_menu_ear(), "no gesture survives the session");
    }
}

void InterruptedChoice() {
    for (int side : {0, 1}) {
        Rig r(false, core::MenuStick::Other);
        auto& hand = side ? r.hands.input.right : r.hands.input.left;
        r.at[side] = {side ? .14f : -.14f, 1.66f, .07f};
        r.Step();
        hand.stick_y = 1;
        r.Step();
        Check(Buttons(r.game) == core::kPadUp, "the first push answers the scene");

        // The pose survives a lost stick binding. Its synthetic zero is not a release.
        hand.stick_inactive = true;
        hand.stick_y = 0;
        r.Run(3);
        Check(r.Still(), "a missing stick stops the direction");
        if (side) Check(r.feed.at_menu_ear(), "a lost right stick binding leaves the tracked reading gesture intact");
        hand.stick_inactive = false;
        hand.stick_y = 1;
        for (int frame = 0; frame < 3; ++frame) {
            r.Step();
            Check(r.Still(), side ? "a held right stick cannot answer twice after reconnecting"
                                  : "a held left stick cannot answer twice after reconnecting");
        }
        hand.stick_y = 0;
        r.Step();
        hand.stick_y = -1;
        r.Step();
        Check(Buttons(r.game) == core::kPadDown, "a new push after a tracked centre answers normally");
    }
}

// Lead can report Analog directly while the returning camera still has no head lease.
void SceneReturn() {
    Rig r(false, core::MenuStick::Other);
    r.at[1] = {.14f, 1.66f, .07f};
    r.Step();
    r.hands.input.right.stick_y = 1;
    r.Run(3);
    Check(Buttons(r.game) == core::kPadUp && !r.feed.head_taken(), "the right ear answers the scene on the flat screen");
    r.game.menu_open = false;
    r.feed.Return(r.time);
    r.feed.OnMenu(core::MenuStick::Analog);
    for (int i = 0; i < 40; ++i) {
        r.Step();
        Check(r.Still(), "the answer ends before the camera returns and stays released through the blend");
    }
    Check(r.feed.head_taken(), "the same hand stayed at the ear until the world came back");
    r.hands.input.right.stick_y = 0;
    r.Step();
    r.hands.input.right.stick_y = 1;
    r.Step();
    Check(Buttons(r.game) == core::kPadUp, "a fresh world direction works at the same ear");
    r.feed.OnMenu(core::MenuStick::Other);
    r.Step();
    Check(r.feed.at_menu_ear() && r.Still(), "coming back into a scene allows reading without answering");
}

void LostMapGrip() {
    for (bool world : {false, true}) {
        Rig r(world);
        auto& hand = r.hands.input.right;
        hand.squeeze = 1;
        r.Run(3);
        hand.squeeze_inactive = true;
        hand.squeeze = 0;
        r.Run(2);
        hand.squeeze_inactive = false;
        hand.squeeze = 1;
        r.Run(2);
        hand.squeeze = 0;
        r.Step();
        Check(r.Still(), "reconnecting while held and then opening is not a tab tap");
        hand.squeeze = 1;
        r.Run(3);
        hand.squeeze = 0;
        r.Step();
        Check(Buttons(r.game) == core::kPadRightShoulder, "a new tap works after a tracked release");
    }
}

void InterruptedTabs() {
    for (const auto page : {core::MenuStick::List, core::MenuStick::Other, core::MenuStick::RouteMap}) {
        for (bool left : {true, false}) {
            Rig r(false, page);
            auto& hand = left ? r.hands.input.left : r.hands.input.right;
            const auto key = left ? core::kPadLeftShoulder : core::kPadRightShoulder;
            hand.squeeze = 1;
            r.Step();
            Check(Buttons(r.game) == key, "a grip changes tabs on an ordinary page");
            hand.squeeze = 0;
            hand.squeeze_inactive = true;
            r.Step();
            Check(r.Still(), "lost pressure ends the press");
            hand.squeeze_inactive = false;
            for (float pressure : {1.f, .5f, 1.f}) {
                hand.squeeze = pressure;
                r.Step();
                Check(r.Still(), "a reconnect or partial release cannot repeat the tab");
            }
            hand.squeeze = 0;
            r.Step();
            hand.squeeze = 1;
            r.Step();
            Check(Buttons(r.game) == key, "a real release rearms the tab");
        }
    }
}

void Elsewhere() {
    for (const auto page : {core::MenuStick::List, core::MenuStick::Other}) {
        Rig r(true, page);
        r.hands.input.right.squeeze = 1;
        r.Step();
        Check(Buttons(r.game) == core::kPadRightShoulder, "on the other pages a grip is its button at once");
        r.at[1].x += .2f;
        r.Step();
        Check(r.Stick() == std::pair{0, 0} && Buttons(r.game) == core::kPadRightShoulder, "and its way moves nothing");
    }
    Rig r(true);
    r.hands.input.right.squeeze = 1;
    r.Step();
    r.at[1].x += .2f;
    r.Step();
    Check(r.Stick().first < 0, "it drags");
    r.feed.OnMenu(core::MenuStick::Analog);
    r.feed.Return(r.time);
    r.Run(3);
    Check(r.Stick() == std::pair{0, 0}, "and nobody walks off with it as the map closes");
}

}  // namespace

int main() {
    LostEarSqueeze();
    Moves(true);
    Moves(false);
    Keeps();
    Wheel();
    SceneEar();
    InterruptedChoice();
    SceneReturn();
    LostMapGrip();
    InterruptedTabs();
    Elsewhere();
    std::puts("closed hands move the map on its page alone");
}
