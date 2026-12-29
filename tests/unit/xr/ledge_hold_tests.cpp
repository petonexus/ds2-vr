// A hand on the edge that the game offers to climb: what the pad and the arms get for it, and what they no longer get.
#include "vehicle_player.h"

#include <functional>

namespace {

constexpr auto offered = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.45,1,0,0], "ledge_climb": false, "bare": true})";
constexpr auto climbing = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.45,1,0,0], "ledge_climb": true, "bare": false})";
constexpr auto armed = R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.45,1,0,0], "ledge_climb": false, "bare": false})";
constexpr auto grenade = R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.45,1,0,0], "ledge_climb": false, "grenade": 401, "grenade_swing": false, "grenade_aimed": false, "grenade_throwing": false, "bare": false})";
constexpr auto pistol = R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.45,1,0,0], "ledge_climb": false, "firearm": 12, "sight": false, "long_gun": false, "launcher": false, "bare": false})";
constexpr auto rifle = R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.80,1,0,0], "ledge_climb": false, "firearm": 34, "sight": false, "long_gun": true, "launcher": false, "bare": false})";
constexpr auto spent = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "grenades_spent": true, "bare": true})";
constexpr auto cargo_near = R"({"ok": true, "near": [false, true], "weapon": false, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.45,1,0,0], "ledge_climb": false, "bare": true})";

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ledge hold: %s\n", why);
    ++failures;
}

struct Climber : Player {
    std::array<core::Pose*, 2> hand{&hands.pose.left.grip.pose, &hands.pose.right.grip.pose};
    std::array<xr::HandInput*, 2> input{&hands.input.left, &hands.input.right};
    unsigned x_frames = 0, away_frames = 0, trigger_frames = 0, aim_frames = 0, other_buttons = 0;

    explicit Climber(const char* reply = offered) : Player(walking) { For(200, reply); }
    void For(int ms, const char* reply) { for (int at = 0; at < ms; at += 16) Frame(reply); }
    void Frame(const char* reply) {
        Send(reply);
        std::istringstream fields(pad);
        std::string word;
        for (int i = 0; i < 9; ++i) fields >> word;  // pad xr sample 3 <tick> and both sticks
        int buttons = 0, left = 0, right = 0;
        fields >> buttons >> left >> right;
        x_frames += (buttons & core::kPadX) != 0;
        away_frames += (buttons & core::kPadRight) != 0;
        other_buttons += (buttons & ~(core::kPadX | core::kPadRight)) != 0;
        trigger_frames += left > 0 || right > 0;
        aim_frames += left > 0 && !right;
    }
    void Down(std::size_t side, float metres, const char* reply) {
        for (int i = 0; i < 12; ++i) hand[side]->position.y -= metres / 12, Frame(reply);
    }
    std::optional<core::EdgeGlow> Glow() const {  // the brighter one
        const auto left = feed.edge_glow(0), right = feed.edge_glow(1);
        return !left || (right && right->light > left->light) ? right : left;
    }
    unsigned On() const {
        const auto at = arms.find(" bars ");
        return at == std::string::npos ? 0 : static_cast<unsigned>(arms[at + 6] - '0');
    }
};

void ThePull() {
    for (const std::size_t side : {0u, 1u}) {
        Climber c;
        Check(!c.On() && !c.x_frames, "open hands before an edge do nothing");
        c.input[side]->squeeze = 1;
        c.Frame(offered);
        const auto ticks = c.feed.TakeTicks();
        Check((side ? ticks.right : ticks.left).ms > 0 && (side ? ticks.left : ticks.right).ms == 0, "the hand feels the edge");
        c.For(400, offered);
        Check(c.On() == 1u << side, "it is drawn on the edge");
        Check(!c.x_frames, "and climbs nothing by holding it");
        c.Down(side, .20f, offered);
        c.For(300, offered);
        Check(c.x_frames >= 5 && c.x_frames <= 10, "the pull presses the game's own button for a moment");
        c.For(200, climbing);
        Check(c.On() == 1u << side, "the hand stays on the edge while he goes up");
        c.input[side]->squeeze = 0;
        c.For(48, walking);
        Check(!c.On(), "and leaves it when it opens");
        Check(!c.other_buttons && !c.trigger_frames, "with no other button or trigger on the way");
    }
}

