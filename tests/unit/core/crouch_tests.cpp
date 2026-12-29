// A head that goes down in the room crouches the player and one that comes up stands it, with the game's own crouch button
// and only at those two moments.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>

#include "core/body_request.h"
#include "core/crouch_press.h"
#include "core/head_down.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "crouch: %s\n", why);
    std::exit(1);
}

void TheHeadHasSomeRoomBeforeItTurns() {
    core::HeadDown head;
    Check(!head.Follow(0.f) && !head.Follow(-0.2f) && !head.Follow(-0.25f), "a head is not down until it is below 25 cm");
    Check(head.Follow(-0.26f), "below that it is down");
    Check(head.Follow(-0.2f) && head.Follow(-0.15f), "a head that rises a little is still down");
    Check(!head.Follow(-0.14f), "above 15 cm under where it began it is up again");
    Check(!head.Follow(-0.2f) && !head.Follow(-0.25f), "and a little lower does not put it down again");
    Check(head.Follow(-0.5f) && head.Follow(std::nullopt), "a head that is not tracked leaves a head that is down down");
    Check(!head.Follow(0.f) && !head.Follow(std::nullopt), "and one that is up, up");
}

// The player's fit moves the line that the head must pass, and the one it must come back over stays 10 cm above it.
void TheFitSetsHowDeepTheHeadGoes() {
    core::HeadDown deep;
    deep.SetDepth(0.4f);
    Check(!deep.Follow(-0.3f) && !deep.Follow(-0.38f), "at 40 cm a head is not down at 30 cm, nor at 38");
    Check(deep.Follow(-0.42f), "below 40 it is");
    Check(deep.Follow(-0.32f), "it is still down 10 cm higher than where it went down, at 32 cm under");
    Check(!deep.Follow(-0.28f), "and up above 30 cm");
    core::HeadDown shallow;
    shallow.SetDepth(0.15f);
    Check(!shallow.Follow(-0.1f) && shallow.Follow(-0.16f), "at 15 cm a head 16 cm down is down");
    Check(shallow.Follow(-0.06f) && !shallow.Follow(-0.04f), "and up again above 5 cm");
    core::HeadDown standard;
    standard.SetDepth(0.25f);
    Check(!standard.Follow(-0.25f) && standard.Follow(-0.26f) && standard.Follow(-0.15f) && !standard.Follow(-0.14f),
          "a depth of 25 cm is the standard one: the same lines");
}

// The game: it crouches or stands `delay` milliseconds after the button goes down, if it takes that press. `missed` presses
// go by unnoticed. `says` is what its reply has of that, `lag` milliseconds late, as the filtered eyes of the animation are.
struct Game {
    bool crouched = false, known = true, button = false;
    int missed = 0, presses = 0;
    std::uint64_t delay = 200, lag = 400, toggle_at = 0;
    std::optional<bool> said;  // what the reply says now, once the game has said anything
    std::uint64_t changed_at = 0;
    std::optional<bool> says() const { return known ? std::optional(said.value_or(crouched)) : std::nullopt; }
    void Set(bool value) { crouched = value, said = value; }  // a crouch that came before, and shows already
    void Feel(bool pressed, std::uint64_t now) {
        if (pressed && !button) {
            ++presses;
            if (missed > 0) --missed;
            else toggle_at = now + delay;
        }
        button = pressed;
        if (toggle_at && now >= toggle_at) {
            crouched = !crouched;
            toggle_at = 0;
            changed_at = now;
        }
        if (!said || (*said != crouched && now >= changed_at + lag)) said = crouched;
    }
};

struct Seen {
    int presses = 0;  // the times the button went down
    std::uint64_t held = 0;  // milliseconds that it was down
};

// Frames of 10 ms with the head `down`, for `ms`.
Seen Run(core::CrouchPress& press, Game& game, bool down, std::uint64_t& now, std::uint64_t ms) {
    Seen seen;
    for (const auto end = now + ms; now < end; now += 10) {
        const bool pressed = press.Follow(down, game.says(), now);
        seen.presses += pressed && !game.button;
        seen.held += pressed ? 10 : 0;
        game.Feel(pressed, now);
    }
    return seen;
}

