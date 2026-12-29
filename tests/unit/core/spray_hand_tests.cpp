// The coating spray in the hand: when it aims, sprays, and asks the game for its other way.
#include "core/spray_hand.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "spray hand: %s\n", why);
    std::exit(1);
}

using core::SprayAt, core::SprayHand;
constexpr core::Pose kHead{{}, {0, 1.7f, 0}};
constexpr core::FloorAxes kAxes{{0, 0, -1}, {1, 0, 0}};

core::Pose Can(core::Vec3 at, core::Vec3 to) {
    const auto toward = to - at;
    const auto back = toward * (-1 / core::Length(toward));
    auto side = core::Cross({0, 1, 0}, back);
    side = side * (1 / core::Length(side));
    return {core::FromAxes(side, core::Cross(back, side), back), at};
}

void Points() {
    const core::Vec3 before{.25f, 1.2f, -.45f}, beside{.45f, 1.2f, .1f};
    const auto at = [&](SprayHand& hand, core::Vec3 from, core::Vec3 to, std::optional<core::Vec3> other = {}, bool lost = false) {
        return hand.At(kHead, kAxes, Can(from, to), other, lost);
    };
    SprayHand hand;
    Check(at(hand, before, {.25f, 1.1f, -3}) == SprayAt::Ahead, "a can that looks ahead is not for him");
    Check(at(hand, before, {.6f, .2f, -1.4f}) == SprayAt::Ahead, "nor one that looks at a case on the ground");
    Check(at(hand, before, {0, 1.2f, .1f}) == SprayAt::Himself, "one turned to his chest is");
    hand = {};
    Check(at(hand, beside, {0, 1.3f, .38f}) == SprayAt::Himself, "and one that looks at what he has on his back");
    hand = {};
    const core::Vec3 held{-.25f, 1.2f, -.5f};
    Check(at(hand, before, held, held) == SprayAt::Case, "and one at the case in his other hand");
    Check(!at(hand, before, held, {}, true) && !at(hand, before, {.25f, 1.1f, -3}, {}, true), "a hand that the headset loses with it says nothing");
    Check(at(hand, before, held, held) == SprayAt::Case, "until it is back");
    Check(at(hand, before, {0, 1.2f, .1f}, {}, true) == SprayAt::Himself, "but his body is where it was");
    hand.Follow(1000, true, false, false, true);
    Check(at(hand, before, {.25f, 1.1f, -3}, {}, true) == SprayAt::Ahead, "and a can that left it for the world means the world");
    hand = {};
    Check(at(hand, before, held) == SprayAt::Ahead, "a hand with none is no case");
    const core::Vec3 chest{0, 1.2f, -.3f};
    Check(at(hand, {.3f, 1.2f, -.6f}, {0, 1.2f, 0}, chest) == SprayAt::Case, "a case before his chest is what he means");
}

// A game that changes its way `after` ms from a press, or never.
struct Game {
    SprayHand hand;
    std::uint64_t now = 1000, pressed_at = 0;
    bool self = false, down = false, changes = true;
    int presses = 0, sprayed = 0;
    SprayHand::Keys Step(bool aims, std::optional<bool> pulls, std::optional<bool> wants) {
        const auto keys = hand.Follow(now, aims, pulls, self, wants);
        if (keys.change && !down) ++presses, pressed_at = now;
        down = keys.change;
        if (changes && pressed_at && now - pressed_at >= 60) self = !self, pressed_at = 0;
        sprayed += keys.fire;
        now += 11;
        return keys;
    }
    void For(unsigned ms, bool aims, std::optional<bool> pulls, std::optional<bool> wants) {
        for (const auto end = now + ms; now < end;) Step(aims, pulls, wants);
    }
};

void Changes() {
    Game game;
    game.For(1000, false, true, true);
    Check(!game.presses && !game.sprayed, "an open hand asks for nothing");
    game.For(1000, true, true, false);
    Check(!game.presses && game.sprayed > 80, "the closed one sprays ahead, as the game stands");
    game.sprayed = 0;
    game.For(100, true, true, true);
    Check(!game.presses, "a can that only swings past him changes nothing");
    game.For(1500, true, true, true);
    Check(game.presses == 1 && game.self, "held at himself it asks once");
    Check(game.sprayed > 80, "and sprays there");
    game.For(1500, true, true, false);
    Check(game.presses == 2 && !game.self, "and back");
    game.For(1500, true, true, {});
    Check(game.presses == 2, "a hand that the headset does not see leaves it");
}