void TheEdgeLightsUp() {
    Climber c;
    const auto close_by = c.Glow();
    Check(close_by && close_by->light > .9f && core::Length(close_by->along - core::Vec3{1, 0, 0}) < .001f, "an open hand at an edge lights it up");
    auto& hand = c.hand[1]->position;
    const auto at = hand;
    c.hand[0]->position = {-.3f, 1.1f, -.15f};
    hand.z += .25f;
    c.For(400, offered);
    Check(!c.Glow() || c.Glow()->light < close_by->light, "a hand farther off sees less of it, or nothing");
    hand = at;
    c.For(200, offered);
    // The player looks from anywhere in the room: the light stays on the hand's side of the same place in it.
    const auto seen = c.feed.TrackedGlows({{}, {c.lean, 1.7f, c.depth}});
    Check(seen[1] && core::Length(seen[1]->at - hand) < .25f, "the light stands in the room beside the hand");
    Check(c.Glow().has_value(), "it comes back with the hand");
    c.input[1]->squeeze = 1;
    c.For(400, offered);
    Check(!c.feed.edge_glow(1), "a hand on the edge needs no light");
    c.input[1]->squeeze = 0;
    c.For(1500, walking);
    Check(!c.Glow(), "and where the game climbs nothing there is none");
}

// "The light only comes up for one hand": each has its own, and the free one goes on seeing where to take hold while the other holds.
void EachHandHasItsLight() {
    Climber c;
    c.For(200, offered);
    for (const std::size_t side : {0u, 1u}) {
        const auto glow = c.feed.edge_glow(side);
        Check(glow && glow->light > .9f && std::abs(glow->at.x - c.hand[side]->position.x) < .25f, "each open hand has a light before it");
    }
    Check(c.feed.edge_glow(1)->at.x - c.feed.edge_glow(0)->at.x > .2f, "in two places");
    for (const std::size_t holds : {0u, 1u}) {
        Climber one;
        one.input[holds]->squeeze = 1;
        one.For(600, offered);
        Check(one.On() == 1u << holds && !one.feed.edge_glow(holds), "the hand that holds has none");
        const auto free = one.feed.edge_glow(1 - holds);
        Check(free && free->light > .9f, "the free one keeps its own");
        one.input[1 - holds]->squeeze = 1;
        one.For(400, offered);
        Check(one.On() == 3 && !one.Glow(), "until it holds too");
    }
}

// "It comes up and then goes out, because I turn my wrist up as if to read the watch." At an edge that hand's watch waits.
void TheWatchWaits() {
    constexpr auto rock = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.60,1,0,0], "ledge_climb": false, "bare": true})";
    Climber c(rock);
    const auto left = [&](core::Vec3 from_eyes) { c.hand[0]->position = core::Vec3{c.lean, 1.7f, c.depth} + from_eyes; };
    c.hand[1]->position = {.2f, .95f, 0};
    left({-.26f, -.78f, .05f});
    c.For(500, rock);
    Check(!c.feed.left_at_edge(), "a hand that hangs down leaves the watch alone");
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_watch_edge.inl"
#else
    constexpr core::Vec3 kNearEdge[]{{-.20f, -.35f, -.55f}, {-.25f, -.30f, -.50f}};
#endif
    for (const auto at : kNearEdge) {
        left(at);
        c.For(32, rock);
        Check(c.feed.left_at_edge() && c.feed.edge_glow(0), "an edge that the left hand could take comes before its watch");
    }
    c.input[0]->squeeze = 1;
    c.For(600, rock);
    Check(c.On() == 1 && c.feed.left_at_edge(), "and so does one that it holds");
    c.input[0]->squeeze = 0;
    c.For(64, rock);
    left({-.05f, -.25f, -.15f});  // close to the face, short of the rock
    c.For(400, rock);
    Check(!c.feed.left_at_edge(), "he reads it by bringing it closer than the rock");
    left({-.16f, -.35f, -.55f});
    c.For(1500, walking);
    Check(!c.feed.left_at_edge(), "and anywhere else as ever");
}