void TheHeadGoingDownCrouchesAndComingUpStands() {
    core::CrouchPress press;
    Game game;
    std::uint64_t now = 100000;
    auto seen = Run(press, game, false, now, 3000);
    Check(seen.presses == 0 && !game.crouched, "a head that stays up presses nothing");
    seen = Run(press, game, true, now, 3000);
    Check(seen.presses == 1 && seen.held == core::CrouchPress::kHoldMs && game.crouched,
          "a head that goes down presses the button once, for 150 ms, and the game crouches");
    seen = Run(press, game, true, now, 3000);
    Check(seen.presses == 0 && game.crouched, "and leaves it be while it stays down");
    seen = Run(press, game, false, now, 3000);
    Check(seen.presses == 1 && seen.held == core::CrouchPress::kHoldMs && !game.crouched, "a head that comes up presses it again, and the player stands");
    seen = Run(press, game, false, now, 3000);
    Check(seen.presses == 0 && !game.crouched, "and then leaves it");
}

void OnlyAnEdgeOfTheHeadPresses() {
    core::CrouchPress press;
    Game game;
    std::uint64_t now = 100000;
    game.Set(true);  // crouched with the stick, with the head up in the room
    Check(Run(press, game, false, now, 5000).presses == 0 && game.crouched, "a crouch of the stick is not undone by a head that is up");
    Check(Run(press, game, true, now, 3000).presses == 0 && game.crouched, "a head that goes down where the game is crouched has nothing to press");
    Check(Run(press, game, false, now, 3000).presses == 0 && game.crouched, "nor does it stand the player when it comes up: the stick made it");
    Check(Run(press, game, true, now, 3000).presses == 0 && Run(press, game, false, now, 3000).presses == 0 && game.crouched,
          "however often the head ducks");
    game.Set(false);  // the stick stood the player
    Check(Run(press, game, true, now, 3000).presses == 1 && game.crouched, "then a head that goes down crouches it");
    Check(Run(press, game, false, now, 3000).presses == 1 && !game.crouched, "and that crouch the head stands up again");
}

void AGameThatMissesAPressGetsOneMore() {
    core::CrouchPress press;
    Game game;
    std::uint64_t now = 100000;
    game.missed = 1;
    auto seen = Run(press, game, true, now, 3000);
    Check(seen.presses == 2 && game.crouched, "a game that missed the first press is pressed once more");
    Check(game.presses == 2, "and not a third time");

    core::CrouchPress other;
    Game deaf;
    now = 100000;
    deaf.missed = 5;
    seen = Run(other, deaf, true, now, 6000);
    Check(seen.presses == 2 && !deaf.crouched, "a game that misses them all is pressed twice, and then left alone");
    seen = Run(other, deaf, true, now, 3000);
    Check(seen.presses == 0, "until the next edge");
    seen = Run(other, deaf, false, now, 100);
    Check(seen.presses == 0, "which finds the game as it wants it");
}

void TheSecondPressWaitsForTheGameToShow() {
    core::CrouchPress press;
    Game slow;
    std::uint64_t now = 100000;
    slow.delay = 700;  // and the reply 400 ms later
    const auto seen = Run(press, slow, true, now, 3000);
    Check(seen.presses == 1 && slow.crouched, "a game that takes most of a second to show a crouch is not pressed again");
}

void AGameThatDoesNotSayIsNotPressed() {
    core::CrouchPress press;
    Game game;
    std::uint64_t now = 100000;
    game.known = false;
    Check(Run(press, game, true, now, 3000).presses == 0, "a game that does not say whether it is crouched is not pressed");
    game.known = true;
    Check(Run(press, game, true, now, 3000).presses == 0 && !game.crouched, "and when it does, long after, the head's edge is gone");
    Check(Run(press, game, false, now, 3000).presses == 0 && !game.crouched, "and a head that comes up finds the player standing already");
    Game late;
    late.known = false;
    now = 100000;
    core::CrouchPress soon;
    Run(soon, late, true, now, 400);
    late.known = true;
    Check(Run(soon, late, true, now, 3000).presses == 1 && late.crouched, "one that says so within a second is");
}

