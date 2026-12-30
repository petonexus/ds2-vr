// The ring terminal in the headset: the game's own prompt for it is kept out at a place seen in first person, and a finger on the wrist asks instead.
#include "ds2/room_ring.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "room ring: %s\n", why);
    std::exit(1);
}

struct Request {
    int first = 0, action = 0, words = 0;
};

constexpr int kStart = 123;

core::Vec3 Unit(core::Vec3 v) { return v * (1 / core::Length(v)); }
core::Pose Toward(core::Vec3 at, core::Vec3 way) {
    const auto z = Unit(way) * -1, x = Unit(core::Cross({0, 1, 0}, z));
    return {core::FromAxes(x, core::Cross(z, x), z), at};
}

void Prompt() {
    const Request menu{.action = 158, .words = 218}, other{.action = 192, .words = 7};
    ds2::PublishRoom(std::nullopt);
    Check(!ds2::TakesRoomPrompt(&menu, 1000) && !ds2::RingOffered(1000), "outside the room the game keeps its prompts");
    ds2::NoteRoomPrompt(kStart, false, 77);
    ds2::PublishRoom(std::uint8_t{0});
    Check(ds2::TakesRoomPrompt(&menu, 1000), "at a place of the room the one of the menu button is taken, whatever was asked elsewhere");
    Check(ds2::RingOffered(1000) && ds2::RingOffered(1250) && !ds2::RingOffered(1251), "so the terminal is offered, as long as the game asks");
    Check(!ds2::TakesRoomPrompt(&other, 2000) && !ds2::TakesRoomPrompt(nullptr, 2000) && !ds2::RingOffered(2000), "all others stay");
    ds2::NoteRoomPrompt(kStart, true, 192);
    ds2::NoteRoomPrompt(kStart - 1, false, 192);
    ds2::NoteRoomPrompt(kStart, false, 0);
    Check(!ds2::TakesRoomPrompt(&other, 2000), "a held button, another one and no action teach nothing");
    ds2::NoteRoomPrompt(kStart, false, 192);
    Check(ds2::TakesRoomPrompt(&other, 3000) && !ds2::TakesRoomPrompt(&menu, 3000), "a tap of the menu button names the action");
    ds2::NoteRoomPrompt(kStart, false, 158);
    ds2::PublishRoom(std::nullopt);
    Check(!ds2::RingOffered(3000), "and with the place it is over");
}

struct Rig {
    static constexpr core::Vec3 kEyes{0, 1.2f, 0}, kRing{-.1f, .95f, -.35f};
    ds2::RingHint ring;
    xr::StereoFrame frame{};
    xr::ControllerFrame hands{};

    Rig() {
        const auto eyes = Toward(kEyes, kRing - kEyes);
        const auto& [turn, at] = eyes;
        const XrPosef head{{turn.x, turn.y, turn.z, turn.w}, {at.x, at.y, at.z}};
        for (auto& view : frame.views) view = {.type = XR_TYPE_VIEW, .pose = head};
        frame.view_flags = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT | XR_VIEW_STATE_POSITION_VALID_BIT |
                           XR_VIEW_STATE_POSITION_TRACKED_BIT;
        // WristPanel: the back of the left hand is -X of its grip, and here it faces the eyes.
        const auto x = Unit(kRing - kEyes), z = Unit(core::Cross({0, 1, 0}, x));
        core::Pose grip{core::FromAxes(x, core::Cross(z, x), z), {}};
        grip.position = kRing - core::WristPanel(grip).position;
        hands.focused = true;
        hands.pose.left.grip = {true, true, grip};
        hands.input.left.active = hands.input.right.active = true;
    }
    bool Step(bool touched = false, bool panel = false) {
        static const Request menu{.action = 158, .words = 218};
        ds2::TakesRoomPrompt(&menu, GetTickCount64());
        return ring.Touched(frame, hands, touched, panel);
    }
};

