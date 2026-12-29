// A closed hand in front of the mouth, from the controllers to the button that holds the breath.
#include "body_fixture.h"

#include <array>
#include <cmath>

namespace {

constexpr int kBreath = core::kPadRightShoulder;
constexpr core::Vec3 kLips{.02f, -.10f, -.10f};

// What the game does with the one button (0xE86240, 0x102A640, 0x10DEB00): let go within half a second it changes the stance, and
// held for more than 0.4 s it holds the breath and has the player down.
struct Shoulder {
    bool crouched = false, breath = false, down = false;
    unsigned held = 0;
    void Step(bool pressed, unsigned ms, bool open) {
        if (pressed) held = down ? held + ms : 0;
        else if (down && held < 500) crouched = !crouched;
        down = pressed;
        breath = open && down && held > 400;
        if (breath) crouched = true;
    }
};

// How far the left stick of the last pad sample is from its middle, 0 to 1.
float Walked(const Game& game) {
    std::istringstream words(Sent(game, "pad xr"));
    std::string word;
    float x = 0, y = 0;
    for (int count = 1; words >> word; ++count) {
        if (count == 6) x = std::stof(word) / 32767;
        if (count == 7) y = std::stof(word) / 32767;
    }
    return std::hypot(x, y);
}

struct Rig {
    Game game;
    xr::BodyFeed body{game.Ask()};
    xr::ControllerFrame hands;
    core::Pose head{{}, {0, 1.7f, 0}};
    std::uint64_t now = 100;
    unsigned ms = 11;
    bool open = true;  // the game takes the breath here
    std::array<core::Vec3, 2> at{};
    std::array<bool, 2> lost{};
    int all = 0;  // every button since Clear
    Shoulder native;

