// The board's turbo by his knees, against a stand-in for how the game takes the button (0x1F4F13D), in both ways of its option.
#include "core/board_boost.h"

#include <cstdio>
#include <cstdlib>

namespace {

using namespace core;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "board boost: %s\n", why);
    std::exit(1);
}

struct Board {
    BoardBoost knees;
    BoostWord game;
    std::uint64_t now = 1000;
    float height = 0;  // of the head over where it stands
    bool trigger = true, click = false, rides = true, his = true, silent = false, empty = false, was = false;
    int presses = 0;

    explicit Board(bool toggles = true) { game.toggles = toggles; }
    void For(unsigned ms) {
        for (const auto end = now + ms; now < end;) {
            now += 11;
            const bool button = knees.Follow(now, height, trigger, click, silent ? std::nullopt : std::optional(game), rides, his) || click;
            const bool edge = game.toggles ? button && !was : button != was;
            presses += button && !was;
            was = button;
            if (edge && !empty) game.on = !game.on;
            if (!trigger) game.on = false;  // the game's own end of it
        }
    }
    void Click() {
        click = true;
        For(120);
        click = false;
        For(20);
    }
};

// The game's word misses a frame, or a few (R40-REVISAO.md, R03).
void Gaps() {
    const auto miss = [](Board& board, unsigned ms = 11) {
        board.silent = true;
        board.For(ms);
        board.silent = false;
    };
    for (const bool toggles : {true, false}) {
        Board stands(toggles);
        stands.height = -.35f;
        stands.For(1000);
        const int presses = stands.presses;
        miss(stands);
        stands.For(1000);
        Check(stands.game.on && stands.presses == presses, "a frame without the game's word changes nothing");
        stands.height = 0;
        miss(stands);
        stands.For(100);
        Check(!stands.game.on, "he who stands up in that frame ends it all the same");
        stands.For(500);
        stands.height = -.35f;
        miss(stands);
        stands.For(100);
        Check(stands.game.on, "and he who crouches in it has it");
    }
    Board off;
    off.height = -.35f;
    off.For(1500);
    off.Click();
    off.For(400);
    miss(off);
    off.For(2000);
    Check(!off.game.on, "what his click took off stays off");
    off.his = false;  // the panel, and back
    off.For(300);
    off.his = true;
    off.For(1000);
    Check(!off.game.on, "after a panel too");

    Board spent;
    spent.empty = true;
    spent.height = -.35f;
    for (int i = 0; i < 10; ++i) {
        spent.For(600);
        miss(spent);
    }
    Check(spent.presses == static_cast<int>(BoardBoost::kTries), "the tries are for the crouch, however often the word misses");

    for (const unsigned gap : {11u, 44u, 200u}) {
        Board tap;
        tap.For(300);
        tap.height = -.35f;
        tap.For(33);
        Check(tap.was && tap.presses == 1, "the press has begun");
        miss(tap, gap);
        tap.For(1000);
        Check(tap.game.on && tap.presses == 1, "a gap in the middle of a press makes no second one");
    }
    Board gone;
    gone.height = -.35f;
    gone.For(1000);
    gone.Click();
    gone.rides = false;
    gone.For(500);
    gone.rides = true;
    gone.For(500);
    Check(gone.game.on, "another ride begins anew");
}

}  // namespace

int main() {
    for (const bool toggles : {true, false}) {
        Board board(toggles);
        board.For(1000);
        Check(!board.presses && !board.game.on, "he stands and drives");
        for (const float bend : {-.10f, -.18f}) {
            board.height = bend;
            board.For(300);
            Check(!board.presses, "knees that only give are no crouch");
        }
        board.height = -.35f;
        board.For(60);
        Check(board.game.on, "a crouch turns it on at once");
        board.For(4000);
        Check(board.game.on && board.presses == 1, "and it stays, by one press");
        board.height = -.15f;  // up again a little, not to where the line lets go
        board.For(500);
        Check(board.game.on, "it does not flicker at the line");
        board.height = 0;
        board.For(60);
        Check(!board.game.on, "standing up ends it at once");
        board.For(2000);
        Check(!board.game.on, "and it stays off");

        board.trigger = false;
        board.height = -.35f;
        const int before = board.presses;
        board.For(1000);
        Check(board.presses == before, "without the trigger a crouch asks for nothing");
        board.trigger = true;
        board.For(60);
        Check(board.game.on, "it comes as he drives");
        board.height = 0;
        board.For(600);
        for (bool Board::*part : {&Board::his, &Board::rides}) {
            board.*part = false;
            board.height = -.35f;
            board.For(1000);
            Check(!board.game.on && !board.was, "a menu, the panel or another ride presses nothing");
            board.height = 0;
            board.*part = true;
            board.For(600);
        }
    }

    Board his;
    his.Click();
    Check(his.game.on, "his click standing");
    his.For(3000);
    Check(his.game.on && his.presses == 1, "is his alone");
    his.height = -.35f;
    his.For(1000);
    Check(his.game.on && his.presses == 1, "a crouch finds it on and presses nothing");
    his.height = 0;
    his.For(500);
    Check(!his.game.on, "and standing up ends it");
    his.Click();
    his.For(1000);
    Check(his.game.on, "one that he begins after that stays");

    Board off;
    off.height = -.35f;
    off.For(1000);
    off.Click();
    off.For(2000);
    Check(!off.game.on, "his click in the crouch takes it off, and it is not turned on again");
    off.height = 0;
    off.For(500);
    off.height = -.35f;
    off.For(500);
    Check(off.game.on, "before the next crouch");

    Board spent;
    spent.empty = true;
    spent.height = -.35f;
    spent.For(5000);
    Check(spent.presses == static_cast<int>(BoardBoost::kTries), "a game that refuses is asked a few times, not for ever");

    Board quiet;
    quiet.silent = true;
    quiet.height = -.35f;
    quiet.For(1000);
    Check(!quiet.presses, "nothing without the game's word");
    Gaps();
    std::puts("board boost: ok");
}