// "Now and then this light goes away a little." The game takes its offer back for moments, and his hand went back and forth over the
// 30 cm ahead of him from where it could take the edge.
void TheLightDoesNotBlink() {
    constexpr auto kept = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.45,1,0,0], "ledge_climb": false, "ledge_offered": false, "bare": true})";
    Climber c;
    for (int i = 0; i < 6; ++i) {
        c.For(900, kept);
        Check(c.feed.edge_glow(0) && c.feed.edge_glow(1) && c.Glow()->light > .9f, "it stays on where the edge was a moment ago");
        c.For(100, offered);
    }
    c.For(600, kept);
    c.input[1]->squeeze = 1;
    c.For(64, kept);
    Check(c.On() == 2, "and a hand that closes on what it sees has it");
    c.Down(1, .20f, kept);
    Check(!c.x_frames, "nothing is pressed before the game offers it again");
    c.For(200, offered);
    Check(c.x_frames >= 5 && c.x_frames <= 10, "then the pull climbs");

    Climber b;
    auto& hand = b.hand[1]->position;
    constexpr auto distant = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "ledge": [0.2,-0.35,-0.70,1,0,0], "ledge_climb": false, "bare": true})";
    b.For(400, distant);
    float last = -1, least = 1, jump = 0;
    for (int i = 0; i < 240; ++i) {
        hand = {.2f, 1.35f, -.30f - .04f * std::sin(static_cast<float>(i) * .12f)};  // the eyes are at zero
        b.Frame(distant);
        const auto glow = b.feed.edge_glow(1);
        const float light = glow ? glow->light : 0;
        if (i > 20) least = std::min(least, light), jump = std::max(jump, std::abs(light - last));
        last = light;
    }
    Check(least > .15f && jump < .15f, "a hand at the end of its reach sees it dim, and not go out");

    Climber leaves;
    leaves.For(200, offered);
    const auto before = leaves.Glow()->light;
    leaves.Frame(walking);
    Check(leaves.Glow() && leaves.Glow()->light > .8f * before, "it goes out softly");
    leaves.For(500, walking);
    Check(!leaves.Glow(), "and it does go out");
}

void AWholeFistOnTheEdge() {
    Climber c;
    c.input[0]->squeeze = c.input[0]->trigger = c.input[1]->squeeze = c.input[1]->trigger = 1;
    c.Frame(offered);
    c.trigger_frames = 0;
    c.For(300, offered);
    Check(c.On() == 3 && !c.trigger_frames, "fingers on the edge brace nobody and pull no strap");
}

// "An edge always lights up, whatever is equipped", and the hand that closes on it puts the thing away, holds and climbs.
void WithSomethingOut() {
    for (const auto* out : {armed, grenade, pistol}) for (const std::size_t side : {0u, 1u}) for (const bool both : {false, true}) {
        Climber c(out);
        c.feed.SetClimbWithBoth(both);
        c.feed.SetImmersiveGrenades(true);
        c.For(200, out);
        Check(c.Glow() && c.Glow()->light > .9f, "the edge lights up with something in the hand");
        Check(!c.away_frames && !c.x_frames, "and an open hand puts nothing away");
        for (const float grip : {.3f, .5f, .62f, .64f, .9f}) c.input[side]->squeeze = grip, c.Frame(out);  // as his grip closes
        if (both) c.input[1 - side]->squeeze = 1;
        c.For(32, out);
        Check(c.On() == (both || !side ? 1u : 0u) && !c.away_frames, "the empty hand has the edge, the other glove is on the gun, and nothing goes away yet");
        const auto pulls = [&](std::size_t hand) { c.Down(hand, .20f, out); };
        pulls(side);
        if (both) pulls(1 - side);
        c.For(300, out);
        Check(c.On() == (both ? 3u : 1u << side), "a pull says that it wants the edge");
        Check(c.away_frames >= 5 && c.away_frames <= 9, "the button that puts it away goes down once, for a moment");
        Check(!c.trigger_frames, "a hand on an edge neither aims nor throws");
        Check(!c.x_frames && c.On(), "and the pull waits");
        c.For(400, offered);
        Check(c.x_frames >= 5 && c.x_frames <= 10, "for the climb, once the hands are empty");
        Check(!c.other_buttons && c.away_frames <= 9 && !c.trigger_frames, "with nothing else pressed");
    }
    Climber aims(pistol);  // the gun is up and aimed when its hand comes to the edge
    aims.hand[1]->position = {.2f, 1.6f, -.40f};
    aims.For(48, pistol);
    aims.input[1]->squeeze = 1;
    aims.For(200, pistol);
    Check(aims.trigger_frames > 5, "a grip away from the edge aims");
    aims.hand[1]->position = {.2f, 1.35f, -.40f};
    aims.For(400, pistol);
    Check(!aims.On() && !aims.away_frames, "and goes on with that beside the edge");
}