void Hand() {
    Rig rig;
    ds2::PublishRoom(std::nullopt);
    Check(!rig.Step() && !rig.ring.card(), "outside the room there is nothing at the wrist");
    Check(rig.Step(true), "and a finger on the watch goes on as it was");
    Check(ds2::RingReport().find("\"touches\": 0") != std::string::npos, "but is none of the room's");
    ds2::PublishRoom(std::uint8_t{0});
    Check(!rig.Step() && rig.ring.card(), "in the room the words stand at the wrist while he looks");
    Check(!rig.Step(false, true) && !rig.ring.card(), "but not behind the mod's panel");
    rig.hands.input.right.squeeze = 1;
    Check(!rig.Step() && rig.hands.input.right.squeeze == 1, "a Grip there is the game's");
    Check(rig.Step(true), "a finger on the watch asks for the terminal");
    const auto report = ds2::RingReport();
    Check(report.find("\"touches\": 1") != report.npos && report.find("\"shows\": true") != report.npos, "the status tells");
    ds2::PublishRoom(std::nullopt);
}

void AfterAnAction() {
    Rig rig;
    auto& button = rig.hands.input.left.menu;
    static const Request menu{.action = 158, .words = 218};
    const auto prompt = [&] { return ds2::TakesRoomPrompt(&menu, GetTickCount64()); };
    ds2::PublishRoom(std::uint8_t{1}, true);
    button = true;
    Check(!rig.Step() && !rig.ring.card() && !ds2::RingOffered(GetTickCount64()), "an action has no terminal hint");
    ds2::PublishRoom(std::uint8_t{1});
    rig.Step();
    Check(prompt(), "holding the button across an action cannot repeat a command");
    for (bool lost_focus : {true, false}) {
        ds2::PublishRoom(std::uint8_t{1}, true);
        rig.Step();
        rig.hands.focused = !lost_focus;
        rig.hands.input.left.menu_inactive = !lost_focus;
        button = false;  // a missing sample, not a release
        rig.Step();
        rig.hands.focused = true;
        rig.hands.input.left.menu_inactive = false;
        button = true;
        ds2::PublishRoom(std::uint8_t{1});
        rig.Step();
        Check(prompt(), "restoring a held button as an action ends must not release the terminal prompt");
    }
    button = false;
    rig.Step();
    button = true;
    rig.Step();
    Check(!prompt(), "the next deliberate press goes to the terminal");
    ds2::PublishRoom({});
}

// The game takes its menu button only while its own prompt stands, so that one is there before the press is.
void Lets() {
    static const Request menu{.action = 158, .words = 218};
    const auto kept_out = [](std::uint64_t later = 0) { return ds2::TakesRoomPrompt(&menu, GetTickCount64() + later); };
    ds2::PublishRoom(std::uint8_t{0});
    constexpr std::uint64_t kOver = 3000;
    Rig rig;
    auto& button = rig.hands.input.left.menu;
    Sleep(2600);  // the finger of Hand() had it back
    rig.Step();
    Check(kept_out(), "nobody asks, so the prompt is out of the view");
    button = true;
    rig.Step();
    Check(!kept_out() && !kept_out(2300) && ds2::RingOffered(GetTickCount64()), "the menu button has the prompt back from its first moment, and for its repeat");
    Check(ds2::RingReport().find("\"let\": true") != std::string::npos, "the status tells that too");
    Check(kept_out(kOver), "then it is out again");
    rig.Step(false, true);
    Check(kept_out() && ds2::RingReport().find("\"let\": false") != std::string::npos, "a long press opens the panel, and takes the prompt out at once");
    button = false;
    rig.Step(false, true);
    button = true;
    rig.Step(false, true);
    rig.Step();
    Check(kept_out(), "the press that closes the panel has no prompt, though it is still down");
    button = false;
    rig.Step();
    Check(kept_out() && rig.Step(true) && !kept_out(2300), "a finger on the watch has it back for its press");
    ds2::PublishRoom(std::nullopt);
    button = true;
    rig.Step();
    ds2::PublishRoom(std::uint8_t{0});
    rig.Step();
    Check(kept_out(), "the press that closes the map cannot carry its native prompt into the room");
    button = false;
    rig.Step();
    button = true;
    rig.Step();
    Check(!kept_out(), "a new press after the return has the native prompt immediately");
    rig.hands.focused = false;
    button = false;
    rig.Step();
    rig.hands.focused = true;
    button = true;
    rig.Step();
    Check(kept_out(), "losing focus cancels the prompt even with the menu button still down");
    rig.hands.input.left.menu_inactive = true;
    Check(rig.Step(true) && !kept_out(), "a watch touch still works with a reserved physical menu button");
    ds2::PublishRoom(std::nullopt);
}

}  // namespace

int main() {
    Prompt();
    Hand();
    Lets();
    AfterAnAction();
    return 0;
}
