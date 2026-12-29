// The coating spray from the controllers to the keys of the game.
#include "body_fixture.h"
#include "core/ideas.h"

#include <algorithm>

namespace {

constexpr core::Vec3 kLeft{-.3f, 1.0f, -.2f};

struct Player {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    core::Pose can{{}, {.12f, 1.2f, -.45f}};  // it looks ahead
    int now = 1000, most = 0;  // the hardest pull that the game got
    bool x = false, seen = true, left = true;

    explicit Player(const char* way) {
        game.first_person = game.armed = true;
        game.firearm = way;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        std::string why;
        Check(feed.Begin(now, 60000, why), "begin with a spray");
        Run(20);
        x = false;
    }
    void Run(int frames) {
        for (int i = 0; i < frames; ++i) {
            hands.pose.left.grip = {left, left, {{}, kLeft}};
            hands.pose.right.grip = {true, true, can};
            hands.pose.right.aim = {seen, seen, can};
            feed.Send(Frame(now), hands);
            most = std::max(most, Triggers(game).second);
            x |= (Buttons(game) & core::kPadX) != 0;
            now += 11;
        }
    }
    void AtCase() {  // in his left hand
        const auto unit = [](core::Vec3 v) { return v * (1 / core::Length(v)); };
        const auto back = unit(can.position - kLeft), side = unit(core::Cross({0, 1, 0}, back));
        can.orientation = core::FromAxes(side, core::Cross(back, side), back);
    }
    void AtHimself() { can.orientation = {0, 1, 0, 0}; }
};
constexpr const char* kAhead = R"(, "spray_self": false)";

}  // namespace

int main() {
    Player player(kAhead);
    Check(player.feed.spray_held() && player.feed.spray_state().at == -1, "a lowered can still shows the load");
    player.hands.input.right.squeeze = 1;
    player.Run(40);
    Check(Triggers(player.game) == std::pair{255, 0} && !player.x, "the closed hand holds the can up");
    player.hands.input.right.trigger = 1;
    player.Run(20);
    Check(Triggers(player.game) == std::pair{255, 255} && !player.x, "and its trigger sprays ahead");
    const auto ahead = player.feed.spray_state();
    Check(ahead.held && ahead.points && ahead.at == 0 && ahead.pulls && ahead.fire && !ahead.self, "the log distinguishes a spray ahead");
    player.AtHimself();
    player.Run(40);
    Check(player.x && Triggers(player.game).second == 0, "turned to himself it asks the game for the other way first");
    player.game.firearm = R"(, "spray_self": true)";
    player.Run(20);
    Check(Triggers(player.game) == std::pair{255, 255}, "and sprays once the game has it");
    Check(player.feed.spray_at() == core::SprayAt::Himself, "his wrist hears where it points");
    player.hands.input.right.squeeze = 0;
    player.Run(10);
    Check(Triggers(player.game).first == 0, "the open hand lets it down");
    Check(!player.feed.spray_at() && player.feed.spray_held(), "the load still shows with no aim");
    player.game.firearm = "";
    player.game.armed = false;
    player.Run(1);
    Check(!player.feed.spray_state().held, "putting the spray away hides the load on the first answer");

    // Pulled for the other way, and then nobody knows where the can points, or the trigger does not say.
    Player lost(kAhead);
    lost.AtHimself();
    lost.hands.input.right.squeeze = lost.hands.input.right.trigger = 1;
    lost.most = 0;
    lost.Run(40);
    Check(lost.x && !lost.most, "the pull waits for the game");
    lost.seen = false;
    lost.Run(1);
    Check(lost.feed.spray_held() && !lost.feed.spray_state().points && !lost.feed.spray_at(), "lost aim is not a shot ahead");
    lost.Run(100);
    Check(!lost.most, "with no way to point it goes on waiting");
    lost.seen = true;
    lost.hands.input.right.trigger = 0, lost.hands.input.right.trigger_inactive = true;
    lost.Run(20);
    lost.hands.input.right.trigger = 1, lost.hands.input.right.trigger_inactive = false;
    lost.seen = false;
    lost.Run(1);
    Check(lost.feed.spray_held() && !lost.feed.spray_state().points && !lost.feed.spray_at(), "lost aim is not a shot ahead");
    lost.Run(20);
    Check(!lost.most, "a trigger that went missing was not let go");
    lost.hands.input.right.trigger = 0;
    lost.Run(5);
    lost.hands.input.right.trigger = 1;
    lost.Run(20);
    Check(lost.most == 255, "one that was let go and pulled again sprays as the game stands");

    // Pulled at the case in his left hand, and then the headset loses that hand alone (R41-58 of the review).
    Player blind(R"(, "spray_self": false, "hands": ["cargo", "gun"])");
    blind.AtCase();
    blind.hands.input.right.squeeze = blind.hands.input.right.trigger = 1;
    blind.most = 0;
    blind.Run(40);
    Check(blind.x && !blind.most, "a pull at the case waits for the game too");
    Check(blind.feed.spray_at() == core::SprayAt::Case, "and his wrist hears that it is the case");
    blind.left = false;
    blind.Run(2);
    Check(!blind.most, "a left hand that is lost opens nothing");
    blind.Run(100);
    Check(!blind.most, "however long");
    blind.left = true;
    blind.game.firearm = R"(, "spray_self": true, "hands": ["cargo", "gun"])";
    blind.Run(20);
    Check(blind.most == 255, "and with the game's change the same pull sprays");
    blind.game.firearm = R"(, "spray_self": false, "hands": ["cargo", "gun"])";
    blind.can.orientation = {};
    blind.left = false;
    blind.Run(5);
    blind.hands.input.right.trigger = 0;
    blind.Run(5);
    blind.hands.input.right.trigger = 1, blind.most = 0;
    blind.Run(20);
    Check(blind.most == 255, "a new pull ahead sprays, also with that hand out of sight");

    Player other(R"(, "cord": true)");
    other.AtHimself();
    other.hands.input.right.squeeze = 1;
    other.Run(60);
    Check(!other.x && Triggers(other.game).first == 0, "nothing else that he has in the hand hears any of this");

    core::Ideas::Turn(core::Idea::Spray, false);
    Player off(kAhead);
    off.AtHimself();
    off.hands.input.right.squeeze = 1;
    off.Run(60);
    Check(!off.x && Triggers(off.game).first == 0, "turned off, neither does the spray");
    std::puts("body spray: all passed");
}
