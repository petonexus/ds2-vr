#include "body_fixture.h"

#include "core/body_request.h"

namespace {

struct Ride {
    Game game;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands{};
    std::uint64_t tick = 200;

    Ride() {
        hands.focused = true;
        hands.input.left.active = hands.input.right.active = true;
        hands.pose.left.grip = {true, true, {{}, {-.2f, 1.3f, -.4f}}};
        hands.pose.right.grip = {true, true, {{}, {.2f, 1.3f, -.4f}}};
        std::string why;
        Check(feed.Begin(tick, 60000, why), "begin the session");
        Step(false);
        Step(false);
    }

    int Step(bool zipline, std::uint64_t ms = 16) {
        tick += ms;
        game.firearm = zipline ? R"(, "zipline": true)" : "";
        game.requests.clear();
        feed.Send(Frame(tick), hands);
        return Buttons(game);
    }
    bool Neutral() const {
        return Sent(game, "pad xr") == "pad xr sample 5 " + std::to_string(tick) + " 0 0 0 0";
    }
};

void Decide() {
    Ride r;
    r.Step(true);
    r.hands.input.right.primary = true;
    Check(r.Step(true) == core::kPadA, "native A must confirm the selected zipline destination instead of picking up cargo");
    Check(!r.Step(false), "dismount consumes the held confirmation");
    Check(!r.Step(false), "confirmation cannot become Y on foot until released");
    r.hands.input.right.primary = false;
    r.Step(false);
    r.hands.input.right.primary = true;
    Check(r.Step(false) == core::kPadY, "ordinary pickup resumes after a new on-foot A");
    Check(!r.Step(true), "a press predating the arrival cannot confirm a destination");
    Check(!r.Step(true), "boarding keeps the old A latched");
    r.hands.input.right.primary = false;
    r.Step(true);
    r.hands.input.right.secondary = true;
    Check(r.Step(true) == core::kPadB, "native cancel remains B");
    r.hands.input.right.secondary = false;
    r.hands.input.left.primary = true;
    Check(r.Step(true) == core::kPadX, "the action button remains X");
}

void Straps() {
    Ride r;
    r.hands.input.left.squeeze = r.hands.input.right.squeeze = 1;
    r.Step(true);
    Check(r.Neutral(), "no backpack straps on the first frame of the zipline");
    r.Step(true);
    Check(r.Neutral(), "no artificial triggers during a ride");
    r.Step(false);
    Check(r.Neutral(), "dismount must not pass the held grips into balance");
    r.Step(false);
    Check(r.Neutral(), "return to the world needs a tracked opening");
    r.hands.input.left.squeeze = r.hands.input.right.squeeze = 0;
    r.Step(false);
    r.hands.input.left.squeeze = r.hands.input.right.squeeze = 1;
    r.Step(false);
    Check(Sent(r.game, "pad xr").ends_with(" 0 255 255"), "a fresh double grip holds both straps again");
}

void Recall() {
    Ride r;
    r.hands.input.left.secondary = true;
    r.Step(false);
    r.hands.input.left.secondary = false;
    Check(!r.Step(true), "a queued on-foot draw cannot cross zipline entry");
    r.Step(true);
    r.hands.input.left.secondary = true;
    Check(r.Step(true) == core::kPadY, "native Y never becomes a queued weapon change on a zipline");
    r.hands.input.left.secondary = false;
    Check(!r.Step(true), "releasing native Y sends no D-pad pulse");
    r.hands.input.right.stick_y = -1;
    Check(!r.Step(true), "a downward stick cannot crouch on the line");
    r.hands.input.right.stick_y = 0;
    r.Step(true);
    r.game.silent = true;
    r.hands.input.right.primary = true;
    Check(!r.Step(true), "a missing action report does not authorize an unconfirmed choice");
    r.game.silent = false;
    Check(!r.Step(true), "a held key after action loss cannot approve a new selection");
}

void LostGrip() {
    Ride r;
    r.hands.input.left.squeeze = r.hands.input.right.squeeze = 1;
    r.hands.pose.left.grip.tracked = r.hands.pose.right.grip.tracked = false;
    r.Step(true);
    r.hands.pose.left.grip.tracked = r.hands.pose.right.grip.tracked = true;
    r.Step(false);
    r.Step(false);
    Check(r.Neutral(), "tracking recovered on dismount cannot silently claim both straps");
    r.hands.input.left.squeeze = r.hands.input.right.squeeze = 0;
    r.Step(false);
    r.Step(true);
    r.hands.input.right.stick_y = -1;
    r.Step(true);
    r.Step(false);
    Check(!r.Step(false), "the ride cannot hand a held crouch gesture to the player after exit");
    r.hands.input.right.stick_y = 0;
    r.Step(false);
    r.hands.input.right.stick_y = -1;
    Check(r.Step(false) == core::kPadRightShoulder, "a deliberate crouch after centre works");
}

void LostThumb() {
    for (bool lost : {false, true}) {
        Ride edge;
        auto& thumb = edge.hands.input.right;
        edge.Step(true);
        thumb.stick_inactive = lost;
        thumb.stick_y = lost ? 0.f : -1.f;
        edge.Step(true);
        thumb.stick_inactive = false;
        thumb.stick_x = .9f;
        thumb.stick_y = -.2f;
        edge.Step(false);
        thumb.stick_x = 0;
        thumb.stick_y = -1;
        Check(!edge.Step(false), "a lateral sweep on arrival is not a return to centre");
        thumb.stick_y = 0;
        edge.Step(false);
        thumb.stick_y = -1;
        Check(edge.Step(false) == core::kPadRightShoulder, "centring restores the crouch gesture");
    }
    Ride r;
    r.Step(true);
    r.hands.input.right.stick_inactive = true;  // the stick's binding goes away during the ride
    r.Step(true);
    r.Step(false);
    r.hands.input.right.stick_inactive = false;
    r.hands.input.right.stick_y = -1;
    Check(!r.Step(false), "a stick unseen at the end of the ride cannot crouch before it is centred");
    r.hands.input.right.stick_y = 0;
    r.Step(false);
    r.hands.input.right.stick_y = -1;
    Check(r.Step(false) == core::kPadRightShoulder, "it crouches again after the centre");
}

void Menu() {
    Ride r;
    r.Step(true);
    r.hands.input.right.primary = true;
    r.game.ended = "head";
    Check(r.Step(true) == core::kPadA, "the last action of a tracked zipline remains the native A");
    Check(!r.Step(false), "a held destination choice cannot also confirm a game menu");
    r.hands.input.right.primary = false;
    r.Step(false);
    r.hands.input.right.primary = true;
    Check(r.Step(false) == core::kPadA, "the next deliberate menu confirmation still works");
}

void CancelIntoMenu() {
    Ride r;
    r.Step(true);
    auto& left = r.hands.input.left;
    auto& right = r.hands.input.right;
    left.squeeze = right.squeeze = 1;
    right.secondary = true;
    r.game.ended = "head";
    Check(r.Step(true) == core::kPadB, "cancel the ride while holding both grips");
    r.feed.OnMenu(core::MenuStick::Other);
    Check(!r.Step(false), "the same cancel cannot close the next page or turn its tabs");
    right.secondary = false;
    left.squeeze = 0;
    Check(!r.Step(false), "releasing one grip leaves the other suppressed");
    left.squeeze = 1;
    Check(r.Step(false) == core::kPadLeftShoulder, "only the reopened hand can change tabs");
    left.squeeze = right.squeeze = 0;
    Check(!r.Step(false), "opening both hands releases the tab");
    right.secondary = true;
    Check(r.Step(false) == core::kPadB, "a fresh cancel closes the page");
}

}  // namespace

int main() {
    Decide();
    Straps();
    Recall();
    LostGrip();
    LostThumb();
    Menu();
    CancelIntoMenu();
    constexpr auto line = R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "zipline": true, "bare": true})";
    Check(!core::StrapsClear(line) && !core::BareHands(line), "a zipline reserves both hands even against conflicting reports");
}