void Waits() {
    Game game;
    game.For(200, true, true, true);
    Check(!game.presses && !game.sprayed, "the can comes up first, and nothing is wasted the wrong way");
    Game deaf;
    deaf.changes = false;
    deaf.For(3500, true, true, true);
    Check(deaf.presses == SprayHand::kTries && !deaf.sprayed, "a game that does not change is asked no more, and that pull sprays nothing");
    deaf.For(50, true, false, true);
    deaf.For(1000, true, true, true);
    Check(deaf.sprayed > 80 && deaf.presses == SprayHand::kTries, "the next one sprays as the game stands, and asks for nothing");
    deaf.For(200, false, false, true);
    deaf.For(1000, true, false, true);
    Check(deaf.presses > SprayHand::kTries, "the next time that he aims it is asked again");
    deaf.sprayed = 0;
    deaf.For(300, true, true, false);
    Check(deaf.sprayed > 20, "pointed the game's own way it just sprays");
    deaf.For(500, true, true, true);
    deaf.sprayed = 0;
    deaf.For(1000, true, true, true);
    Check(!deaf.sprayed, "and after that a refusal of before counts no more");
}

// One pull for the case in a hand that goes out of sight, over his body and back to where the case must be.
void OverHimself() {
    const core::Vec3 before{.25f, 1.2f, -.45f}, held{-.25f, 1.2f, -.5f};
    SprayHand hand;
    std::uint64_t now = 1000;
    const auto step = [&](core::Vec3 to, std::optional<core::Vec3> other, bool pulls) {
        const auto at = hand.At(kHead, kAxes, Can(before, to), other, !other);
        now += 11;
        return hand.Follow(now, true, pulls, false, at ? std::optional(*at != SprayAt::Ahead) : std::nullopt).fire;
    };
    bool fired = false;
    for (int i = 0; i < 5; ++i) fired |= step(held, held, true);
    for (int i = 0; i < 5; ++i) fired |= step(held, {}, true);
    for (int i = 0; i < 5; ++i) fired |= step({0, 1.2f, .1f}, {}, true);
    for (int i = 0; i < 50; ++i) fired |= step(held, {}, true);
    Check(!fired, "the same pull does not spray ahead");
    step(held, {}, false);
    Check(step(held, {}, true), "a new one does");
}

// A pull that waits for the other way, while the headset or the controller goes missing (R41-10 of the review).
void Lost() {
    for (const unsigned pulled : {100u, 300u, 600u}) {  // before the game was asked, during that press, and while it owes the answer
        Game game;
        game.changes = false;
        game.For(pulled, true, true, true);
        game.For(3000, true, true, {});
        Check(!game.sprayed, "a can that the headset loses does not open a pull that waits");
        const int presses = game.presses;
        game.For(400, true, {}, {});
        game.For(400, false, {}, {});
        game.For(400, true, true, {});
        Check(!game.sprayed && game.presses == presses, "nor does a controller that says nothing for a while, nor a grip that slips");
        game.self = true;
        game.For(200, true, true, {});
        Check(game.sprayed > 10, "the game's change does");
    }
    Game anew;
    anew.changes = false;
    anew.For(600, true, true, true);
    anew.For(50, true, false, {});
    anew.For(200, true, true, {});
    Check(anew.sprayed > 10, "and so does a new pull with nothing asked of it");
    Game back;
    back.changes = false;
    back.For(600, true, true, true);
    back.For(50, true, true, {});
    back.For(200, true, true, false);
    Check(back.sprayed > 10, "or a hand that points the game's own way again");
    Game slips;
    slips.changes = false;
    slips.For(600, true, true, true);
    const auto keys = slips.Step(false, true, true);
    Check(!keys.aim && !keys.fire && keys.shut, "a pull that waits is nobody's while the can is down");
}

}  // namespace

int main() {
    Points();
    Changes();
    Waits();
    Lost();
    OverHimself();
    std::puts("spray hand: all passed");
}
