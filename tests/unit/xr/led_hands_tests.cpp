// With the setting on, and an age of the pictures, the game is told where a hand that only moves will be when it is seen.
#include "body_fixture.h"

#include <cmath>
#include <functional>
#include <sstream>

namespace {

struct Player {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame controls;
    std::uint64_t now = 1000;
    int refresh = 0;

    explicit Player(float age, bool sooner = true) {
        game.vehicle = false;
        controls.focused = true;
        controls.input.left.active = controls.input.right.active = true;
        std::string error;
        Check(feed.Begin(now, 60'000, error), "the game takes the player");
        feed.SetPictureAge(age);
        feed.SetSoonerHands(sooner);
    }
    void Refresh(float x) { Refresh(core::Vec3{.2f + x, 1.2f, -.3f}); }
    void Refresh(core::Vec3 right) {
        auto frame = Frame(now += 11);
        frame.display_time = 5'000'000'000LL + ++refresh * 11'111'111LL;
        controls.pose.left.grip = {true, true, {{}, {-.2f, 1.2f, -.3f}}};
        controls.pose.right.grip = {true, true, {{}, right}};
        controls.pose.right.aim = {true, true, {{}, right + core::Vec3{0, .05f, -.05f}}};
        feed.Send(frame, controls, true);
    }
    // "arms sample <id> <time>", the head's seven numbers, then seven and three curls for each hand.
    std::vector<float> Arms() const {
        std::istringstream words(Sent(game, "arms"));
        std::string word;
        for (int i = 0; i < 4; ++i) words >> word;
        std::vector<float> out;
        while (words >> word) out.push_back(word == "lost" ? 9999.f : std::strtof(word.c_str(), nullptr));
        return out;
    }
};

std::vector<float> After(float speed, bool sooner, float age = .1f) {
    Player player(age, sooner);
    for (int i = 0; i < 40; ++i) player.Refresh(speed * static_cast<float>(i) / 90);
    return player.Arms();
}

void OnlyTheHandThatMoves() {
    constexpr std::size_t kRight = 17;
    const auto now = After(1, false), then = After(1, true), still = After(0, true), before = After(0, false);
    Check(now.size() >= 27 && now.size() == then.size(), "both tell the game of the head and both hands");
    Check(std::abs(then[kRight] - now[kRight] - .03f) < .001f, "a hand at 1 m/s is drawn 3 cm ahead");
    for (std::size_t i = 0; i < now.size(); ++i) Check(i == kRight || std::abs(then[i] - now[i]) < 1e-5f, "nothing else of the player moves with it");
    Check(still == before, "hands at rest stay where they are");
    Check(After(1, true, 0) == now, "and so do all of them without the mod's own frames");
}

void TheAimGoesWithTheHand() {
    Player player(.1f);
    for (int i = 0; i < 40; ++i) player.Refresh(static_cast<float>(i) / 90);
    const auto grip = player.feed.Ahead(xr::Hand::Right, player.controls.pose.right.grip.pose), aim = player.feed.Ahead(xr::Hand::Right, player.controls.pose.right.aim.pose);
    const auto apart = aim.position - grip.position;
    Check(std::abs(apart.x) < 1e-5f && std::abs(apart.y - .05f) < 1e-5f && std::abs(apart.z + .05f) < 1e-5f, "a gun and its aim stay one piece");
    Check(core::Length(player.feed.Ahead(xr::Hand::Left, player.controls.pose.left.grip.pose).position - core::Vec3{-.2f, 1.2f, -.3f}) == 0, "the other hand is at rest");
}

// How far ahead the right hand is drawn after a third of a second at 1 m/s, with the game in the state that `set` gives it.
float Led(const std::function<void(Player&)>& set) {
    Player player(.1f);
    set(player);
    for (int i = 0; i < 40; ++i) player.Refresh(static_cast<float>(i) / 90);
    const auto& hand = player.controls.pose.right.grip.pose;
    return core::Length(player.feed.Ahead(xr::Hand::Right, hand).position - hand.position);
}

void AHandThatAimsOrHoldsIsLeftAlone() {
    Check(Led([](Player&) {}) > .02f, "an empty hand is shown sooner");
    Check(Led([](Player& p) { p.game.vehicle = true; }) == 0, "not in a vehicle");
    Check(Led([](Player& p) { p.feed.Hold(true); }) == 0, "not while the panel is open");
    Check(Led([](Player& p) { p.game.armed = true; }) > .02f, "a gun that only hangs in the hand is");
    Check(Led([](Player& p) { p.game.armed = true, p.controls.input.left.trigger = 1; }) == 0, "not one that aims");
    Check(Led([](Player& p) { p.game.armed = true, p.controls.input.right.trigger = 1; }) == 0, "nor one that fires");
}

// "It gets a bit lost near the body" (S024, 35:59 of the voice): the glove was drawn in the chest, past the strap.
void NearTheBodyTheHandIsWhereItIs() {
    const auto led = [](core::Vec3 from, core::Vec3 way) {
        Player player(.1f);
        for (int i = 0; i < 40; ++i) player.Refresh(from + way * (static_cast<float>(i) / 90));
        const auto& hand = player.controls.pose.right.grip.pose;
        return core::Length(player.feed.Ahead(xr::Hand::Right, hand).position - hand.position);
    };
    // The eyes are 1.7 m high and look along -z. Each way ends after 0.43 s.
    Check(led({.15f, 1.45f, -.48f}, {0, 0, 1}) < .002f, "a hand that reaches the strap is drawn on it");
    Check(led({.15f, 1.0f, -.05f}, {0, 1, 0}) < .002f, "one that comes up along the chest as well");
    Check(led({.15f, 1.45f, -.10f}, {0, 0, -1}) > .02f, "in front of the body it is shown sooner");
    Check(led({.25f, 1.45f, .05f}, {1, 0, 0}) > .02f, "and so is an arm stretched to the side");
}

}  // namespace

int main() {
    OnlyTheHandThatMoves();
    TheAimGoesWithTheHand();
    AHandThatAimsOrHoldsIsLeftAlone();
    NearTheBodyTheHandIsWhereItIs();
}