// The rifle hangs from the right hand, and the left one reaches out beside it for an edge that is 40 cm farther.
void BesideARifle() {
    const auto ready = [](Climber& c, core::Vec3 left) {
        c.hand[0]->position = left;
        c.hand[1]->position = {.24f, 1.25f, -.20f};
        c.hand[1]->orientation = {.70710678f, 0, 0, .70710678f};  // its barrel points ahead
        c.For(400, rifle);
    };
    Climber reaches(rifle);
    ready(reaches, {-.20f, 1.50f, -.45f});
    const auto glow = reaches.Glow();
    Check(glow && glow->light > .3f && glow->at.x < 0, "the edge lights up for the empty hand");
    reaches.input[0]->squeeze = 1;
    reaches.For(64, rifle);
    Check(reaches.On() == 1, "which takes it from there");
    reaches.For(1000, rifle);
    Check(reaches.On() == 1 && !reaches.away_frames && !reaches.trigger_frames, "and rests there with the rifle still out");
    reaches.Down(0, .20f, rifle);
    reaches.For(100, rifle);
    Check(reaches.away_frames >= 5, "until it pulls");
    reaches.For(300, offered);
    Check(reaches.x_frames >= 5, "for the climb");

    // A whole fist on the rock is no trigger either.
    Climber fist(rifle);
    ready(fist, {-.20f, 1.50f, -.45f});
    fist.input[0]->squeeze = fist.input[0]->trigger = 1;
    fist.For(400, rifle);
    Check(fist.On() == 1 && !fist.trigger_frames && !fist.away_frames, "with every finger closed it rests there and aims nothing");

    // The other thing that a closed left hand does with a gun out: a tap of Y beside it.
    Climber changes(rifle);
    ready(changes, {-.20f, 1.50f, -.45f});
    changes.input[0]->squeeze = 1;
    changes.For(100, rifle);
    changes.input[0]->secondary = true;
    changes.For(80, rifle);
    changes.input[0]->secondary = false;
    changes.For(400, rifle);
    const auto once = changes.away_frames;
    Check(once >= 5 && once <= 16, "a tap of Y is one press of the game's button, as anywhere else");

    Climber carries(rifle);
    ready(carries, {-.25f, 1.05f, -.10f});
    carries.hand[1]->position = {.20f, 1.40f, -.45f};
    carries.For(64, rifle);
    const auto faint = carries.feed.edge_glow(1);
    Check(faint && faint->light > .05f && faint->light < .3f, "it lights up faintly for the hand with the rifle");

    Climber supports(rifle);
    ready(supports, {.22f, 1.28f, -.52f});  // on the fore-end, over the rock
    supports.input[0]->squeeze = 1;
    supports.For(300, rifle);
    Check(!supports.On() && !supports.away_frames && !supports.x_frames, "a hand that closes on the fore-end holds the rifle");
}

// The hand comes down from the edge to where a box lies. It has the edge, so the box is nothing to it until it opens.
void PastABox() {
    Climber c;
    c.feed.SetClimbWithBoth(true);
    c.input[0]->squeeze = c.input[1]->squeeze = 1;
    c.For(64, offered);
    c.Down(1, .20f, cargo_near);
    c.For(600, cargo_near);
    Check(c.On() == 3 && !c.x_frames, "a hand that has pulled keeps the edge beside a box, and waits for the other one");
    c.Down(0, .20f, cargo_near);
    c.For(200, cargo_near);
    Check(c.x_frames >= 5, "and both climb");
}

// The gun lies on the rock and he squeezes to aim over it.
void TheSqueezeIsAnAim() {
    for (const auto* out : {pistol, grenade}) {
        Climber c(out);
        c.For(64, out);
        c.input[1]->squeeze = 1;
        c.For(256, out);
        Check(!c.aim_frames && !c.On(), "for a quarter of a second nobody knows");
        c.For(160, out);
        Check(c.aim_frames >= 3, "then it is the aim that it always was");
        c.For(1000, out);
        Check(c.aim_frames > 60 && !c.away_frames && !c.x_frames && !c.On(), "and stays that");
    }
    Climber fires(pistol);  // the finger closes with the hand
    fires.For(64, pistol);
    fires.input[1]->squeeze = fires.input[1]->trigger = 1;
    fires.For(256, pistol);
    Check(!fires.trigger_frames, "no shot goes into the rock meanwhile");
    fires.For(200, pistol);
    Check(fires.trigger_frames >= 5 && !fires.away_frames, "and the trigger counts afterwards without a second pull");
}

// The cord is out after a rifle. The left hand closes on its other end, which the game has on the left trigger, beside an edge.
void TheCordBesideAnEdge() {
    constexpr auto cord = R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.80,1,0,0], "ledge_climb": false, "cord": true, "bare": false})";
    constexpr auto pulled = R"({"ok": true, "near": [false, false], "weapon": true, "aim": true, "vehicle": false, "ledge": [0,-0.35,-0.80,1,0,0], "ledge_climb": false, "cord": true, "bare": false})";
    Climber c(rifle);
    c.hand[0]->position = {-.25f, 1.45f, -.40f};
    c.hand[1]->position = {.20f, 1.30f, -.30f};
    c.For(200, cord);
    c.input[0]->squeeze = 1;
    c.For(32, cord);
    c.aim_frames = 0;
    c.For(320, pulled);
    Check(!c.On() && c.aim_frames >= 18 && !c.away_frames, "the hand has the cord and pulls it tight, not the edge");
}

