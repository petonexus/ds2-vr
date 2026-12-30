// The triggers of the hands while the mod's panel is open, as the game's pad reads them: what the player pulls is not the game's, except
// where a piece is held by the trigger alone. And every input beside a shut one.
#include <string>

#include "core/hand_grab.h"
#include "panel_bench.h"
#include "xr/pad_sample.h"

namespace {

using namespace panel_test;

// B closes it, and the frame that closes it is the last that the loop runs.
void Close(Bench& bench) {
    bench.hands.input.right.secondary = true;
    for (int i = 0; i < 20 && bench.open; ++i) bench.Frame();
    bench.hands.input.right.secondary = false;
    Check(!bench.open, "B closes it");
}

// A trigger pulled when the panel opens, with the grip closed, is let go for the game while it is open and the player's again as soon as
// it is shut. The grips stay closed all along.
void Released() {
    Bench bench;
    auto& hands = bench.hands.input;
    hands.right.squeeze = hands.left.squeeze = 0.9f;
    hands.right.trigger = 0.8f;
    hands.left.trigger = 0.7f;
    const auto &left = bench.game.input.left, &right = bench.game.input.right;
    bool calm = true;
    int frames = 0;
    bench.each = [&] {
        if (!bench.open) return;
        calm &= right.trigger == 0 && left.trigger == 0 && right.squeeze == 0.9f && left.squeeze == 0.9f;
        ++frames;
    };
    bench.Frames(5);
    Check(right.trigger == 0.8f && left.trigger == 0.7f, "a shut panel leaves the triggers as they are");
    bench.OpenIt();
    bench.Frames(10);
    Close(bench);
    Check(frames > 10 && calm, "while it is open the game sees both triggers let go and both grips closed");
    Check(right.trigger == 0 && left.trigger == 0, "and in the frame that closes it");
    bench.Frame();
    Check(right.trigger == 0.8f && left.trigger == 0.7f && right.squeeze == 0.9f, "from the next the triggers are the player's, at once");
}

// A hand that holds its piece by the trigger alone keeps it through the panel, and after it until the player's trigger has come near.
void ByTrigger() {
    Bench bench;
    auto& hands = bench.hands.input;
    hands.right.trigger = 0.9f;  // the grip is open
    core::HandGrab grab;         // the right hand, as the game's own is told of it
    bool let_go = false;
    const auto& right = bench.game.input.right;
    bench.each = [&] {
        grab.Feel(bench.now, right.squeeze, right.trigger);
        let_go |= grab.LetsGo(bench.now, true);  // the piece is in the hand all along
    };
    bench.Frames(5);
    bench.OpenIt();
    hands.right.trigger = 0;  // the player's finger comes off while it is open
    bench.Frames(5);
    Check(right.trigger == 0.9f && !let_go, "the game has the trigger as it was while it is open, and the piece stays");
    Close(bench);
    bench.Frames(10);
    Check(right.trigger == 0.9f && !let_go, "and after it closes, though the player's finger is off");
    hands.right.trigger = 0.85f;
    bench.Frame();
    Check(right.trigger == 0.85f && !let_go, "until the player's trigger is near it, which is then the game's");
    hands.right.trigger = 0;
    bench.Frame();
    Check(right.trigger == 0 && let_go, "and the player's open hand puts the piece down");
}

// What HandGrab holds in the player's hand it holds in the game's, through the panel and after it, for each grip and trigger, whether the
// hand came to them from nothing or eased to them from a firm close.
void Keeping() {
    for (const float squeeze : {0.0f, 0.3f, 0.5f, 0.8f}) {
        for (const float trigger : {0.0f, 0.3f, 0.5f, 0.8f}) {
            for (const bool eased : {false, true}) {
                Bench bench;
                auto& hand = bench.hands.input.right;
                core::HandGrab game, player;
                bool game_lets = false, player_lets = false;
                bench.each = [&] {
                    game.Feel(bench.now, bench.game.input.right.squeeze, bench.game.input.right.trigger);
                    player.Feel(bench.now, hand.squeeze, hand.trigger);
                    game_lets |= game.LetsGo(bench.now, true);
                    player_lets |= player.LetsGo(bench.now, true);
                };
                if (eased) {
                    hand.squeeze = hand.trigger = 1;
                    bench.Frames(3);
                }
                hand.squeeze = squeeze;
                hand.trigger = trigger;
                bench.Frames(3);
                bench.OpenIt();
                bench.Frames(5);
                Close(bench);
                bench.Frames(10);
                const auto hand_is = "a hand at grip " + std::to_string(squeeze) + " and trigger " + std::to_string(trigger) +
                                     (eased ? ", eased to them," : ", come to them,");
                Check(game_lets == player_lets, hand_is + (player_lets ? " lets go of the piece in the game too" : " keeps the piece in the game too"));
            }
        }
    }
}

// Only the menu button is this class's while the panel is shut, also while the game opens its menu after a held one: the sticks,
// which are the D-pad beside the ear, and every other button reach the game in the frame they are pressed.
void Through() {
    Bench bench;
    Check(bench.Menu(1200), "a held press is the game's menu");
    const auto same = [&] {
        const auto &a = bench.hands.input, &b = bench.game.input;
        const auto hand = [](const auto& one, const auto& other) {
            return one.trigger == other.trigger && one.squeeze == other.squeeze && one.stick_x == other.stick_x && one.stick_y == other.stick_y &&
                   one.stick_click == other.stick_click && one.primary == other.primary && one.secondary == other.secondary;
        };
        return hand(a.left, b.left) && hand(a.right, b.right);
    };
    for (int i = 0; i < 400; ++i) {  // 4.4 s: past the opening, and past the press that is made again
        auto &left = bench.hands.input.left, &right = bench.hands.input.right;
        left.stick_x = i % 40 < 20 ? -1.f : 0.f;
        left.stick_y = i % 60 < 20 ? -1.f : 0.f;
        left.primary = i % 7 < 3, left.secondary = i % 11 < 3, right.primary = i % 13 < 3, right.secondary = i % 17 < 3;
        left.menu = i > 30 && i < 45;  // an early press of the menu button among them
        bench.Frame();
        Check(same(), "a shut panel changes no other input");
    }
}

void StickMenu() {
    for (const auto binding : {core::MenuButton::LeftStick, core::MenuButton::RightStick}) {
        const bool left = binding == core::MenuButton::LeftStick;
        for (const bool world : {true, false}) {
            Bench bench(false);
            Write(bench.folder / "fit.json", left ? R"({"menu_button":1})" : R"({"menu_button":2})");
            bench.Start();
            bench.world = world;
            auto& hand = bench.hands.input[left ? xr::Hand::Left : xr::Hand::Right];
            // The runtime may not offer Menu at all. R3 also works with the left controller asleep.
            bench.hands.input.left.menu_inactive = true;
            bench.hands.input.left.active = left;
            bool start = false;
            bench.each = [&] {
                const auto buttons = xr::PadKeysFromFrame(bench.game).buttons;
                Check(!(buttons & (core::kPadLeftStick | core::kPadRightStick)), "Menu never also presses a stick");
                start |= (buttons & core::kPadStart) != 0;
            };
            const auto press = [&](bool hold) {
                hand.stick_click = true;
                bench.Frames(hold ? 105 : 8);
                hand.stick_click = false;
                bench.Frames(4);
            };
            hand.stick_click = true;
            bench.Frames(5);
            hand.stick_click = false;
            hand.click_inactive = true;
            bench.Frames(15);
            hand.click_inactive = false;
            press(true);  // the device returned with the old click still down
            Check(!bench.open && !start, "losing a held click cannot turn it into a tap or a new hold");
            press(!world);
            Check(bench.open && !start, "tap on foot or hold in a game menu opens only the panel");
            press(false);
            Check(!bench.open && !start, "the same stick closes the panel without leaking an action");
            press(world);
            Check(!bench.open && start, "hold on foot or tap in a game menu gives the game Start");
        }
    }
}

// Another window of the headset takes the controllers, or one of them goes, with the menu button held: nobody let it go.
void CustomMenu() {
    Bench bench(false);
    Write(bench.folder / "fit.json", R"({"control_profile":0,"control_map":[5,1,2,4,3,0,6,7,8,9,10,11,12]})");
    bench.Start();
    bench.world = true;
    bench.hands.input.left.menu_inactive = true;  // the runtime keeps the dedicated Menu
    bool start = false;
    bench.each = [&] {
        const auto keys = xr::PadKeysFromFrame(bench.game);
        start |= (keys.buttons & core::kPadStart) != 0;
        Check(!(keys.buttons & core::kPadX), "opening the panel with X never interacts with the world");
    };
    const auto press = [&](int count) {
        bench.hands.input.left.primary = true;
        bench.Frames(count);
        bench.hands.input.left.primary = false;
        bench.Frames(6);
    };
    bench.Frames(5);
    press(8);
    Check(bench.open && !start, "custom X tap opens the panel without Start");
    press(8);
    Check(!bench.open && !start, "the same X tap closes the panel");
    press(110);
    Check(!bench.open && start, "custom X hold opens the game menu");
}

void Lost() {
    for (const bool focus : {true, false}) {
        Bench bench;
        auto& left = bench.hands.input.left;
        left.menu = true;
        bench.Frames(20);
        left.menu = false, bench.hands.focused = !focus, left.menu_inactive = !focus;
        bool any = false;
        for (int i = 0; i < 100; ++i) bench.Frame(), any |= bench.open || bench.game.input.left.menu;
        left.menu = true, bench.hands.focused = true, left.menu_inactive = false;
        for (int i = 0; i < 100; ++i) bench.Frame(), any |= bench.open || bench.game.input.left.menu;
        Check(!any, "a button that was lost while it was held presses nothing, nor when it comes back still held");
        left.menu = false;
        bench.Frames(5);
        bench.Menu(100);
        Check(bench.open, "and the next press is a press");
    }
}

void HeldStick() {
    Bench bench;
    auto& hand = bench.hands.input.left;
    const auto& game = bench.game.input.left;
    bench.OpenIt();
    hand.stick_x = .8f;
    Close(bench);
    Check(game.stick_inactive, "the closing frame cannot recenter the board");
    for (bool* unavailable : {&hand.stick_inactive, &hand.active, &bench.hands.focused}) {
        *unavailable = !*unavailable;
        hand.stick_x = 0;
        bench.Frame();
        *unavailable = !*unavailable;
        hand.stick_x = .8f;
        bench.Frame();
        Check(game.stick_inactive && game.stick_x == 0, "a lost stick cannot release the panel hold");
    }
    hand.stick_x = .1f;
    bench.Frame();
    Check(!game.stick_inactive && game.stick_x == .1f, "a real return to center hands the binding back");
}

void InterruptedClick() {
    Bench b;
    b.OpenIt();
    b.Point("setting.1.more");
    b.Pull(.8f);
    const auto held = b.hands;
    b.hands = {};
    b.Frames(3);
    b.hands = held;
    b.Pull(0);
    Check(b.Fit("turn_degrees") == 45, "a click interrupted by loss of focus is cancelled");
    b.Pull(.8f);
    b.hands.input.right.trigger_inactive = true;
    b.Pull(0);
    b.hands.input.right.trigger_inactive = false;
    b.Pull(.8f);
    b.Pull(0);
    Check(b.Fit("turn_degrees") == 45, "a returning trigger cannot resume an interrupted click");
    auto& hand = b.hands.input.right;
    hand.primary = true;
    b.Frames(3);
    hand.primary_inactive = true;
    hand.primary = false;
    b.Frame();
    hand.primary_inactive = false;
    hand.primary = true;
    b.Frames(3);
    hand.primary = false;
    b.Frames(3);
    Check(b.Fit("turn_degrees") == 45, "a single missing A sample cancels the click and waits for release");
    b.Click("setting.1.more");
    Check(b.Fit("turn_degrees") == 60, "a fresh click still changes the setting");
}

void InterruptedBindings() {
    Bench b;
    b.OpenIt();
    auto& hand = b.hands.input.right;
    const auto& out = b.game.input.right;
    hand.squeeze = .8f;
    b.Frames(3);
    Check(b.Ask("panel").Find("tab")->text == "run", "right grip changes one tab");
    hand.squeeze_inactive = true;
    hand.squeeze = 0;
    b.Frame();
    hand.squeeze_inactive = false;
    hand.squeeze = .8f;
    b.Frames(3);
    Check(b.Ask("panel").Find("tab")->text == "run", "a lost grip cannot change tabs twice");
    hand.stick_click = true;
    hand.trigger = .9f;
    b.Frames(3);
    Close(b);
    b.hands.focused = false;
    hand.squeeze = hand.trigger = 0;
    hand.stick_click = false;
    b.Frame();
    b.hands.focused = true;
    hand.active = false;
    b.Frame();
    hand.active = true;
    hand.primary = true;
    hand.squeeze = .8f;
    hand.stick_click = hand.secondary = true;
    hand.trigger = .9f;
    b.Frame();
    Check(!out.primary && out.trigger == 0, "a lost hand and lost focus cannot stand in for a real release");
    hand.squeeze_inactive = hand.click_inactive = hand.secondary_inactive = true;
    hand.trigger = hand.squeeze = 0;
    hand.stick_click = hand.secondary = hand.primary = false;
    b.Frame();
    hand.squeeze_inactive = hand.click_inactive = hand.secondary_inactive = false;
    hand.squeeze = .8f;
    hand.stick_click = hand.secondary = true;
    b.Frames(2);
    Check(out.squeeze == 0 && !out.stick_click && !out.secondary, "a missing binding cannot give a panel press to the game");
    hand.squeeze = hand.trigger = 0;
    hand.stick_click = hand.secondary = hand.primary = false;
    b.Frame();
    hand.squeeze = hand.trigger = .8f;
    hand.stick_click = hand.secondary = hand.primary = true;
    b.Frame();
    Check(out.squeeze == .8f && out.trigger == .8f && out.stick_click && out.primary && out.secondary,
          "each control works again after its real release");
}

}  // namespace

int main() {
    InterruptedClick();
    InterruptedBindings();
    Released();
    ByTrigger();
    Keeping();
    Through();
    StickMenu();
    HeldStick();
    CustomMenu();
    Lost();
    std::puts("panel_trigger: all passed");
}