    explicit Rig(const char* uses = R"(, "hands": ["free", "free"])") {
        game.firearm = uses;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        Away(0);
        Away(1);
        std::string why;
        Check(body.Begin(now, 60000, why), "start in the world");
        For(400);
        Clear();
    }
    void Away(std::size_t side) { at[side] = {side ? .2f : -.2f, -.6f, -.25f}; }
    void Mouth(std::size_t side) { at[side] = {side ? kLips.x : -kLips.x, kLips.y, kLips.z}; }
    float& Grip(std::size_t side) { return side ? hands.input.right.squeeze : hands.input.left.squeeze; }
    float& Trigger(std::size_t side) { return side ? hands.input.right.trigger : hands.input.left.trigger; }
    void Clear() { all = 0; }
    void Walk(float forward) { hands.input.left.stick_y = forward; }
    core::Pose On(core::Vec3 offset) const { return {head.orientation, head.position + core::Rotate(head.orientation, offset)}; }
    bool Step() {
        now += ms;
        for (std::size_t side = 0; side < 2; ++side)
            (side ? hands.pose.right : hands.pose.left).grip = {!lost[side], !lost[side], On(at[side])};
        auto frame = Frame(now);
        for (std::size_t eye = 0; eye < 2; ++eye) {
            const auto pose = On({eye == 0 ? -.03f : .03f, 0, 0});
            frame.views[eye].pose = {{pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w},
                                     {pose.position.x, pose.position.y, pose.position.z}};
        }
        body.SetBreathOpen(open);
        body.SetRun(core::RunWord{false, false, native.crouched});
        body.Send(frame, hands, true);
        all |= Buttons(game);
        native.Step(Buttons(game) & kBreath, ms, open);
        return native.breath;
    }
    bool For(unsigned total) {
        bool held = false;
        for (unsigned t = 0; t < total; t += ms) held = Step();
        return held;
    }
    bool Hold(std::size_t side) {
        Mouth(side);
        For(60);
        Grip(side) = 1;
        return For(750);
    }
};

core::Quat About(core::Vec3 axis, float degrees) {
    const float half = degrees * 3.14159265f / 360, s = std::sin(half);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

void Holds() {
    const std::array heads{core::Pose{{}, {0, 1.7f, 0}}, core::Pose{About({0, 1, 0}, 80), {.2f, 1.7f, .1f}},
                           core::Pose{About({0, 0, 1}, 30), {0, 1.68f, 0}}, core::Pose{About({1, 0, 0}, -45), {0, 1.65f, 0}},
                           core::Pose{About({0, 1, 0}, -60), {0, 1.05f, 0}}};
    for (const auto& head : heads) {
        for (const unsigned ms : {8u, 11u, 14u, 33u}) {
            for (const std::size_t side : {0u, 1u}) {
                Rig rig;
                rig.head = head;
                rig.ms = ms;
                rig.For(600);
                rig.Clear();
                rig.Mouth(side);
                Check(!rig.For(900) && !(rig.all & kBreath), "an open hand at the mouth does nothing");
                rig.Grip(side) = 1;
                Check(rig.For(8000), "closed there it holds the breath, turned, tilted or crouched");
                Check(Triggers(rig.game) == std::pair(0, 0), "and pulls no trigger");
                rig.Grip(side) = 0;
                Check(!rig.Step() && !rig.For(500), "opened it lets go at once");
                Check(rig.Hold(side), "and again");
                rig.Away(side);
                Check(!rig.Step() && !rig.For(500), "a fist that goes away lets go too");
            }
        }
    }
}

void SlowGrip() {
    for (const std::size_t side : {0u, 1u}) {
        Rig rig;
        rig.Hold(side);
        int changes = 0;
        bool held = true;
        for (float grip = 1; grip > 0; grip -= .01f) {
            rig.Grip(side) = grip + (static_cast<int>(grip * 100) % 2 ? .02f : -.02f);  // a finger that shakes
            const bool now = rig.Step();
            changes += now != held;
            held = now;
        }
        Check(!held && changes == 1, "a grip that opens slowly lets go once, with no flicker");
        rig.Grip(side) = .5f;
        Check(!rig.For(300), "half closed is not closed");
        rig.Grip(side) = .3f;
        rig.For(50);
        rig.Grip(side) = .61f;
        Check(rig.For(600), "a new close holds again");
        rig.Grip(side) = .45f;
        Check(rig.For(3000), "and a tired finger that gives a little keeps it");
    }
}

void Interruptions() {
    for (const std::size_t side : {0u, 1u}) {
        Rig rig;
        rig.Hold(side);
        rig.lost[side] = true;
        rig.For(100);
        rig.lost[side] = false;
        Check(rig.For(100), "a hand hidden from the cameras for a tenth of a second keeps the breath");
        rig.lost[side] = true;
        Check(!rig.For(230) && !rig.For(5000), "a lost hand lets go soon and never stays down");
        rig.lost[side] = false;
        Check(!rig.For(500), "one that comes back closed holds nothing until it opens");

        for (int kind = 0; kind < 6; ++kind) {
            Rig stop;
            stop.Hold(side);
            if (kind == 0) stop.body.Hold(true);           // the mod's panel
            if (kind == 1) stop.hands.focused = false;     // the headset's menu
            if (kind == 2) stop.open = false;              // the game stops taking it
            if (kind == 3) stop.game.armed = true;         // a weapon comes out
            if (kind == 4) stop.game.vehicle = true;       // a seat
            if (kind == 5) { stop.body.Hold(true); stop.hands.focused = false; }
            stop.For(60);
            Check(!stop.Step(), "it lets go in the middle / " + std::to_string(kind));
            stop.body.Hold(false);
            stop.hands.focused = stop.open = true;
            stop.game.armed = false;
            stop.game.vehicle = false;
            Check(!stop.For(400), "and does not press by itself afterwards / " + std::to_string(kind));
        }
    }
}

void OtherPlaces() {
    struct Place { const char* name; core::Vec3 at; };
    constexpr std::array places{Place{"ear", {.14f, -.04f, .07f}}, Place{"shoulder", {.2f, -.2f, .1f}}, Place{"magazine", {.2f, -.75f, -.05f}},
                                Place{"grenade", {.12f, -.4f, -.15f}}, Place{"sight", {.05f, -.03f, -.35f}},
                                Place{"watch", {.09f, 0, -.48f}}, Place{"chest", {0, -.35f, -.2f}}};
    for (const auto& place : places) {
        for (const std::size_t side : {0u, 1u}) {
            Rig rig;
            rig.at[side] = {side ? place.at.x : -place.at.x, place.at.y, place.at.z};
            rig.For(300);
            rig.Grip(side) = 1;
            rig.For(600);
            Check(!(rig.all & kBreath), std::string("closing the hand elsewhere holds nothing / ") + place.name);
            for (int step = 0; step <= 20; ++step) {  // on its way across the face, still closed
                const float t = step / 20.f;
                rig.at[side] = rig.at[side] + (core::Vec3{side ? kLips.x : -kLips.x, kLips.y, kLips.z} - rig.at[side]) * t;
                rig.Step();
            }
            rig.For(600);
            Check(!(rig.all & kBreath), std::string("nor does a closed hand that comes from there / ") + place.name);
        }
    }
}

void HeldThings() {
    for (const auto* uses : {R"(, "hands": ["cargo", "cargo"])", R"(, "hands": ["strap", "strap"])", R"(, "hands": ["busy", "busy"])",
                             R"(, "hands": ["unknown", "unknown"])", ""}) {
        for (const std::size_t side : {0u, 1u}) Check(!Rig(uses).Hold(side), "a hand that holds something, or may, holds no breath");
    }
    for (const std::size_t side : {0u, 1u}) {
        Rig cargo;
        cargo.game.nearby = "[true, true]";
        cargo.For(50);
        Check(!cargo.Hold(side), "a piece near the hand is what the grip takes");
        Rig armed;
        armed.game.armed = true;
        armed.For(50);
        Check(!armed.Hold(side), "nor with a weapon out");
        Rig closed;
        closed.open = false;
        closed.For(50);
        Check(!closed.Hold(side) && !(closed.all & kBreath), "where the game does not take the breath, the stick is not pressed");
        Rig other;  // the other hand rests closed at the hip
        other.Grip(1 - side) = 1;
        other.For(50);
        Check(other.Hold(side) && Triggers(other.game) == std::pair(0, 0), "two closed hands do not become the two triggers");
    }
}

// Two hands that close together before the mouth are his guard (core/forearm_guard.h). A second fist that comes up late is none.
void TwoHands() {
    const auto beside = [](Rig& rig, std::size_t side) { rig.at[side] = {side ? .10f : -.10f, -.14f, -.14f}; };
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        for (const std::size_t side : {0u, 1u}) {
            Rig both;
            both.ms = ms;
            both.Mouth(side);
            beside(both, 1 - side);
            both.For(300);
            both.Grip(side) = both.Grip(1 - side) = 1;
            Check(!both.For(1500) && !(both.all & kBreath), "two hands that close by the mouth hold no breath");
            both.Away(1 - side);
            Check(!both.For(1500) && !(both.all & kBreath), "nor when one of them goes and the other stays closed");
            both.Grip(side) = 0;
            both.For(60);
            both.Grip(side) = 1;
            Check(both.For(900), "a new close of that one alone does");

            for (const unsigned later : {60u, 150u, 300u}) {
                Rig second;
                second.ms = ms;
                second.Mouth(side);
                second.For(100);
                second.Grip(side) = 1;
                second.For(later);
                beside(second, 1 - side);
                second.Grip(1 - side) = 1;
                Check(!second.For(1500), "a second fist right after the first makes it a guard / " + std::to_string(later));
                Check(!second.native.crouched, "and the player still stands / " + std::to_string(later));
            }
            Rig open;
            open.ms = ms;
            open.Hold(side);
            beside(open, 1 - side);
            Check(open.For(900), "an open hand that comes up later leaves the breath alone");
            open.Grip(1 - side) = 1;
            Check(open.For(900), "and so does its fist, once the breath is held");
        }
    }
}

// He creeps with the breath held, as in the game. The stick's click is the run's button and is none of this.
void Walking() {
    for (const bool crouched : {false, true}) {
        for (const std::size_t side : {0u, 1u}) {
            for (const float push : {.3f, .5f, 1.f}) {
                Rig rig;
                rig.native.crouched = crouched;
                rig.Walk(push);
                rig.For(300);
                Check(rig.Hold(side) && Walked(rig.game) > .2f, "a walking player holds the breath and walks on");
                rig.Walk(0);
                Check(rig.For(300), "and keeps it as he stops");
                rig.Walk(1);
                Check(rig.For(300) && Walked(rig.game) > .9f, "and as he starts");
                Check(!(rig.all & core::kPadLeftStick), "with no run");
            }
        }
    }
}

// Whatever the stance was before, it is that afterwards, and a hand that closes for a moment is no crouch.
void Stance() {
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        for (const bool crouched : {false, true}) {
            for (const unsigned total : {30u, 200u, 350u, 450u, 600u, 700u, 3000u}) {
                Rig rig;
                rig.ms = ms;
                rig.native.crouched = crouched;
                rig.Mouth(1);
                rig.For(100);
                rig.Grip(1) = 1;
                rig.For(total);
                rig.Grip(1) = 0;
                rig.For(1500);
                Check(rig.native.crouched == crouched, "the player is as before / closed for " + std::to_string(total) + " ms at " + std::to_string(ms));
                rig.Clear();
                rig.For(3000);
                Check(!(rig.all & kBreath), "and the button rests");
            }
        }
        for (const unsigned gap : {30u, 150u, 250u, 330u, 400u, 800u}) {
            Rig twice;
            twice.ms = ms;
            twice.Hold(0);
            twice.Grip(0) = 0;
            twice.For(gap);
            twice.Grip(0) = 1;
            Check(twice.For(900), "a second breath soon after the first / " + std::to_string(gap));
            twice.Grip(0) = 0;
            twice.For(1500);
            Check(!twice.native.crouched, "and he stands after it / " + std::to_string(gap));
        }
    }
    Rig ducked;  // the head went down meanwhile
    ducked.Hold(0);
    ducked.head.position.y = 1.2f;
    ducked.For(1000);
    ducked.Grip(0) = 0;
    ducked.For(2000);
    Check(ducked.native.crouched, "a player who crouched in the room meanwhile stays down");
}

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_breath.inl"