// The open hand with the gun rests at the lit edge, and one finger pulls the trigger. That alone brings up the aim and then the shot.
void TheFingerAlone() {
    constexpr auto sighted = R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "ledge": [0,-0.35,-0.45,1,0,0], "ledge_climb": false, "firearm": 12, "sight": true, "long_gun": false, "launcher": false, "bare": false})";
    constexpr auto open_ground = R"({"ok": true, "near": [false, false], "weapon": true, "aim": false, "vehicle": false, "firearm": 12, "sight": false, "long_gun": false, "launcher": false, "bare": false})";
    Climber c(pistol);
    c.For(1000, pistol);
    c.input[1]->trigger = 1;
    c.For(64, pistol);
    Check(!c.trigger_frames, "a hand that closes whole may still follow the finger");
    c.For(96, pistol);
    Check(c.aim_frames >= 3, "a finger that stays alone aims");
    const auto aims = c.trigger_frames;
    c.For(320, sighted);
    Check(c.trigger_frames - aims >= 18 && c.trigger_frames - aims > c.aim_frames, "and shoots");

    // One that was pulled in the open and came to nothing. The hand passes an edge with the finger still down.
    Climber passes(open_ground);
    passes.input[1]->trigger = 1;
    passes.For(1200, open_ground);
    passes.trigger_frames = 0;
    passes.For(500, pistol);
    passes.For(500, open_ground);
    Check(!passes.trigger_frames, "an old pull does not come to life beside an edge or after it");
}

// Both hands go up from the belt to an edge over his head. The same throw without an edge is his jump.
void UpToAHighEdge() {
    constexpr auto high = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "ledge": [0,0.30,-0.50,1,0,0], "ledge_climb": false, "bare": true})";
    for (const auto* reply : {high, walking}) {
        Climber c(walking);
        for (auto* hand : c.hand) hand->position = {hand == c.hand[1] ? .2f : -.2f, 1.10f, -.35f};
        c.For(1000, reply);
        c.other_buttons = 0;
        for (int i = 0; i < 14; ++i) {
            for (auto* hand : c.hand) hand->position.y += .86f / 14;
            c.Frame(reply);
        }
        c.For(400, reply);
        Check((c.other_buttons > 0) == (reply == walking), reply == high ? "hands on their way to an edge do not jump" : "hands that go up to nothing do");
        if (reply != high) continue;
        c.input[0]->squeeze = c.input[1]->squeeze = 1;
        c.For(64, high);
        Check(c.On() == 3, "they close on it");
    }
}

// The last grenade is thrown and the game still calls it ready.
void AfterTheLastGrenade() {
    Climber c(walking);
    c.For(400, spent);
    Check(c.away_frames >= 5 && c.away_frames <= 9 && !c.x_frames && !c.other_buttons, "the game is told to put the empty hand down");
    c.For(400, walking);
    Check(c.away_frames <= 9, "once");
}

void WhatIsNoHold() {
    const auto presses = [](const char* reply, const std::function<void(Climber&)>& way = {}) {
        Climber c(reply);
        if (way) way(c);
        c.input[1]->squeeze = 1;
        c.For(64, reply);
        c.Down(1, .25f, reply);
        c.For(200, reply);
        return c.x_frames != 0 || c.On() != 0;
    };
    Check(presses(offered), "the plain pull");
    Check(!presses(walking), "a fist that comes down with nothing to climb");
    Check(!presses(cargo_near), "a hand at a piece of cargo");
    Check(!presses(offered, [](Climber& c) { c.hand[1]->position = {.3f, 1.1f, -.15f}; }), "a hand down at the hip");
    Check(!presses(offered, [](Climber& c) { c.feed.Hold(true); }), "while the panel has the controls");
}

}  // namespace

int main() {
    ThePull();
    TheEdgeLightsUp();
    EachHandHasItsLight();
    TheWatchWaits();
    TheLightDoesNotBlink();
    AWholeFistOnTheEdge();
    WithSomethingOut();
    BesideARifle();
    PastABox();
    TheSqueezeIsAnAim();
    TheFingerAlone();
    TheCordBesideAnEdge();
    UpToAHighEdge();
    AfterTheLastGrenade();
    WhatIsNoHold();
    return failures ? 1 : 0;
}
