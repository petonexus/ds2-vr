// The mod's panel as the session plays it, with no GPU: the menu button, the right hand and the grips act on the layout, and what
// the game is to see of the controllers, what the hand feels and what is kept in the mod's folder are read back.
#include "ds2/panel.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "core/hand_grab.h"
#include "core/json_read.h"
#include "ds2/eyes.h"
#include "ds2/player_fit.h"
#include "ds2/qpc.h"
#include "ds2/room_view.h"
#include "panel_bench.h"

namespace {

using namespace panel_test;
using core::FitKey;

void Shut() {
    Bench bench;
    bench.hands.input.right.trigger = 0.9f;
    bench.hands.input.right.stick_x = 0.5f;
    bench.hands.input.left.primary = true;
    bench.Frames(5);
    Check(!bench.open && bench.game.input.right.trigger == 0.9f && bench.game.input.right.stick_x == 0.5f && bench.game.input.left.primary,
          "a shut panel leaves the controls as they are");
    Check(bench.Ask("panel").Find("open")->yes == false && bench.Ask("panel").Find("frames")->number == 0, "and has drawn nothing");

    // A held press is the game's menu, at its second and not as it begins.
    Bench press;
    bool during = false;
    press.hands.input.left.menu = true;
    for (int i = 0; i < 85; ++i) {
        press.Frame();
        during |= press.game.input.left.menu;
    }
    Check(!during && press.Menu(300) && !press.open, "a held press reaches the game at its second, and opens no panel");
    // So does a finger on the watch, at once.
    Bench finger;
    finger.touched = true;
    finger.Frame();
    finger.touched = false;
    const bool at_once = finger.game.input.left.menu;
    finger.Frames(40);
    Check(at_once && !finger.game.input.left.menu && !finger.open, "a finger on the watch is one press of the game's menu");
}

void Opening() {
    Bench bench;
    bool seen = bench.Menu(100);
    Check(bench.open, "a short press opens it");
    for (int i = 0; i < 300; ++i) {
        bench.Frame();
        seen |= bench.game.input.left.menu;
    }
    Check(bench.open && !seen, "and the game never sees it");
    // On the game's own screens a short press closes them, so there a held one opens it.
    Bench screen;
    screen.world = false;
    Check(screen.Menu(130) && !screen.open, "in a menu a short press is the game's");
    Bench held;
    held.world = false;
    Check(!held.Menu(1200) && held.open, "and a held one opens it");

    const auto plane = bench.panel->plane(), wanted = core::PanelBefore(Eyes(), 1.25f, 10.0f, 1.25f, 0.78125f);
    Check(plane.width == 1.25f && plane.height == 0.78125f && core::Length(plane.pose.position - wanted.pose.position) < 1e-4f &&
              core::Length(core::Rotate(plane.pose.orientation, {0, 0, 1}) - core::Rotate(wanted.pose.orientation, {0, 0, 1})) < 1e-4f,
          "it stands a metre before the head, ten degrees below the eyes, a metre wide");
    const auto reply = bench.Ask("panel");
    Check(reply.Find("open")->yes && reply.Find("tab")->text == "settings", "it opens on the settings");

    // With no head to stand before, it does not open, and neither press is eaten: a held one is the game's at its second, for
    // as long as a tap, and nothing else, so the player still reaches the game's menu.
    Bench lost;
    lost.eyes.reset();
    lost.hands.input.left.menu = true;
    const auto pressed = lost.now;
    std::uint64_t first = 0;
    int down = 0;
    bool opened = false;
    for (int i = 0; i < 150; ++i) {  // 1.65 s: the hold lasts 1.3 s, and the game's press is made again only at 2.8
        if (i == 120) lost.hands.input.left.menu = false;
        lost.Frame();
        opened |= lost.open;
        if (!lost.game.input.left.menu) continue;
        if (!first) first = lost.now - pressed;
        ++down;
    }
    Check(!opened, "with no head to stand before, it does not open");
    Check(first >= 1000 && first < 1060 && down * 11 >= 240 && down * 11 <= 270,
          "but the game gets the menu button down at the second, for " + std::to_string(down * 11) + " ms from " + std::to_string(first));
    lost.Frames(160);  // the game had its time to open the menu, and its second press
    Check(lost.Menu(100) && !lost.open, "and so is a short one");
    Bench dropped;
    dropped.OpenIt();
    dropped.eyes.reset();
    Check(!dropped.Menu(1200) && !dropped.open, "a panel that is open is closed by a hold though the head is lost, and the game sees nothing of it");
}

void Neutral() {
    Bench bench;
    bench.OpenIt();
    auto& hands = bench.hands;
    hands.input.left = {true, 0.8f, 0.9f, 0.7f, -0.6f, true, true, true, false, true};
    hands.input.right = {true, 0.5f, 0.9f, -0.5f, 0.6f, true, true, false, false, true};  // not B: that closes it
    hands.pose.left.grip.pose.position = {0.1f, 1.1f, 1.5f};
    hands.pose.right.aim.pose.position = {0.4f, 1.3f, 1.6f};
    bench.Frames(3);
    for (const auto* hand : {&bench.game.input.left, &bench.game.input.right}) {
        Check(hand->active && hand->trigger == 0 && hand->squeeze == 0 && hand->stick_x == 0 && hand->stick_y == 0 && !hand->stick_click &&
                  !hand->primary && !hand->secondary && !hand->menu && !hand->thumb_touch,
              "while it is open the game sees both hands with nothing pressed or pushed, still there, and their fingers as they were (open here)");
    }
    Check(bench.game.pose.left.grip.pose.position.x == 0.1f && bench.game.pose.right.aim.pose.position.y == 1.3f &&
              bench.game.pose.left.grip.tracked && bench.game.focused,
          "and the poses of the hands as they are");
}

// A hand that is closed on a piece of cargo when the panel opens stays closed for the game for as long as it is open, and after it
// until the player's own hand has come back near it: the game lets go of a piece when it reads its hand open, and the trigger and
// the grip are the panel's now.
void Holding() {
    Bench bench;
    auto& hands = bench.hands.input;
    hands.right.squeeze = 0.95f;
    hands.right.trigger = 0.5f;
    hands.right.thumb_touch = true;
    hands.left.squeeze = 0.8f;
    core::HandGrab grab;  // the right hand, as the game's own is told of it
    bool let_go = false, watching = false, kept = true;
    int frames = 0;
    bench.each = [&] {
        const auto &left = bench.game.input.left, &right = bench.game.input.right;
        grab.Feel(bench.now, right.squeeze, right.trigger);
        let_go |= grab.LetsGo(bench.now, true);  // the piece is in the hand all along
        if (!watching) return;
        kept &= right.squeeze == 0.95f && right.trigger == 0 && right.thumb_touch && left.squeeze == 0.8f && left.trigger == 0 && !left.thumb_touch;
        ++frames;
    };
    bench.Frames(5);
    bench.OpenIt();
    watching = true;
    bench.Click("setting.1.more");
    Check(bench.Fit("turn_degrees") == 60, "the real trigger still clicks");
    hands.right.squeeze = 0;
    bench.Frames(3);
    hands.right.squeeze = 0.8f;
    bench.Frames(3);
    Check(bench.Ask("panel").Find("tab")->text == "run", "and the real grip still changes the tab");
    hands.right.squeeze = hands.left.squeeze = 0;
    hands.right.thumb_touch = false;
    hands.right.secondary = true;
    for (int i = 0; i < 20 && bench.open; ++i) bench.Frame();  // B closes it: the last frame is the panel's too
    Check(!bench.open, "B closes it");
    Check(frames > 10 && kept, "the game saw the hand closed in every frame that the panel was open, and the one that closed it");
    bench.Frames(10);
    Check(kept && !let_go, "and in the frames after it, though the player's hand is open: the piece is not put down");

    // Each finger comes back on its own, and each hand: from the first frame that the player's is within 0.15 of the game's.
    watching = false;
    const auto &left = bench.game.input.left, &right = bench.game.input.right;
    hands.right.squeeze = 0.7f;
    bench.Frame();
    Check(right.squeeze == 0.95f, "a grip that is not yet within 0.15 of what the game has is not the game's");
    hands.right.squeeze = 0.9f;
    hands.right.trigger = 0.45f;
    bench.Frame();
    Check(right.squeeze == 0.9f && right.trigger == 0.45f && right.thumb_touch && left.squeeze == 0.8f,
          "once the grip is near what the game has, it is the player's, with the trigger that the game never kept, and not yet the thumb nor the other hand");
    hands.right.thumb_touch = true;
    bench.Frame();
    Check(right.thumb_touch, "the thumb when it is the same");
    hands.right.squeeze = 0.2f;
    hands.right.thumb_touch = false;
    bench.Frame();
    Check(right.squeeze == 0.2f && !right.thumb_touch && left.squeeze == 0.8f, "from then on the game has the hand as the player has it");
    Check(let_go, "so that the player's open hand puts the piece down");
    hands.left.squeeze = 0.7f;
    bench.Frame();
    Check(left.squeeze == 0.7f, "the left hand comes back by itself");
    hands.left.squeeze = 0;
    bench.Frame();
    Check(left.squeeze == 0 && right.squeeze == 0.2f, "and is the player's after that");
}

// A panel that opens again before the player's hand has come back to what the game has keeps that hand where the game has it.
void Reopening() {
    Bench bench;
    auto& hands = bench.hands.input;
    hands.right.squeeze = 0.95f;
    core::HandGrab grab;
    bool let_go = false;
    bench.each = [&] {
        grab.Feel(bench.now, bench.game.input.right.squeeze, bench.game.input.right.trigger);
        let_go |= grab.LetsGo(bench.now, true);
    };
    bench.Frames(5);
    bench.OpenIt();
    hands.right.squeeze = 0;
    hands.right.secondary = true;
    bench.Frames(5);
    hands.right.secondary = false;
    Check(!bench.open, "B closes it");
    bench.Frames(5);
    bench.OpenIt();
    Check(bench.game.input.right.squeeze == 0.95f, "it opens again with the hand still open for the player and closed for the game");
    Check(!bench.Menu(80) && !bench.open, "and is closed again");
    bench.Frames(5);
    Check(bench.game.input.right.squeeze == 0.95f && !let_go, "none of it put the piece down");
    hands.right.squeeze = 0.9f;
    bench.Frame();
    Check(bench.game.input.right.squeeze == 0.9f && !let_go, "the hand comes back to the player when it is near");
    hands.right.squeeze = 0;
    bench.Frame();
    Check(let_go, "and then opens");
}

// What the player's hand is doing when the panel closes is no news to the game: a grip squeezed for a tab is no fresh squeeze, which
// would take a free piece or press a shoulder button, and a stick that leans is no push, which would turn or crouch. Each control
// is the game's again only after it has come back to what the game was given, or been at rest.
void Handback() {
    Bench grips;
    core::HandGrab grab;  // the right hand, as the game's own is told of it
    bool reached = false;
    grips.each = [&] {
        grab.Feel(grips.now, grips.game.input.right.squeeze, grips.game.input.right.trigger);
        reached |= grab.Reaching(grips.now);
    };
    grips.OpenIt();
    grips.hands.input.right.squeeze = grips.hands.input.left.squeeze = 0.8f;  // the next tab, and the one before
    grips.Frames(3);
    Check(grips.Ask("panel").Find("tab")->text == "settings", "both grips were squeezed for a tab");
    grips.hands.input.right.secondary = true;
    grips.Frames(5);
    Check(!grips.open, "B closes it, the grips still squeezed");
    grips.Frames(10);
    Check(!reached && grips.game.input.right.squeeze == 0 && grips.game.input.left.squeeze == 0,
          "and the game sees no squeeze: it was never closed on a piece");
    grips.hands.input.right.squeeze = 0.1f;
    grips.Frame();
    Check(grips.game.input.right.squeeze == 0.1f && grips.game.input.left.squeeze == 0, "a grip that lets go is the game's, the other hand's not yet");
    grips.hands.input.left.squeeze = 0.1f;
    grips.hands.input.right.squeeze = 0.9f;
    grips.Frame();
    Check(grips.game.input.right.squeeze == 0.9f && reached && grips.game.input.left.squeeze == 0.1f, "and a new squeeze after that is a fresh one for the game");

    Bench pads;
    pads.OpenIt();
    auto& hands = pads.hands.input;
    const auto &left = pads.game.input.left, &right = pads.game.input.right;
    hands.right.stick_x = hands.right.stick_y = 0.25f;  // each axis alone is near the centre, the two together are not
    hands.right.stick_click = true;
    hands.left.stick_x = 0.1f;
    hands.left.primary = true;
    pads.Frames(3);
    hands.right.secondary = true;
    pads.Frames(5);
    Check(!pads.open, "B closes it, with the sticks leaning and the buttons down");
    pads.Frames(5);
    Check(right.stick_x == 0 && right.stick_y == 0 && !right.stick_click && !right.secondary && !left.primary,
          "the game sees none of that: a stick leaning, a click, A, B, X or Y that were there when it closed");
    Check(left.stick_x == 0.1f, "but the stick at rest is the game's at once, each stick on its own");
    Check(right.stick_inactive && !left.stick_inactive, "masked motion is not a physical return to center");
    hands.left.secondary = true;
    pads.Frame();
    Check(left.secondary && !left.primary, "and a button that was up is, while another of the same hand waits");
    hands.right.stick_x = 0.35f;
    hands.right.stick_y = 0;
    pads.Frame();
    Check(right.stick_x == 0, "a stick that is not yet within 0.3 of the centre is not the game's");
    hands.right.stick_x = 0.2f;
    hands.right.stick_y = 0.1f;
    pads.Frame();
    Check(right.stick_x == 0.2f && right.stick_y == 0.1f && !right.stick_click, "a stick that has come to rest is the game's, and not its click yet");
    hands.right.stick_x = 0.9f;
    pads.Frame();
    Check(right.stick_x == 0.9f, "and a push after that is a new one");
    hands.right.stick_click = false;
    hands.left.primary = false;
    pads.Frame();
    hands.right.stick_click = hands.left.primary = true;
    pads.Frame();
    Check(right.stick_click && left.primary, "a button that has been up is the game's when it is pressed again");
}

void Closing() {
    Bench bench;
    bench.OpenIt();
    Check(!bench.Menu(80) && !bench.open, "a short press of the menu button closes it, and is not the game's");
    bool later = false;
    for (int i = 0; i < 200; ++i) {
        bench.Frame();
        later |= bench.game.input.left.menu;
    }
    Check(!later, "nor repeated for it a moment later");
    bench.OpenIt();
    Check(!bench.Menu(1200) && !bench.open, "a hold closes it too, and is not the game's");
    // With the panel shut a held press is the game's again.
    Check(bench.Menu(1200) && !bench.open, "after that a held press is the game's");
    bench.Frames(160);  // a press while the game may still open its menu is nobody's
    ds2::PublishRoom(std::uint8_t{0});
    Check(bench.Menu(80) && !bench.open, "at a place of his room a short press is the game's");
    bench.Frames(160);
    Check(!bench.Menu(1200) && bench.open, "and a held one opens the panel");
    Check(!bench.Menu(80) && !bench.open, "which a short one closes");
    ds2::PublishRoom(std::nullopt);

    bench.OpenIt();
    bench.hands.input.right.secondary = true;
    bool seen = false;
    for (int i = 0; i < 12; ++i) {
        bench.Frame();
        seen |= bench.game.input.right.secondary;
    }
    Check(!bench.open, "B closes it");
    Check(!seen, "and the game never sees that B while it is held, not even in the frame that closes it");
    bench.hands.input.right.secondary = false;
    bench.Frames(3);
    bench.hands.input.right.secondary = true;
    bench.Frame();
    Check(bench.game.input.right.secondary, "a B after it is let go is the game's");

    // The frame that ends it is the panel's too: a stick that is pushed is the game's again only from the next frame.
    Bench tap;
    tap.OpenIt();
    tap.hands.input.right.stick_x = 0.8f;
    tap.hands.input.left.menu = true;
    tap.Frames(8);
    tap.hands.input.left.menu = false;
    bool leaked = false;
    for (int i = 0; i < 30 && tap.open; ++i) {
        tap.Frame();
        leaked |= tap.game.input.right.stick_x != 0;
    }
    Check(!tap.open && !leaked, "the frame that closes it is neutral as well");
    tap.Frames(5);
    Check(tap.game.input.right.stick_x == 0, "and so is a stick that still leans after it, until it has rested");
    tap.hands.input.right.stick_x = 0.1f;
    tap.Frame();
    Check(tap.game.input.right.stick_x == 0.1f, "which it is when it has");

    Bench commanded;
    commanded.OpenIt();
    Check(commanded.Ask("panel close").Find("ok")->yes, "the close command answers");
    commanded.Frames(2);
    Check(!commanded.open && !commanded.Ask("panel").Find("open")->yes, "and closes it");
    Check(!commanded.Ask("panel where tab.run").Find("ok")->yes, "a shut panel has nothing on view");

    Bench button;
    button.OpenIt();
    button.Click("close");
    Check(!button.open, "the close button closes it");
}

void Pointing() {
    Bench bench;
    bench.OpenIt();
    bench.Frames(2);
    bench.Point("setting.1.more");
    const auto reply = bench.Ask("panel");
    Check(reply.Find("hovered")->text == "setting.1.more" && reply.Find("pointer")->items.size() == 2, "aiming at an item hovers it: " + bench.panel->Command("panel"));
    const auto rect = bench.panel->ui().Rect("setting.1.more");
    Check(rect && std::abs(reply.Find("pointer")->items[0].number - ((*rect)[0] + (*rect)[2] / 2)) < 2 &&
              std::abs(reply.Find("pointer")->items[1].number - ((*rect)[1] + (*rect)[3] / 2)) < 2,
          "at the pixel where the item is");
    bench.hands.pose.right.aim.pose = Aim({0.2f, 1.2f, 1.7f}, {0.2f, 5.0f, 0.0f});
    bench.Frames(3);
    const auto away = bench.Ask("panel");
    Check(away.Find("hovered")->text.empty() && away.Find("pointer")->IsNull(), "a hand off the panel hovers nothing");
    bench.Point("tab.run");
    bench.hands.pose.right.aim.tracked = false;
    bench.Frames(3);
    Check(bench.Ask("panel").Find("pointer")->IsNull(), "nor a hand that is not tracked");
}

void Clicking() {
    Bench bench;
    bench.OpenIt();
    const float turn = bench.Fit("turn_degrees");
    Check(turn == 45 && ds2::PlayerFit().Get(FitKey::TurnDegrees) == 45, "the turn begins at the standard");

    bench.Point("setting.1.more");
    bench.Pull(0.55f);
    bench.Pull(0.0f);
    Check(bench.Fit("turn_degrees") == turn, "a pull that never passes 0.6 is no click");
    bench.Pull(0.7f);
    bench.Pull(0.45f);
    Check(bench.Fit("turn_degrees") == turn, "a pull that eases to 0.45 is still held");
    bench.Pull(0.3f);
    Check(bench.Fit("turn_degrees") == turn + 15, "and lets go of it below 0.4, which is the click");
    Check(ds2::PlayerFit().Get(FitKey::TurnDegrees) == turn + 15, "it is the player's fit at once");
    const auto saved = Parse(bench.Kept(bench.folder / "fit.json"));
    Check(saved.Find("turn_degrees")->number == turn + 15 && saved.Find("vibration_percent")->number == 100, "and it is kept in fit.json");
    Check(!fs::exists(bench.folder / "fit.json.tmp"), "with no scrap left");

    bench.Click("setting.1.less");
    Check(bench.Fit("turn_degrees") == turn && Parse(bench.Kept(bench.folder / "fit.json")).Find("turn_degrees")->number == turn, "the other button takes it back");

    bench.Point("setting.3.more");
    bench.hands.input.right.primary = true;
    bench.Frames(3);
    bench.hands.input.right.primary = false;
    bench.Frames(3);
    Check(bench.Fit("vibration_percent") == 110 && ds2::PlayerFit().Get(FitKey::Vibration) == 110, "A is a click on what the hand aims at");

    for (int i = 0; i < 20; ++i) bench.Click("setting.3.more");
    Check(bench.Fit("vibration_percent") == 150, "a value stops at the end of its range");
}

// With no laser on the panel the stick walks the focus and A takes what has it.
void Walking() {
    Bench bench;
    bench.OpenIt();
    bench.hands.pose.right.aim.tracked = false;
    bench.Frames(3);
    const auto push = [&](float x, float y) {
        bench.hands.input.right.stick_x = x;
        bench.hands.input.right.stick_y = y;
        bench.Frames(3);
        bench.hands.input.right.stick_x = bench.hands.input.right.stick_y = 0;
        bench.Frames(3);
    };
    const auto accept = [&] {
        bench.hands.input.right.primary = true;
        bench.Frames(3);
        bench.hands.input.right.primary = false;
        bench.Frames(3);
    };
    accept();
    Check(bench.Fit("camera_height_cm") == 0, "A does nothing until a move of the stick has shown the focus");
    push(1, 0);
    accept();
    Check(bench.Fit("camera_height_cm") == 1, "a push to the right moves the focus to the button beside, and A takes it");
    push(0, -1);
    accept();
    Check(bench.Fit("turn_degrees") == 60 && bench.Fit("camera_height_cm") == 1, "a push down moves it to the row below");
    push(0, 1);
    accept();
    Check(bench.Fit("camera_height_cm") == 2 && bench.Fit("turn_degrees") == 60, "and a push up moves it back");
}

void Grips() {
    Bench bench;
    bench.OpenIt();
    const auto tab = [&] { return bench.Ask("panel").Find("tab")->text; };
    bench.hands.input.right.squeeze = 0.8f;
    bench.Frames(3);
    Check(tab() == "run", "the right grip shows the tab after");
    bench.Frames(20);
    Check(tab() == "run", "once, however long it is held");
    bench.hands.input.right.squeeze = 0.5f;
    bench.Frames(3);
    bench.hands.input.right.squeeze = 0.75f;
    bench.Frames(3);
    Check(tab() == "run", "and a squeeze that eases to 0.5 and tightens again is the same one");
    bench.hands.input.right.squeeze = 0;
    bench.Frames(3);
    bench.hands.input.left.squeeze = 0.8f;
    bench.Frames(3);
    Check(tab() == "settings", "the left grip shows the tab before");
    bench.hands.input.left.squeeze = 0;
    bench.hands.input.right.squeeze = 0.8f;
    bench.Frames(3);
    bench.hands.input.right.squeeze = 0;
    bench.Frames(3);
    bench.hands.input.right.squeeze = 0.8f;
    bench.Frames(3);
    Check(tab() == "controls", "each new squeeze moves once");

    // It opens where it was closed, by whichever button.
    bench.Menu(100);
    Check(!bench.open, "closed on the controls");
    bench.OpenIt();
    Check(tab() == "controls", "it opens on the tab where it was closed");

    Bench squeezed(false);
    squeezed.hands.input.right.squeeze = 0.9f;
    squeezed.Start();
    squeezed.Frames(5);
    squeezed.OpenIt();
    Check(squeezed.Ask("panel").Find("tab")->text == "settings", "a grip already squeezed when it opens moves nothing");
}

void Marks() {
    Bench bench(false);
    Write(bench.folder / "checklist.json", kList);
    bench.Start();
    Check(bench.Ask("panel").Find("list")->Find("items")->number == 2, "checklist.json is read when it begins");
    bench.OpenIt();
    bench.hands.input.right.squeeze = 0.8f;
    bench.Frames(3);
    bench.hands.input.right.squeeze = 0;
    bench.Frames(3);
    Check(bench.Ask("panel").Find("tab")->text == "run", "the list is on the run tab");
    bench.Click("check.1.not_ok");
    const auto list = Parse(bench.Kept(bench.folder / "checklist.json"));
    Check(list.Find("items")->items[1].Find("mark")->text == "not ok" && list.Find("items")->items[0].Find("mark")->IsNull(),
          "a click marks its item in the file: " + bench.Kept(bench.folder / "checklist.json"));
    Check(bench.Ask("panel").Find("list")->Find("marked")->number == 1, "and says so");
    bench.Click("check.1.not_ok");
    Check(Parse(bench.Kept(bench.folder / "checklist.json")).Find("items")->items[1].Find("mark")->IsNull(), "and a second click takes it back");
    bench.Click("check.0.ok");
    Check(Parse(bench.Kept(bench.folder / "checklist.json")).Find("items")->items[0].Find("mark")->text == "ok", "ok is a mark too");

    // Another list for this run: its marks are written there, and nowhere else. Only a file named checklist.json takes them.
    const auto other = bench.folder / "other dir" / "checklist.json";
    Write(other, kList);
    const auto got = bench.Ask("panel list \"" + other.string() + "\"");
    Check(got.Find("ok")->yes && got.Find("items")->number == 2, "another list is taken, a path in quotes too");
    const auto before = bench.Kept(bench.folder / "checklist.json");
    bench.Click("check.0.ok");
    Check(Parse(bench.Kept(other)).Find("items")->items[0].Find("mark")->text == "ok" && bench.Kept(bench.folder / "checklist.json") == before,
          "its marks go to its own file");
    Check(!bench.Ask("panel list " + (bench.folder / "no dir" / "checklist.json").string()).Find("ok")->yes, "a list that is not there is refused");
    // The file is read before any lock is taken, and where it lies must not depend on where the game runs: a path that is not
    // whole is refused though it names a file, and the panel itself reads no file, what it is to use comes to it.
    const auto home = fs::current_path();
    fs::current_path(bench.folder / "other dir");
    const auto relative = bench.Ask("panel list checklist.json");
    fs::current_path(home);
    Check(!relative.Find("ok")->yes && !relative.Find("why")->text.empty(), "a path that is not whole is refused, though the file is there");
    Check(!Parse(bench.panel->Command("panel list " + other.string())).Find("ok")->yes, "the panel reads no file itself");
    Check(bench.Ask("panel list " + other.string()).Find("ok")->yes, "and takes what was read for it");
    Write(bench.folder / "bad dir" / "checklist.json", R"({"items": 5})");
    Check(!bench.Ask("panel list " + (bench.folder / "bad dir" / "checklist.json").string()).Find("ok")->yes && bench.Ask("panel").Find("list")->Find("items")->number == 2,
          "and one that is not a list, which leaves the list as it was");

    // A path is no way to write the marks somewhere else: a file of any other name is refused, though it is a good list.
    for (const char* name : {"notes.json", "other.json", "CHECKLIST.JSON", "checklist.json.bak", "my checklist.json", "checklist.json:marks"}) {
        const auto elsewhere = bench.folder / "other dir" / name;
        if (std::string(name).find(':') == std::string::npos) Write(elsewhere, kList);
        const auto refused = bench.Ask("panel list " + elsewhere.string());
        const auto* why = refused.Find("why");
        Check(!refused.Find("ok")->yes && why && why->text.find("checklist.json") != std::string::npos && why->text.find("cannot read") == std::string::npos,
              std::string("a list named ") + name + " is refused for its name, not for being unreadable: " + (why ? why->text : "it was taken"));
    }
    bench.Click("check.1.ok");
    Check(Parse(bench.Kept(other)).Find("items")->items[1].Find("mark")->text == "ok" && bench.Kept(bench.folder / "other dir" / "notes.json") == kList,
          "and the marks still go to the list that was taken, not to one that was refused");
}

void Feel() {
    Bench bench;
    bench.OpenIt();
    bench.panel->TakeTick();
    bench.Point("setting.2.more");
    const auto light = bench.panel->TakeTick();
    Check(light.amplitude > 0 && light.ms > 0, "a new item under the pointer is felt");
    bench.Frames(5);
    Check(bench.panel->TakeTick().amplitude == 0, "once, not in every frame");
    bench.Point("setting.1.more");
    Check(bench.panel->TakeTick().amplitude > 0, "and the next one");
    bench.Pull(0.9f);
    Check(bench.panel->TakeTick().amplitude == 0, "a pull is not felt until it lands");
    bench.Pull(0.0f);
    const auto firm = bench.panel->TakeTick();
    Check(firm.amplitude > light.amplitude && firm.ms >= light.ms, "a click that lands is stronger");
    bench.hands.pose.right.aim.pose = Aim({0.2f, 1.2f, 1.7f}, {0.2f, 5.0f, 0.0f});
    bench.Frames(3);
    Check(bench.panel->TakeTick().amplitude == 0, "and the hand leaving the panel is not");
}

void Files() {
    {
        Bench bench(false);
        Write(bench.folder / "fit.json", R"({"version": 1, "turn_degrees": 60, "vibration_percent": 70, "subtitle_distance_m": 2.5})");
        bench.Start();
        Check(ds2::PlayerFit().Get(FitKey::TurnDegrees) == 60 && ds2::PlayerFit().Get(FitKey::Vibration) == 70 &&
                  ds2::PlayerFit().Get(FitKey::SubtitleDistance) == 2.5f && ds2::PlayerFit().Get(FitKey::CameraHeight) == 0,
              "fit.json is the player's fit when the panel begins, and a key it lacks is standard");
        Check(bench.said.empty(), "and nothing is said");
    }
    {
        Bench bench(false);
        Write(bench.folder / "fit.json", "[1, 2, 3]");
        bench.Start();
        Check(ds2::PlayerFit() == core::Fit() && bench.said.size() == 1, "a fit that is not an object is not taken, and it is said");
        bench.OpenIt();
        bench.Frames(5);
        Check(bench.Kept(bench.folder / "fit.json") == "[1, 2, 3]", "and the file is left as it was while nothing changes");
        bench.Click("setting.1.more");
        Check(Parse(bench.Kept(bench.folder / "fit.json")).Find("turn_degrees")->number == 60, "until the player changes a value");
    }
    {
        Bench bench(false);
        Write(bench.folder / "checklist.json", "{");
        bench.Start();
        Check(bench.Ask("panel").Find("list")->IsNull() && bench.said.size() == 1, "a list that cannot be read is said, and there is none");
    }
    {
        Bench bench(false);
        Write(bench.folder / "fit.json", R"({"turn_degrees": 30})");
        bench.Start();
        const auto held = bench.HoldFit();
        bench.OpenIt();
        bench.Click("setting.1.more");
        Check(bench.Kept(bench.folder / "fit.json") == R"({"turn_degrees": 30})", "a write that cannot be made whole leaves the file as it was");
        Check(bench.Fit("turn_degrees") == 45 && !bench.said.empty(), "the change is made all the same, and the failure is said");
    }
    {
        Bench bench(false);  // for a folder to run in: a panel with none must write nothing there either
        const auto home = fs::current_path();
        fs::current_path(bench.folder);
        ds2::Panel nowhere{fs::path{}};
        Check(ds2::PlayerFit() == core::Fit(), "with no folder it begins at the standard");
        nowhere.Command("panel set turn_degrees 60");
        nowhere.Flush();
        const bool written = fs::exists("fit.json") || fs::exists("fit.json.tmp");
        fs::current_path(home);
        Check(ds2::PlayerFit().Get(FitKey::TurnDegrees) == 60 && !written, "and keeps no file, not even in the folder it runs in");
    }
}

void HeightRowUsesTheCurrentPosture() {
    Bench bench;
    Check(bench.Ask("panel set camera_height_cm 2").Find("ok")->yes, "set a personal walking height");
    ds2::CameraFit(ds2::QpcSeconds(), {true, 179});
    const auto closed = bench.Ask("panel");
    Check(closed.Find("height_control") && closed.Find("height_control")->text == "truck_seat_cm",
          "the next height control is visible without opening the panel or changing a preference");
    bench.OpenIt();
    bench.Click("setting.0.less");
    Check(bench.Fit("camera_height_cm") == 2 && bench.Fit("truck_seat_cm") == -12, "the first control is the seat while driving");
    ds2::CameraFit(ds2::QpcSeconds(), {false, 179});
    bench.Click("setting.0.more");
    Check(bench.Fit("camera_height_cm") == 2 && bench.Fit("truck_seat_cm") == -11, "the row keeps the same meaning until closed");
    bench.Ask("panel close");
    bench.Frames(3);
    ds2::CameraFit(ds2::QpcSeconds(), {false, 179});
    bench.OpenIt();
    const auto state = bench.Ask("panel");
    Check(state.Find("standing_cm") && state.Find("standing_cm")->number == 179, "the panel reports the measured standing reference");
    bench.Click("setting.0.more");
    Check(bench.Fit("camera_height_cm") == 3 && bench.Fit("truck_seat_cm") == -11, "the same control is height again after the driver gets out");
}

void Commands() {
    Bench bench;
    const auto reply = bench.Ask("panel");
    Check(reply.Find("ok")->yes && !reply.Find("open")->yes && reply.Find("tab")->text == "settings" && reply.Find("hovered")->text.empty() &&
              reply.Find("pointer")->IsNull() && reply.Find("frames")->number == 0 && reply.Find("list")->IsNull(),
          "`panel` says how things are: " + bench.panel->Command("panel"));
    const auto* fit = reply.Find("fit");
    for (const char* key : {"camera_height_cm", "turn_degrees", "crouch_depth_cm", "vibration_percent", "subtitle_distance_m",
                            "subtitle_below_degrees", "sharpness_percent", "render_scale_percent", "smooth_turn_dps"}) {
        Check(fit->Find(key) && fit->Find(key)->IsNumber(), std::string("the fit has ") + key);
    }
    bench.panel->Drew();
    bench.panel->Drew();
    Check(bench.Ask("panel").Find("frames")->number == 2, "each frame that was drawn is counted");

    const auto set = bench.Ask("panel set turn_degrees 75");
    Check(set.Find("ok")->yes && set.Find("fit")->Find("turn_degrees")->number == 75 && ds2::PlayerFit().Get(FitKey::TurnDegrees) == 75 &&
              Parse(bench.Kept(bench.folder / "fit.json")).Find("turn_degrees")->number == 75,
          "`panel set` sets a value and keeps it as a click would");
    Check(bench.Ask("panel set turn_degrees 80").Find("fit")->Find("turn_degrees")->number == 75, "to a step of its range");
    Check(bench.Ask("panel set subtitle_distance_m 9").Find("fit")->Find("subtitle_distance_m")->number == 3, "and inside it");
    for (const char* bad : {"panel set nothing 5", "panel set turn_degrees five", "panel set turn_degrees", "panel set turn_degrees 5 6", "panel set turn_degrees nan",
                            "panel set turn_degrees 45x", "panel set"}) {
        Check(!bench.Ask(bad).Find("ok")->yes, std::string("is refused: ") + bad);
    }
    Check(bench.Fit("turn_degrees") == 75, "and changes nothing");
    for (const char* bad : {"panel where", "panel where a b", "panel list", "panel listen", "panel open"}) {
        Check(!bench.Ask(bad).Find("ok")->yes, std::string("is refused: ") + bad);
    }
    Check(bench.Ask("panel close").Find("ok")->yes, "a shut panel is shut again without a fuss");
    bench.OpenIt();
    bench.Frames(3);
    Check(!bench.Ask("panel where nothing.here").Find("ok")->yes, "an item that is not shown has no place");
    const auto where = bench.Ask("panel where tab.run");
    Check(where.Find("ok")->yes && where.Find("at")->items.size() == 3, "an item that is has one");
    const auto plane = bench.panel->plane();
    const auto at = core::Vec3{static_cast<float>(where.Find("at")->items[0].number), static_cast<float>(where.Find("at")->items[1].number),
                               static_cast<float>(where.Find("at")->items[2].number)};
    Check(std::abs(core::Dot(at - plane.pose.position, core::Rotate(plane.pose.orientation, {0, 0, 1}))) < 1e-3f &&
              std::abs(core::Dot(at - plane.pose.position, core::Rotate(plane.pose.orientation, {0, 1, 0}))) > 0.1f,
          "in the plane of the panel, above its middle for a tab");
}

// The sharpness left the menu: what a file says of it has no effect, and it is no row. Hot reload keeps the render scale.
void Sharpness() {
    ds2::SetEyeScale(0.7f);  // a size that no value of the fit has
    {
        Bench kept(false);
        Write(kept.folder / "fit.json", R"({"sharpness_percent": 15})");
        kept.Start();
        Check(ds2::EyeScale() == 0.6f && kept.Fit("sharpness_percent") == 0 && ds2::PlayerFit().Get(FitKey::Sharpness) == 0, "the one that was kept is ignored");
        kept.OpenIt();
        kept.Click("setting.1.more");
        Check(Parse(kept.Kept(kept.folder / "fit.json")).Find("sharpness_percent")->number == 15, "and not written over");
    }
    Bench bench;
    Check(ds2::EyeScale() == 0.6f, "one with none kept gives them the standard 0.6");
    bench.OpenIt();
    Check(bench.Ask("panel set sharpness_percent 77").Find("ok")->yes && bench.Fit("sharpness_percent") == 75 && ds2::EyeScale() == 0.6f,
          "a trial of the lab can still set it, in steps of 5");
    bench.Click("setting.6.more");
    Check(ds2::EyeScale()==.65f && bench.Fit("render_scale_percent")==65 && bench.Fit("sharpness_percent")==75,
          "only the size row changes the number of pixels");
    bench.Click("setting.6.less");
    Check(ds2::EyeScale()==.6f,"the scale goes on in the strip that the first click made of the panel");
    bench.Click("compare.back");
    Check(bench.Ask("panel set smooth_turn_dps 90").Find("ok")->yes, "the rate is available alongside the snap angle");
    bench.Click("setting.7.more");
    Check(!Parse(bench.Kept(bench.folder / "fit.json")).Find("sharpness_percent"), "for as long as it runs: the file knows nothing of it");
    Check(bench.Fit("smooth_turn_dps") == 105 && bench.Fit("turn_degrees") == 45 &&
              Parse(bench.Kept(bench.folder / "fit.json")).Find("smooth_turn_dps")->number == 105,
          "a click on the last row keeps the rate without scrolling or changing the snap angle");
    bench.Click("setting.7.less");
    Check(bench.Fit("smooth_turn_dps") == 90 && ds2::EyeScale() == .6f, "turn comfort leaves DLSS alone");
    Check(bench.Ask("panel set render_scale_percent 81").Find("ok")->yes && ds2::EyeScale()==.8f,
          "the render scale still snaps and can be selected independently");
    Check(Parse(bench.Kept(bench.folder / "fit.json")).Find("render_scale_percent")->number==80,"keep the scale too");

    ds2::SetEyeScale(0.7f);
    bench.Click("setting.1.more");
    bench.Ask("panel set vibration_percent 50");
    bench.Ask("panel set sharpness_percent 75");  // no change
    bench.Ask("panel set sharpness_percent more");  // refused
    bench.Frames(30);
    Check(ds2::EyeScale() == 0.7f, "no other value, no refused or idle command and no frame touches their size");

    bench.panel.reset();
    ds2::SetEyeScale(0.6f);
    bench.Start();
    Check(ds2::EyeScale() == 0.8f && bench.Fit("sharpness_percent") == 0, "a new panel brings back the render scale alone");
}

// The player's room changes its picture here. The panel opens over both (Shut, Opening), so it is the way back too.
void TheRoom() {
    Bench bench;
    bench.OpenIt();
    Check(ds2::PlayerFit().On(FitKey::RoomEyes), "the room starts in first person");
    bench.Click("setting.19.less");  // tools/room_way_trial.py goes by this number
    Check(!ds2::PlayerFit().On(FitKey::RoomEyes) && bench.Fit("room_first_person") == 0, "a click asks for the flat screen there, at once");
    bench.Click("setting.19.more");
    Check(ds2::PlayerFit().On(FitKey::RoomEyes), "and the other word for the player's eyes");
}

// A command may come while the session's thread draws frames.
void Together() {
    Bench bench;
    bench.OpenIt();
    std::atomic<bool> asking = true;
    std::atomic<int> answers = 0;
    std::thread other([&] {
        while (asking) {
            const bool ok = Parse(bench.panel->Command("panel where setting.2.more")).Find("ok") != nullptr &&
                            Parse(bench.panel->Command("panel")).Find("fit") != nullptr;
            answers += ok;
        }
    });
    for (int i = 0; i < 20000; ++i) {
        bench.hands.input.right.trigger = i % 2 ? 0.9f : 0.0f;
        bench.Frame();
        if (i % 1000 == 0) bench.panel->Command("panel set turn_degrees " + std::to_string(15 + 15 * (i / 1000 % 6)));
    }
    asking = false;
    other.join();
    Check(answers > 0 && bench.open, "commands and frames go on together");
}

}  // namespace

int main() {
    Shut();
    Opening();
    Neutral();
    Holding();
    Reopening();
    Handback();
    Closing();
    Pointing();
    Clicking();
    Walking();
    Grips();
    Marks();
    Feel();
    Files();
    Commands();
    HeightRowUsesTheCurrentPosture();
    Sharpness();
    TheRoom();
    Together();
    std::puts("panel: all passed");
}
