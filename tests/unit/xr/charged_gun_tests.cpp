// A gun that gathers a charge while the trigger is held: the maser, which never fired in his session of 26 December 2026.
#include "body_fixture.h"
#include "core/gun_feel.h"
#include "xr/charge_hold.h"

namespace {

// The game's side, as its states 4 to 6 were read: the aim that drops ends the charge without a shot, and
// so does a trigger let go too soon. Let go when it is full, the shot comes one update later, and only if the aim is still up.
struct Charging {
    std::uint8_t state = 2;
    std::uint64_t since = 0;
    bool let_go = false, full = false;
    bool any_share = false;  // the bola guns fire with any share of a charge, the maser only with all of it
    int shots = 0;

    void Step(std::uint64_t now, bool aim, bool fire) {
        if (!aim) { state = 2, let_go = false; return; }
        if (state == 2) state = 4;
        else if (state == 4 && fire) state = 5, since = now, let_go = full = false;
        else if (state == 5 && let_go) shots += full || any_share, state = full || any_share ? 6 : 4;
        else if (state == 5) full |= now - since >= 2000, let_go = !fire;
        else if (state == 6) state = 4;
    }
    // What the arms report of it, as ds2/arm_probe.cpp writes it.
    std::string Says() const {
        const auto yes = [](bool b) { return b ? std::string("true") : std::string("false"); };
        if (!core::GunHeld(state)) return {};
        return R"(, "firearm": 59, "sight": )" + yes(core::GunAimed(state)) + R"(, "charging": )" + yes(core::GunCharging(state));
    }
};

struct Session {
    Game game;
    Charging gun;
    xr::BodyFeed feed{game.Ask()};
    xr::ControllerFrame hands;
    std::uint64_t tick = 100;

