// The board jumps as he bends his knees and throws both arms up, and its turbo is on while he crouches. Nothing else that he rides
// does either.
#include "body_fixture.h"
#include "core/ideas.h"

namespace {

struct Rig {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    unsigned time = 1000;
    float head = 1.7f, height = -.74f;  // of the eyes in the room, and of both hands from them
    int pressed = 0, clicks = 0;
    core::BoostWord turbo;
    std::optional<core::BoardPiece> piece;
    bool clicked = false;

    explicit Rig(const char* ride) {
        game.first_person = true;
        game.vehicle = true;
        game.firearm = ride;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        std::string why;
        Check(feed.Begin(time, 60000, why, true), "begin while riding");
        feed.OnMenu(core::MenuStick::Analog);
        To(1.7f, -.74f, 300);
    }
    void To(float to_head, float to_height, unsigned ms) {
        const float from = head, low = height;
        for (unsigned t = 10; t <= ms; t += 10) {
            head = from + (to_head - from) * static_cast<float>(t) / static_cast<float>(ms);
            height = low + (to_height - low) * static_cast<float>(t) / static_cast<float>(ms);
            game.requests.clear();
            hands.pose.left.grip = {true, true, {{}, {-.3f, head + height, -.2f}}};
            hands.pose.right.grip = {true, true, {{}, {.3f, head + height, -.2f}}};
            auto frame = Frame(time);
            for (auto& view : frame.views) view.pose.position.y = head;
            feed.SetBoardTurbo(turbo);
            feed.SetBoardPiece(piece);
            feed.Send(frame, hands);
            pressed += (Buttons(game) & core::kPadA) != 0;
            const bool click = (Buttons(game) & core::kPadLeftStick) != 0;
            if (click && !clicked) ++clicks, turbo.on = !turbo.on;
            clicked = click;
            time += 10;
        }
    }
    int Jump(bool drives = true) {
        hands.input.right.trigger = drives ? 1.f : 0.f;
        To(1.58f, -.76f, 300);
        To(1.7f, .02f, 400);
        To(1.7f, -.74f, 500);
        return pressed;
    }
};

void PickOnTheWay() {
    for (const bool moving : {false, true}) {
        const std::size_t side = moving ? 1 : 0;
        Rig board(R"(, "board": true)");
        board.hands.input.right.trigger = moving ? .25f : 0.f;
        board.piece = core::BoardPiece{7, 9, {10, 0, 2}, side};
        board.To(1.7f, -.6f, 70);
        const auto pedals = Triggers(board.game);
        auto& hand = moving ? board.hands.input.right : board.hands.input.left;
        hand.squeeze = 1.f;
        board.To(1.7f, -.6f, 20);
        Check(Buttons(board.game) == core::kPadY, "one low squeeze by an offered piece taps pickup, parked or rolling");
        Check(Triggers(board.game) == pedals && (pedals.second > 0) == moving, "pickup leaves the physical pedal unchanged");
        board.To(1.7f, -.6f, 200);
        Check(!Buttons(board.game), "the tap ends without opening the hand");
        ++board.piece->ticket;
        board.To(1.7f, -.6f, 40);
        Check(!Buttons(board.game), "no second pickup on riding past a row of cases");
    }

    Rig plain(R"(, "board": true)");
    plain.feed.SetRidePiece(true);
    plain.To(1.7f, -.6f, 80);
    plain.hands.input.right.squeeze = 1.f;
    plain.To(1.7f, -.6f, 30);
    Check(!Buttons(plain.game), "the half-second tutorial hint has no authority to take cargo");
    plain.hands.input.right.primary = true;
    plain.To(1.7f, -.6f, 30);
    Check(Buttons(plain.game) == core::kPadY, "the ordinary pickup button still works without a gesture");

    for (int stop = 0; stop < 13; ++stop) {
        Rig board(R"(, "board": true)");
        board.piece = core::BoardPiece{7, 9, {10, 0, 2}, 1};
        board.To(1.7f, -.6f, 70);
        switch (stop) {
        case 0: board.piece.reset(); break;
        case 1: board.feed.Hold(true); break;
        case 2: board.hands.focused = false; break;
        case 3: board.hands.input.right.squeeze_inactive = true; break;
        case 4: board.game.silent = true; break;
        case 5: board.game.firearm = R"(, "board": false, "motorcycle": true)"; break;
        case 6: board.game.vehicle = false; board.game.firearm = ""; break;
        case 7: board.feed.OnMenu(core::MenuStick::Other); break;
        case 8: core::Ideas::Turn(core::Idea::Beside, false); break;
        case 9: ++board.piece->visit; break;
        case 10: board.hands.input.left.menu = true; break;
        case 11: board.game.armed = true; break;
        case 12: board.hands.input.right.lost_pressure = 1.f; break;
        }
        board.hands.input.right.squeeze = 1.f;
        board.To(1.7f, -.6f, 20);
        Check(!(Buttons(board.game) & core::kPadY), "no delayed pickup after interruption " + std::to_string(stop));
        core::Ideas::Turn(core::Idea::Beside, true);
    }
    Rig passing(R"(, "board": true)");
    passing.piece = core::BoardPiece{7, 9, {10, 0, 2}, 1};
    passing.To(1.7f, -.6f, 50);
    passing.hands.input.left.squeeze = 1.f;
    passing.To(1.7f, -.6f, 30);
    Check(!Buttons(passing.game), "the opposite hand cannot take it");
    passing.hands.input.left.squeeze = 0.f;
    passing.hands.input.right.squeeze = 1.f;
    passing.To(1.7f, -.6f, 20);
    Check(Buttons(passing.game) == core::kPadY, "the matching hand can still reach");
    passing.piece.reset();
    passing.To(1.7f, -.6f, 10);
    Check(!Buttons(passing.game), "the pickup ends when the game withdraws the piece");

    Rig repeated(R"(, "board": true)");
    repeated.piece = core::BoardPiece{7, 9, {10, 0, 2}, 1};
    repeated.To(1.7f, -.6f, 50);
    repeated.time -= 10;
    repeated.game.silent = true;
    repeated.hands.input.right.squeeze = 1.f;
    repeated.To(1.7f, -.6f, 10);
    Check(!Buttons(repeated.game), "a rejected duplicate cannot press");
    repeated.game.silent = false;
    repeated.To(1.7f, -.6f, 10);
    Check(Buttons(repeated.game) == core::kPadY, "the next fresh sample can still see the squeeze on this piece");
}

}  // namespace

