#pragma once

// The part of the game that throws a hand grenade, as its attack plugin does it. The states are those of core/gun_feel.h.
// Read in the executable: aim and fire are asked as held inputs each update (0xFA6DC0, 0xFA6FB0). Aiming takes fire to state 5
// (0x11358B0, 0x1135570). There the end of the aim goes to 2, and the end of fire goes to 6 (0x1131630, 0x1131A10, 0x11317D0).
// State 6 lets go at a mark of its animation (0x1133090). There the weapon's data decides whether the aim is asked for again
// (0x1FF42B0), so this one always asks.
// Both inputs down before either was held for brace_ms is the game's gesture to brace, and it puts the weapon away (0xFC2800,
// 0xFABAB0). The time is an option: 9 frames of a sixtieth by default and 15 at the most. Fire alone, without an aim, also
// puts it away, to take the strap. His session of 2026-12-21, 22:50: seven swings with fire 31 to 63 ms after the aim went
// 4, 2, 0 and back to 2 some 1.6 s later, with nothing created.
// Seen in simulator run S018, trials 035 and 058: the grenade is created 406 and 437 ms after the first aimed frame
// of the pull, and state 6 lasts past 1078 ms.
#include "body_fixture.h"
#include "core/grenade_state.h"

namespace {

struct NativeGrenade {
    std::uint64_t accepts_ms = 0;    // how long the aim is up before fire counts
    std::uint64_t leaves_ms = 360;   // from state 6 to the grenade in the air
    std::uint64_t ends_ms = 1100;    // from state 6 to the next grenade
    // The aim is past its limits from the body: no fire is taken, and one taken goes back to the aim (0xFA9960, 0xFA4210).
    // The mod opens the limits while a velocity of the hand waits for the throw.
    bool outside = false, opened = false;
    std::uint64_t brace_ms = 0, away_ms = 1600;  // no gesture in the tests of the standard mode, which keeps its timing
    bool straps = false;
    int state = 2, created = 0, cancelled = 0, put_away = 0;
    std::uint64_t since = 0, created_at = 0;
    bool gone = false;
    std::optional<std::uint64_t> aim_down, fire_down;  // since the update that first saw each input

    void Update(std::uint64_t now, bool aim, bool fire) {
        const auto enter = [&](int next) {
            state = next;
            since = now;
        };
        if (!aim) aim_down.reset();
        else if (!aim_down) aim_down = now;
        if (!fire) fire_down.reset();
        else if (!fire_down) fire_down = now;
        if (state == 0) {
            if (now - since >= away_ms) enter(2);
            return;
        }
        const bool brace = aim && fire && now - *aim_down < brace_ms && now - *fire_down < brace_ms;
        if (brace || (straps && fire && !aim && state == 2)) {
            enter(0);
            ++put_away;
            return;
        }
        const bool refused = outside && !opened;
        fire = fire && aim && !refused;
        if (state == 2) {
            if (aim) enter(4);
        } else if (state == 4) {
            if (!aim) enter(2);
            else if (fire && now - since >= accepts_ms) enter(5);
        } else if (state == 5) {
            if (!aim) enter(2), ++cancelled;
            else if (refused) enter(4);
            else if (!fire) enter(6), gone = false;
        } else if (state == 6) {
            if (!gone && !aim) {
                enter(2);
                ++cancelled;
            } else if (!gone && now - since >= leaves_ms) {
                gone = true;
                ++created;
                created_at = now;
            } else if (now - since >= ends_ms) enter(aim ? 4 : 2);
        }
    }
};

// The in-game session with a grenade out: the headset's frames, the game's updates, and the reply that arm_probe.cpp makes.
struct Session {
    Game game;
    NativeGrenade native;
    xr::BodyFeed feed{[this](const std::string& request) { return Reply(request); }};
    xr::ControllerFrame hands;
    unsigned model = 78, tick_ms = 32;  // his session drew 30 frames a second
    int fps = 72;
    bool known = true;                  // false while the reply has no grenade
    std::string extra;                  // more of the reply
    double clock = 1000;
    float look = 0;                     // the sine of half the angle to the left that the head is turned
    std::uint64_t updated = 0, aimed = 0, fired = 0;  // when the pad last had each trigger down

    Session(bool immersive, int frames, unsigned game_ms) : tick_ms(game_ms), fps(frames) {
        hands.focused = hands.input.right.active = true;
        hands.pose.right.grip = {true, true, {{}, {.1f, 1.4f, -.3f}}};
        game.armed = true;
        feed.SetImmersiveGrenades(immersive);
        if (immersive) native.brace_ms = 250, native.straps = true;
        std::string why;
        Check(feed.Begin(Now(), 60000, why), "begin with a grenade");
        For(100);
    }
    std::string Reply(const std::string& request) {
        const auto state = static_cast<std::uint8_t>(native.state);
        if (request.starts_with("arms sample")) native.opened = request.find(" swing ") != std::string::npos;
        const auto flag = [](const char* name, bool on) { return std::string(", \"") + name + "\": " + (on ? "true" : "false"); };
        game.firearm = extra;
        if (known && (hands.pose.right.grip.tracked || native.opened) && core::GrenadeInHand(state)) {
            game.firearm += ", \"grenade\": " + std::to_string(model) + flag("grenade_swing", request.find(" swing ") != std::string::npos) +
                            flag("grenade_aimed", state == 4) + flag("grenade_throwing", core::GrenadeThrowing(state));
        }
        return game.Reply(request);
    }
    std::uint64_t Now() const { return static_cast<std::uint64_t>(clock); }
    void Step() {
        clock += 1000. / fps;
        const auto now = Now();
        feed.Send(Frame(now, look), hands);
        const auto [aim, fire] = Triggers(game);
        if (aim > 30) aimed = now;
        if (fire > 30) fired = now;
        if (now - updated < tick_ms) return;
        updated = now;
        native.Update(now, aim > 30, fire > 30);
    }
    void For(std::uint64_t ms) {
        for (const auto end = clock + static_cast<double>(ms); clock < end;) Step();
    }
    void Until(int state, std::string_view why) {
        for (const auto end = clock + 2000; native.state != state; Step()) Check(clock < end, why);
    }
    // A stroke of the closed hand at 2.5 m/s that ends with the hand open.
    void Swing(float speed = 2.5f) {
        hands.input.right.squeeze = .9f;
        For(100);
        for (const auto end = clock + 160; clock < end; Step()) hands.pose.right.grip.pose.position.z -= speed / fps;
        hands.pose.right.grip.pose.position.z -= speed / fps;
        hands.input.right.squeeze = 0;
        Step();
    }
    std::string Where(std::string_view what) const {
        return std::string(what) + " at " + std::to_string(fps) + " fps, game tick " + std::to_string(tick_ms) + " ms: state " +
               std::to_string(native.state) + ", created " + std::to_string(native.created) + ", cancelled " +
               std::to_string(native.cancelled) + ", put away " + std::to_string(native.put_away);
    }
};

}  // namespace