    Session() {
        game.armed = true;
        hands.focused = hands.input.right.active = true;
        hands.pose.right.grip = {true, true, {{}, {.1f, 1.4f, -.4f}}};
        std::string why;
        Check(feed.Begin(tick, 60000, why), "begin with the maser");
        Hold(0, 0, 100);
    }
    // The controller no longer reports its trigger, but still the grip.
    void Lose(float squeeze, std::uint64_t ms) {
        hands.input.right.trigger_inactive = true;
        Hold(squeeze, 0, ms);
        hands.input.right.trigger_inactive = false;
    }
    // One charge as it should be, from the grip.
    void Fires(int shots, const char* why) {
        Hold(1, 0, 100);
        Hold(1, .8f, 2300);
        Hold(1, 0, 100);
        Check(gun.shots == shots, why);
    }
    // A picture of the game every 32 ms, as at 30 pairs a second, and two of the headset's in each.
    void Hold(float squeeze, float trigger, std::uint64_t ms) {
        hands.input.right.squeeze = squeeze;
        hands.input.right.trigger = trigger;
        for (const auto end = tick + ms; tick < end; tick += 16) {
            game.firearm = gun.Says();
            game.requests.clear();
            feed.Send(Frame(tick), hands);
            const auto sent = Sent(game, "pad xr");
            const bool fire = sent.ends_with(" 0 255 204"), aim = fire || sent.ends_with(" 0 255 0");
            if (tick / 16 % 2) gun.Step(tick, aim, fire);
        }
    }
};

void WithTheGripHeld() {
    Session s;
    s.Hold(1, 0, 300);
    Check(s.gun.state == 4, "the grip aims it");
    s.Hold(1, .8f, 1000);
    Check(s.gun.state == 5 && !s.gun.shots, "the held trigger goes on charging");
    s.Hold(1, .8f, 1200);
    Check(s.gun.full, "until the charge is full");
    s.Hold(1, 0, 100);
    Check(s.gun.shots == 1, "and letting go fires it");
    s.Hold(1, .8f, 500);
    s.Hold(1, 0, 200);
    Check(s.gun.shots == 1 && s.gun.state == 4, "a short pull drops the charge and keeps the aim");
}

void WithTheTriggerAlone() {
    Session s;
    s.Hold(0, .8f, 2600);
    Check(s.gun.full && s.gun.state == 5, "one finger raises the aim and charges");
    s.Hold(0, 0, 100);
    Check(s.gun.shots == 1, "the aim outlasts the finger until the shot is out");
    s.Hold(0, 0, 500);
    Check(s.gun.state == 2, "and then comes down by itself");
    s.Hold(0, 0, 500);
    Check(s.gun.state == 2 && s.gun.shots == 1, "for good");
}

void TheGripMayOpenMeanwhile() {
    Session s;
    s.Hold(1, 0, 300);
    s.Hold(1, .8f, 1000);
    s.Hold(0, .8f, 1200);
    Check(s.gun.full && s.gun.state == 5, "a grip that opens leaves the charge to the finger");
    s.Hold(0, 0, 100);
    Check(s.gun.shots == 1, "which fires it");
}

// A trigger that is no longer reported looks to the game like a finger that lets go.
void ALostTriggerIsNoRelease() {
    for (const float grip : {1.f, 0.f}) {
        Session s;
        s.Hold(grip, 0, 300);
        s.Hold(grip, .8f, 2400);
        Check(s.gun.full && s.gun.state == 5, "a full charge");
        s.Lose(grip, 16);
        Check(Triggers(s.game) == std::pair(0, 0), "the aim goes down with the fire, at once");
        s.Lose(grip, 400);
        Check(!s.gun.shots && s.gun.state != 5, "and ends the charge without a shot");
        s.Hold(grip, .8f, 2600);
        Check(!s.gun.shots && s.gun.state != 5, "a finger that is still closed as it comes back charges nothing");
        s.Hold(grip, 0, 300);
        Check(!s.gun.shots, "nor does it fire as it opens");
        s.Fires(1, "the next pull does");
    }
}

void OneLostPictureIsEnough() {
    for (const std::uint64_t on : {2400u, 2416u}) {  // between two updates of the game, or in one
        Session s;
        s.Hold(1, 0, 300);
        s.Hold(1, .8f, on);
        s.Lose(1, 16);
        s.Hold(1, .8f, 300);
        s.Hold(1, 0, 300);
        Check(!s.gun.shots, "the aim stays down until the game has ended the charge");
        s.Fires(1, "and then it charges again");
    }
    // The second sample of a tick, to which the game says nothing.
    Session s;
    s.Hold(1, 0, 300);
    s.Hold(1, .8f, 2400);
    s.game.silent = s.hands.input.right.trigger_inactive = true;
    s.hands.input.right.trigger = 0;
    s.feed.Send(Frame(s.tick - 16), s.hands);
    s.game.silent = s.hands.input.right.trigger_inactive = false;
    s.Hold(1, .8f, 300);
    s.Hold(1, 0, 300);
    Check(!s.gun.shots, "also when it was lost in between");
}

void AFingerThatOpenedFirst() {
    for (const float grip : {1.f, 0.f}) {
        Session s;
        s.Hold(grip, 0, 300);
        s.Hold(grip, .8f, 2400);
        s.Hold(grip, 0, 16);
        s.Lose(grip, 400);
        Check(s.gun.shots == 1, "a real release fires once, whatever is lost after it");
    }
}

void HalfACharge() {
    Session s;
    s.gun.any_share = true;
    s.Hold(1, 0, 300);
    s.Hold(1, .8f, 1000);
    s.Lose(1, 400);
    s.Hold(1, .8f, 300);
    Check(!s.gun.shots, "a bola gun loses half a charge in the same way");
    s.Hold(1, 0, 100);
    s.Hold(1, .8f, 1000);
    s.Hold(1, 0, 100);
    Check(s.gun.shots == 1, "and fires it for a finger");
}

// The left hand on the gun has the aim up by itself.
void WithTheOtherHandOnIt() {
    for (const bool all : {false, true}) {
        Session s;
        s.game.aimed = true;
        s.Hold(0, 0, 300);
        s.Hold(0, .8f, 2400);
        Check(s.gun.full && s.gun.state == 5, "a full charge in both hands");
        s.hands.input.right.active = !all;  // the whole right controller, or its trigger alone
        s.Lose(0, 400);
        s.hands.input.right.active = true;
        s.Hold(0, .8f, 300);
        Check(!s.gun.shots && s.gun.state == 4, "the other hand's aim does not make it a shot, and is there again");
        s.Hold(0, 0, 100);
        s.Hold(0, .8f, 2300);
        s.Hold(0, 0, 100);
        Check(s.gun.shots == 1, "both hands fire the next one");
    }
}

// The hold by itself. Above it a lost trigger is also shut out by the finger's own rule, which hides whether the hold remembers.
void ItRemembersTheBreak() {
    xr::ChargeHold hold;
    bool charging = true, off = false;
    const auto after = [&](std::uint64_t now, bool usable) {
        core::PadKeys keys{0, 255, 204};
        off = hold.Apply(now, core::Firearm{59, true, charging}, .8f, usable, keys);
        return std::pair(int{keys.left_trigger}, int{keys.right_trigger});
    };
    Check(after(1000, true) == std::pair(255, 204) && !off, "a charge is left alone");
    Check(after(1016, false) == std::pair(0, 0) && off, "a panel takes the triggers: broken off, and the finger has to open");
    Check(after(1032, true) == std::pair(0, 0) && off, "still so once they are the gun's again");
    charging = false;
    Check(after(1048, true) == std::pair(255, 204) && !off, "until the game has ended the charge");
}

}  // namespace

int main() {
    ItRemembersTheBreak();
    WithTheGripHeld();
    WithTheTriggerAlone();
    TheGripMayOpenMeanwhile();
    ALostTriggerIsNoRelease();
    OneLostPictureIsEnough();
    AFingerThatOpenedFirst();
    HalfACharge();
    WithTheOtherHandOnIt();
}
