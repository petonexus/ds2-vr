// The length of a ladder in both hands, from the poses of the controllers to the button that swaps it.
#include "body_fixture.h"

namespace {

// A player with a ladder in his hands, its preview up, and a game that swaps the length 200 ms after the button goes down.
struct Builder {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    int now = 1000, tool = 107, swaps_at = 0, presses = 0;
    float apart = 0;  // metres that the right hand has gone away from the left one
    bool long_one = false, says = true, down = false;

    explicit Builder(int held = 107) : tool(held) {
        game.first_person = true;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        hands.pose.left.grip = {true, true, {{}, {-.15f, 1.2f, -.3f}}};
        std::string why;
        Check(feed.Begin(now, 60000, why), "begin with a ladder");
        game.armed = true;
        Run(6);
        hands.input.left.trigger = 1;
        Run(30);
        Check(Triggers(game) == std::pair{255, 0}, "the preview is up");
    }
    void Step() {
        if (swaps_at && now >= swaps_at) long_one = !long_one, swaps_at = 0;
        game.firearm = ", \"builder\": " + std::to_string(tool) + R"(, "builder_ready": true, "builder_hand": true, "builder_accepts": true)" +
                       (!says ? "" : long_one ? R"(, "builder_long": true)" : R"(, "builder_long": false)");
        hands.pose.right.grip = hands.pose.right.aim = {true, true, {{}, {.15f + apart, 1.2f, -.3f}}};
        feed.Send(Frame(now), hands);
        const bool is = (Buttons(game) & core::kPadX) != 0;
        if (is && !down) ++presses, swaps_at = now + 200;
        down = is;
        now += 11;
    }
    void Run(int frames) {
        for (int i = 0; i < frames; ++i) Step();
    }
    void Close(bool left = true, bool right = true) {
        hands.input.left.squeeze = left ? 1.f : 0.f;
        hands.input.right.squeeze = right ? 1.f : 0.f;
        Run(5);
    }
    // The right hand goes there in half a second, and the preview stays as it is.
    void To(float metres) {
        const float from = apart;
        for (int i = 1; i <= 45; ++i) {
            apart = from + (metres - from) * static_cast<float>(i) / 45;
            Step();
            if (hands.input.left.trigger == 1) Check(Triggers(game) == std::pair{255, 0}, "the preview stays up, and nothing is built");
        }
    }
};

void Chooses(int tool) {
    Builder player(tool);
    player.Close();
    player.To(.2f);
    player.Run(100);
    Check(player.presses == 1 && player.long_one, "both hands apart press X once, for the long ladder");
    player.To(.4f);
    player.Run(100);
    Check(player.presses == 1, "farther asks for nothing more");
    player.To(.1f);
    player.Run(100);
    Check(player.presses == 2 && !player.long_one, "and together once more, for the short one");
    player.hands.input.right.trigger = 1;
    player.Step();
    Check(Triggers(player.game) == std::pair{255, 255}, "the trigger plants as before");
}

void OnlyThen() {
    Builder shown;
    shown.long_one = true;
    shown.Close();
    shown.To(.3f);
    shown.Run(50);
    Check(!shown.presses, "the long one is there already");
    Builder one;
    one.Close(false, true);
    one.To(.3f);
    Check(!one.presses, "one hand alone aims");
    Builder silent;
    silent.says = false;
    silent.Close();
    silent.To(.3f);
    silent.Run(50);
    Check(!silent.presses, "with no word on the length nothing is pressed");
    Builder lowered;
    lowered.hands.input.left.trigger = 0;
    lowered.Run(3);
    lowered.Close();
    lowered.To(.3f);
    Check(!lowered.presses, "nor without the preview");
    Builder kit(105);
    kit.Close();
    kit.To(.3f);
    Check(!kit.presses, "a building kit keeps its X");
    Builder finger;
    finger.hands.input.left.primary = true;
    finger.Step();
    Check((Buttons(finger.game) & core::kPadX) != 0, "X on the controller swaps as before");
}

}  // namespace

int main() {
    Chooses(107);
    Chooses(108);
    OnlyThen();
    std::puts("both hands swap the length of the ladder in the preview");
}
