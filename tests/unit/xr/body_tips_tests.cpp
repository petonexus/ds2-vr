// What the player has taken, for the tips of the tutorial: only what the game says that he has. And which of their gestures worked.
#include "body_fixture.h"

#include <string>
#include <string_view>

namespace {

using core::Taken;

struct Player {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    core::Vec3 right{.3f, 1.0f, -.2f};
    core::Quat turned{};  // of the right hand, which else points ahead
    int now = 1000;

    Player() {
        game.first_person = true;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        std::string why;
        Check(feed.Begin(now, 60000, why), "begin on foot");
        Run();
    }
    void Run(int frames = 6) {
        for (int i = 0; i < frames; ++i) {
            hands.pose.left.grip = {true, true, {{}, {-.3f, 1.0f, -.2f}}};
            hands.pose.right.grip = hands.pose.right.aim = {true, true, {turned, right}};
            feed.Send(Frame(now), hands);
            now += 11;
        }
    }
    // `out`: a weapon. `more`: what else the reply says.
    std::optional<core::Taking> With(bool out, const std::string& more) {
        game.armed = out;
        game.firearm = more;
        Run();
        return feed.taken();
    }
    // Of the last frame and the ones before it since the last call.
    bool Does(Taken what, std::string_view tip) {
        const auto deeds = feed.TakeDeeds();
        return (deeds.doing | deeds.did) & core::LessonBit(what, tip);
    }
};

bool Is(const std::optional<core::Taking>& has, Taken what, bool by_hand = false) { return has && has->what == what && has->by_hand == by_hand; }

void Deeds() {
    Player player;
    const auto pistol = [](bool sight) { return std::string(R"(, "firearm": 21, "sight": )") + (sight ? "true" : "false") + R"(, "long_gun": false, "launcher": false)"; };
    player.With(true, pistol(false));
    Check(!player.feed.TakeDeeds().doing, "a gun that hangs in the hand teaches nothing");
    player.hands.input.right.squeeze = 1;
    player.With(true, pistol(true));
    Check(player.Does(Taken::Gun, "RightGrip"), "a gun that aims is the first tip");
    player.game.aimed = true;
    player.Run();
    Check(player.Does(Taken::Gun, "HoldGun"), "and the left hand on it another");
    player.game.aimed = false;
    player.hands.input.right.squeeze = 0;
    player.With(false, "");
    Check(!player.feed.TakeDeeds().doing, "put away, it is over");

    // A box that he lets go of behind his shoulder, and one that he only puts down.
    for (const bool behind : {true, false}) {
        player.hands.input.right.squeeze = 1;
        player.right = {.3f, 1.0f, -.2f};
        player.With(false, R"(, "hands": ["free", "cargo"])");
        player.right = behind ? core::Vec3{.22f, 1.5f, .25f} : core::Vec3{.3f, 1.0f, -.3f};
        player.Run(80);  // no swing is left of the way there
        player.feed.TakeDeeds();
        player.hands.input.right.squeeze = 0;
        player.With(false, R"(, "hands": ["free", "free"])");
        const auto deeds = player.feed.TakeDeeds();
        Check(deeds.did == (behind ? core::LessonBit(Taken::Cargo, "Stow") : 0), "only behind the shoulder it is stowed");
        Check(!player.feed.TakeDeeds().did, "and it is told once");
    }

    player.right = {.3f, 1.0f, -.2f};
    player.game.vehicle = true;
    player.With(false, R"(, "board": true)");
    player.hands.input.right.primary = true;
    player.Run();
    Check(!player.feed.TakeDeeds().did, "A with no case beside the board takes nothing, and teaches nothing");
    player.feed.SetRidePiece(true);
    player.Run();
    Check(player.Does(Taken::Board, "A"), "the button that takes the case beside the board");
    player.hands.input.right.primary = false;
    player.game.vehicle = false;

    // The game's own reload by B, an empty B, and a reload without one (R42-11 of the review).
    const std::string reloads = pistol(false) + R"(, "reloading": true)";
    player.With(true, pistol(false));
    player.Run(80);
    player.feed.TakeDeeds();
    player.With(true, reloads);
    Check(!player.feed.TakeDeeds().did, "a reload that the game begins by itself is not his");
    player.With(true, pistol(false));
    player.hands.input.right.secondary = true;
    player.Run();
    Check(!player.feed.TakeDeeds().did, "nor is a B with a full magazine one");
    player.With(true, reloads);
    Check(player.Does(Taken::Gun, "BMagazine"), "B and then the game's reload is");
    player.hands.input.right.secondary = false;

    // The spray's tip speaks of the load.
    player.right = {.12f, 1.2f, -.45f};
    player.hands.input.right.squeeze = 1;
    player.With(true, R"(, "spray_self": false)");
    player.Run(40);
    player.hands.input.right.trigger = 1;
    player.Run();
    Check(Triggers(player.game) == std::pair{255, 255} && !player.Does(Taken::Spray, "Spray"), "a spray at the world is not one over the load");
    player.turned = {0, 1, 0, 0};
    player.With(true, R"(, "spray_self": true)");
    Check(player.Does(Taken::Spray, "Spray"), "one at himself is");
}

}  // namespace

int main() {
    Deeds();
    Player player;
    Check(!player.feed.taken(), "with empty hands there is nothing to say");
    const std::string pistol = R"(, "firearm": 21, "sight": false, "long_gun": false, "launcher": false)";
    Check(Is(player.With(true, pistol), Taken::Gun), "a gun, which the game reloads");
    player.feed.SetManualReload(true);
    Check(Is(player.With(true, pistol), Taken::Gun, true), "or his hands do");
    Check(Is(player.With(true, R"(, "spray_self": false)"), Taken::Spray), "the spray");
    Check(Is(player.With(true, R"(, "builder": 107, "builder_ready": true, "builder_hand": true)"), Taken::LadderTool), "a ladder in the hand");
    Check(!player.With(true, R"(, "cord": true)"), "the cord has no tip");
    Check(Is(player.With(false, R"(, "hands": ["free", "cargo"])"), Taken::Cargo), "a box");
    player.game.nearby = "[false, true]";
    Check(!player.With(false, R"(, "hands": ["free", "cargo"])"), "but not one that only lies near");
    player.game.nearby = "[false, false]";
    Check(!player.With(false, R"(, "hands": ["free", "strap"])"), "and not a strap");
    player.game.vehicle = true;
    Check(Is(player.With(false, R"(, "board": true)"), Taken::Board), "the board");
    player.hands.focused = false;
    player.Run(1);
    Check(!player.feed.taken(), "nothing while the headset gives the controllers to somebody else");
    std::puts("body tips: all passed");
}
