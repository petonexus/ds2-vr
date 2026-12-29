// A ladder planted by striking the hand down, from the poses of the controllers to the trigger that the game gets.
#include "body_fixture.h"

#include <cmath>

namespace {

struct Planter {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    int now = 1000;
    float down = 0;  // metres that the right hand has gone down

    explicit Planter(int tool = 107) {
        game.first_person = true;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        hands.pose.left.grip = {true, true, {{}, {-.15f, 1.2f, -.3f}}};
        std::string why;
        Check(feed.Begin(now, 60000, why), "begin with a ladder");
        Run(3);
        game.armed = true;
        Answer(tool, true);
        Run(3);
        hands.input.left.trigger = 1;
        Run(30);
        Check(Triggers(game) == std::pair{255, 0}, "the preview is up");
    }
    void Answer(int tool, bool accepts) {
        game.firearm = ", \"builder\": " + std::to_string(tool) + R"(, "builder_ready": true, "builder_hand": true)" +
                       (accepts ? R"(, "builder_accepts": true)" : R"(, "builder_accepts": false)");
    }
    // One frame. The wrist tips down by as much as the hand goes down.
    void Step() {
        const float half = -.3f - down;
        hands.pose.right.grip = {true, true, {{}, {.2f, 1.15f - down, -.3f}}};
        hands.pose.right.aim = {true, true, {{std::sin(half / 2), 0, 0, std::cos(half / 2)}, {.2f, 1.15f - down, -.3f}}};
        feed.Send(Frame(now), hands);
        now += 11;
    }
    void Run(int frames) {
        for (int i = 0; i < frames; ++i) Step();
    }
    // The last seven numbers of the arms' request are the aim: its height and how it tips are enough here.
    std::vector<float> Aim() const {
        std::istringstream words(Sent(game, "arms"));
        std::vector<std::string> all;
        for (std::string word; words >> word;) all.push_back(word);
        const auto at = std::ranges::find(all, "aim");
        Check(all.end() - at >= 8, "the arms get an aim: " + Sent(game, "arms"));
        std::vector<float> aim;
        for (int i = 1; i <= 7; ++i) aim.push_back(std::stof(at[i]));
        return aim;
    }
    // Strikes down by 30 cm in 0.2 s and stays there. How many frames had the trigger down, and in how many presses.
    std::pair<int, int> Strike(int frames_after = 40) {
        int pressed = 0, presses = 0;
        bool was = false;
        for (int i = 1; i <= 18 + frames_after; ++i) {
            const float t = std::min(1.f, static_cast<float>(i) / 18);
            down = .30f * t * t * (3 - 2 * t);
            Step();
            const bool is = Triggers(game).second > 30;
            pressed += is, presses += is && !was;
            was = is;
            if (is) Check(Aim() == before, "while the trigger is down the game has the aim from before the stroke");
        }
        return {pressed, presses};
    }
    std::vector<float> before;
};

void Plants(int tool) {
    Planter player(tool);
    player.before = player.Aim();
    const auto [frames, presses] = player.Strike();
    Check(presses == 1 && frames >= 10 && frames <= 16, "a stroke presses the trigger once, long enough for the game: " + std::to_string(frames));
    Check(player.Aim() != player.before, "and then the hand aims again");
    Check(Triggers(player.game) == std::pair{255, 0}, "with the preview still up");
    player.down = 0;
    player.Run(40);
    player.before = player.Aim();
    Check(player.Strike().second == 1, "the next one needs a stroke of its own");
}

void Refused() {
    Planter player;
    player.Answer(107, false);
    player.Run(10);
    Check(player.Strike() == std::pair{0, 0}, "a spot that the game refuses is not planted");
    Planter late;
    late.before = late.Aim();
    late.game.firearm = R"(, "builder": 107, "builder_ready": true, "builder_hand": false, "builder_accepts": true)";
    Check(late.Strike() == std::pair{0, 0}, "nor one that does not follow the hand");
    late.Answer(107, true);
    late.Run(20);
    Check(Triggers(late.game).second == 0, "and an old stroke never plants later");
}

void OnlyThen() {
    Planter kit(105);
    Check(kit.Strike() == std::pair{0, 0}, "a building kit keeps the trigger");
    Planter walks;
    walks.hands.input.left.stick_y = .9f;
    Check(walks.Strike() == std::pair{0, 0}, "nothing is planted while he walks");
    Planter lowers;
    lowers.hands.input.left.trigger = 0;
    Check(lowers.Strike() == std::pair{0, 0}, "nor without the preview");
    Planter trigger;
    trigger.hands.input.right.trigger = 1;
    trigger.Step();
    Check(Triggers(trigger.game) == std::pair{255, 255}, "the trigger plants as before");
    trigger.hands.input.right.trigger = 0;
    trigger.Step();
    Check(Triggers(trigger.game) == std::pair{255, 0}, "and comes up as before");
    Planter panel;
    panel.before = panel.Aim();
    for (int i = 1; i <= 12; ++i) panel.down = .02f * i, panel.Step();
    panel.feed.Hold(true);
    panel.Run(3);
    panel.feed.Hold(false);
    panel.Run(20);
    Check(Triggers(panel.game).second == 0, "opening the panel ends the stroke");
}

}  // namespace

int main() {
    Plants(107);
    Plants(110);
    Refused();
    OnlyThen();
    std::puts("a hand that strikes down plants the spot from before the stroke");
}