void HisSession() {
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        Rig rig;
        rig.ms = ms;
        rig.native.crouched = true;
        rig.at[1] = {.02f, -.126f, -.064f};
        int held = 0;
        const auto began = rig.now;
        for (const auto& frame : kSession) {
            rig.hands.input.left.stick_x = frame.x / 100.f;
            rig.hands.input.left.stick_y = frame.y / 100.f;
            rig.Grip(1) = frame.grip / 100.f;
            while (rig.now - began < static_cast<unsigned>(frame.ms)) {
                if (rig.Step()) held += ms;
            }
        }
        Check(held > 1350 && held < 1650, "his closed hand holds the breath from the game's 0.4 s on, for " + std::to_string(held) + " ms");
        Check(!(rig.all & (core::kPadLeftStick | core::kPadLeftShoulder)) && rig.native.crouched, "with no run, no other button, and still crouched");
        Check(!rig.For(500), "and opening the hand lets go");
    }
}
#endif

// A whole fist: the index finger pulls the trigger a little before the grip closes, and the game puts that hand on its strap.
void WholeFist() {
    for (const std::size_t side : {0u, 1u}) {
        Rig rig;
        rig.Mouth(side);
        rig.For(100);
        rig.Trigger(side) = 1;
        rig.game.firearm = side ? R"(, "hands": ["free", "strap"])" : R"(, "hands": ["strap", "free"])";
        rig.For(150);
        Check(!(rig.all & kBreath), "the trigger alone is not a closed hand");
        rig.Grip(side) = 1;
        Check(rig.For(3000), "a fist that starts with the index finger holds the breath");
        Check(Triggers(rig.game) == std::pair(0, 0), "and does not pull at the strap meanwhile");
        rig.Grip(side) = 0;
        Check(!rig.Step(), "opened it lets go");

        Rig taken;  // a hand that takes something there is no fist
        taken.Mouth(side);
        taken.For(100);
        taken.game.firearm = side ? R"(, "hands": ["free", "cargo"])" : R"(, "hands": ["cargo", "free"])";
        taken.For(100);
        taken.Grip(side) = 1;
        Check(!taken.For(500), "what the hand took at the mouth is not breath");
    }
}

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
    HisSession();
#endif
    WholeFist();
    Walking();
    Stance();
    Holds();
    SlowGrip();
    Interruptions();
    OtherPlaces();
    HeldThings();
    TwoHands();
}