void TwoPressesAreTwoPresses() {
    core::CrouchPress press;
    Game game;
    game.delay = 0;  // it shows at once
    std::uint64_t now = 100000;
    Run(press, game, false, now, 100);
    Run(press, game, true, now, 100);  // down, and up again before the first press is over
    Run(press, game, false, now, 1000);
    Check(game.presses == 2 && !game.crouched, "a head that goes down and up again quickly presses twice, with the button up between");
}

// The game's word trails it by about half a second, so a head that changes its mind sooner is pressed for at once.
void AHeadThatChangesItsMindBeforeTheGameSaysSo() {
    core::CrouchPress press;
    Game game;
    std::uint64_t now = 100000;
    Run(press, game, false, now, 1000);
    Run(press, game, true, now, 300);
    Check(Run(press, game, false, now, 3000).presses == 1 && !game.crouched && game.presses == 2,
          "down and up again within 300 ms crouches and stands the player");
    Run(press, game, true, now, 3000);
    Check(game.crouched, "down for long it crouches");
    Run(press, game, false, now, 300);
    Check(Run(press, game, true, now, 3000).presses == 1 && game.crouched && game.presses == 5,
          "and up and down again within 300 ms leaves it crouched");
}

// The stick presses the same button, and the game's word trails that press as well.
void AStickPressIsFollowedLikeTheHeads() {
    std::uint64_t now = 100000;
    const auto stick = [&](core::CrouchPress& press, Game& game, bool down) {  // one frame with the stick down, one up
        game.Feel(press.Follow(down, game.says(), now, true) || true, now);
        now += 10;
        game.Feel(press.Follow(down, game.says(), now), now);
        now += 10;
    };
    core::CrouchPress press;
    Game game;
    Run(press, game, false, now, 1000);
    stick(press, game, false);
    Check(Run(press, game, true, now, 300).presses == 0, "a head that ducks just after the stick crouched presses nothing");
    Check(Run(press, game, false, now, 3000).presses == 0 && game.crouched, "nor does it stand the stick's crouch when it comes up");

    core::CrouchPress other;
    Game stood;
    Run(other, stood, true, now, 3000);
    Check(stood.crouched, "the head crouches the player");
    stick(other, stood, true);
    Check(Run(other, stood, false, now, 3000).presses == 0 && !stood.crouched,
          "the stick stands it, and the head that comes up just after leaves it standing");
}

void TheStickCancelsAnOutstandingHeadRetry() {
    core::CrouchPress press;
    Game game;
    game.delay = game.lag = 0;
    std::uint64_t now = 100000;
    Check(Run(press, game, true, now, 250).presses == 1 && game.crouched, "the first head press crouches");
    const bool synthetic = press.Follow(true, game.says(), now, true);
    game.Feel(true, now++);
    const auto after = Run(press, game, true, now, 3000);
    Check(!synthetic && after.presses == 0 && !game.crouched, "a manual stand supersedes the pending head retry");
}

void TheGameSaysItsCrouch() {
    using core::Crouched;
    Check(Crouched(R"({"ok": true, "crouched": true})") == std::optional(true), "a crouched player");
    Check(Crouched(R"({"ok": true, "crouched": false})") == std::optional(false), "a standing one");
    Check(!Crouched(R"({"ok": true})") && !Crouched(R"({"ok": true, "crouched": maybe})"), "a reply that does not say");
    Check(!Crouched(R"({"ok": false, "stale": true, "crouched": true})") && !Crouched(R"({"ok": false, "expired": true})"),
          "a head that the game did not take says nothing");
    Check(!Crouched(""), "nor does silence");
}

}  // namespace

int main() {
    TheHeadHasSomeRoomBeforeItTurns();
    TheFitSetsHowDeepTheHeadGoes();
    TheHeadGoingDownCrouchesAndComingUpStands();
    OnlyAnEdgeOfTheHeadPresses();
    AGameThatMissesAPressGetsOneMore();
    TheSecondPressWaitsForTheGameToShow();
    AGameThatDoesNotSayIsNotPressed();
    TwoPressesAreTwoPresses();
    AHeadThatChangesItsMindBeforeTheGameSaysSo();
    AStickPressIsFollowedLikeTheHeads();
    TheStickCancelsAnOutstandingHeadRetry();
    TheGameSaysItsCrouch();
}