int main() {
    PickOnTheWay();
    Rig board(R"(, "board": true)");
    const int frames = board.Jump();
    Check(frames >= 10 && frames <= 20, "the board jumps, by a short press");
    Check(board.feed.TakeDeeds().did & core::LessonBit(core::Taken::Board, "BoardJump"), "and the tutorial hears of it");
    const int parked = Rig(R"(, "board": true)").Jump(false);
    Check(parked >= 10 && parked <= 20, "also with the trigger let go: until R40 the empty pad had gone out before the jump was known");
    core::Ideas::Turn(core::Idea::BoardJump, false);
    Check(!Rig(R"(, "board": true)").Jump(), "its number turns it off");
    core::Ideas::Turn(core::Idea::BoardJump, true);
    Check(!Rig(R"(, "board": false, "motorcycle": true)").Jump(), "the motorcycle does not");
    Check(!Rig("").Jump(), "nor a ride that the game does not name");
    Rig paused(R"(, "board": true)");
    paused.feed.OnMenu(core::MenuStick::Other);
    Check(!paused.Jump(), "nor a menu");

    Rig turbo(R"(, "board": true)");
    turbo.hands.input.right.trigger = 1;
    turbo.To(1.35f, -.6f, 400);
    turbo.To(1.35f, -.6f, 2000);
    Check(turbo.turbo.on && turbo.clicks == 1, "a crouch on the board is the turbo, by one press of the left stick");
    turbo.To(1.7f, -.74f, 600);
    Check(!turbo.turbo.on && turbo.clicks == 2, "and standing up ends it");
    turbo.To(1.35f, -.6f, 900);
    turbo.hands.input.left.stick_click = true;
    turbo.To(1.35f, -.6f, 100);
    turbo.hands.input.left.stick_click = false;
    turbo.To(1.35f, -.6f, 400);
    Check(!turbo.turbo.on && turbo.clicks == 4, "his own click in the crouch takes it off");
    turbo.game.silent = true;
    turbo.To(1.35f, -.6f, 20);
    turbo.game.silent = false;
    turbo.To(1.35f, -.6f, 1000);
    Check(!turbo.turbo.on && turbo.clicks == 4, "and a reply that says nothing of the ride does not bring it back");
    // He takes the turbo off by a click, and lets go of the trigger. While the board rolls he stands up and crouches again, with no stick and
    // no trigger, so the empty pad waits for nobody else.
    Rig rolls(R"(, "board": true)");
    rolls.hands.input.right.trigger = 1;
    rolls.To(1.35f, -.6f, 900);
    rolls.hands.input.left.stick_click = true;
    rolls.To(1.35f, -.6f, 100);
    rolls.hands.input.left.stick_click = false;
    rolls.To(1.35f, -.6f, 300);
    rolls.hands.input.right.trigger = 0;
    Check(!rolls.turbo.on && rolls.clicks == 2, "off by his own click");
    rolls.To(1.7f, -.74f, 700);
    rolls.To(1.35f, -.6f, 700);
    rolls.hands.input.right.trigger = 1;
    rolls.To(1.35f, -.6f, 900);
    Check(rolls.turbo.on && rolls.clicks == 3, "a crouch that he began while rolling is one of its own");
    Rig other(R"(, "board": false, "motorcycle": true)");
    other.hands.input.right.trigger = 1;
    other.To(1.35f, -.6f, 1000);
    Check(!other.clicks, "a crouch on the motorcycle is nothing");
    std::puts("body board: ok");
}
