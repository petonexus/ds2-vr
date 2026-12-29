#include "core/punch_motion.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>
#include <optional>
#include <string>

#include "core/body_request.h"

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct Attempt {
    core::PunchMotion motion;
    core::Pose head{};
    core::GripSample hands{0};
    std::uint64_t tick = 100;
    std::size_t side = 1;
    float distance = 0;

    bool At(float out, std::uint64_t dt = 20, float across = 0) {
        tick += dt;
        distance = out;
        hands.grips[side] = core::Pose{{}, {(side ? 0.21f : -0.21f) + across, -0.27f, -0.17f - distance + head.position.z}};
        return motion.Press(tick, head, hands);
    }

    void Guard(bool open = true, int wait = 6) {
        hands.grips[1 - side] = core::Pose{{}, {0, -0.48f, -0.2f}};
        if (open) {
            hands.curls[side].grip = 0;
            Check(!At(0), "open hand at the chest");
        }
        hands.curls[side].grip = 1;
        for (int i = 0; i < wait; ++i) Check(!At(0), "waiting must not strike");
    }

    bool Extend(float rate = 0.05f, float across = 0) {
        bool struck = false;
        for (int i = 1; i <= 8; ++i) struck |= At(i * rate, 20, i * across);
        return struck;
    }

    // A fist as a person makes it: the index closes with the other fingers, and nothing waits.
    void Fist(float index = 0.8f) {
        for (auto& curl : hands.curls) curl = {index, 0.9f, 0.5f};
        hands.grips[1 - side] = core::Pose{{}, {0, -0.48f, -0.2f}};
    }

    // The head leans into the blow, or backs away from it, while the hand goes out.
    bool ExtendLeaning(float lean, float rate = 0.05f) {
        bool struck = false;
        for (int i = 1; i <= 8; ++i) {
            head.position.z = -lean * i / 8;
            struck |= At(i * rate);  // the hand travels the same way from the head, and the head carries it
        }
        return struck;
    }
};

void BothSides() {
    for (int side : {0, 1}) {
        Attempt a;
        a.side = side;
        a.Guard();
        Check(a.Extend(), "either hand can start a strike");
        Attempt diagonal;
        diagonal.side = side;
        diagonal.Guard();
        const float outward = side ? 0.024f : -0.024f;
        for (int i = 1; i <= 5; ++i)
            Check(!diagonal.At(i * .04f, 20, i * outward), "a short off-center stroke stays below range");
        Check(diagonal.At(.24f, 20, 6 * outward), "either fist requests the strike at the same stroke length off-center");
        for (int i = 0; i < 32; ++i) a.At(0);
        Check(a.Extend(), "a fist that came back can punch a second time after the cooldown");
        Attempt stay;
        stay.side = side;
        stay.Guard();
        Check(stay.Extend(), "the first of two punches");
        for (int i = 0; i < 32; ++i) stay.At(0.45f);
        bool again = false;
        for (int i = 1; i <= 8; ++i) again |= stay.At(0.45f + i * 0.045f);
        Check(!again, "an arm that stays out starts no new punch");
    }
}

void Reject() {
    Attempt slow;
    slow.Guard();
    for (int i = 1; i <= 20; ++i) Check(!slow.At(i * 0.02f), "a slow reach covers the full distance");
    Attempt cool;
    cool.Guard();
    Check(cool.Extend(), "a first punch");
    for (int i = 0; i < 4; ++i) cool.At(0);
    cool.Guard();
    Check(!cool.Extend(), "no second punch inside the cooldown");
    Attempt lost_time;
    lost_time.Guard();
    Check(!lost_time.At(0, 0) && !lost_time.Extend(), "two copies of the same predicted pose timestamp");
    Attempt released;
    released.Guard();
    released.hands.curls[1].grip = 0.42f;
    Check(!released.Extend(), "a partially opened hand cannot finish the attack");
    Attempt sweep;
    sweep.Guard();
    Check(!sweep.Extend(0.05f, 0.04f), "no sideways swing");
    Attempt jump;
    jump.Guard();
    Check(!jump.At(0.3f, 10) && !jump.Extend(), "no teleport");
    Attempt gap;
    gap.Guard();
    Check(!gap.At(0.02f, 71) && !gap.Extend(), "no gap");
    Attempt lost;
    lost.Guard();
    lost.hands.grips[0].reset();
    Check(!lost.At(0.04f), "both controllers need tracking");
    lost.hands.grips[0] = core::Pose{};
    Check(!lost.Extend(), "regaining tracking cannot complete a punch");
    Attempt invalid;
    invalid.Guard();
    invalid.hands.curls[1].grip = std::numeric_limits<float>::quiet_NaN();
    Check(!invalid.Extend(), "bad hand data");
    Attempt yaw;
    yaw.Guard();
    yaw.head.orientation = {0, 1, 0, 0};
    Check(!yaw.Extend(), "no turn");
}

// Simulate punches and ordinary hand motions that should never trigger a punch.
void Natural() {
    for (int side : {0, 1}) {
        Attempt fist;
        fist.side = side;
        fist.Fist(0.8f);
        Check(!fist.At(0), "a fist at the chest");
        Check(fist.Extend(), "a fist with the index closed strikes, no rest, the other hand closed too");
        Attempt walking;
        walking.side = side;
        walking.Fist(1.0f);
        Check(!walking.At(0) && walking.ExtendLeaning(0.08f), "a lean into the blow does not cancel it");
        Attempt held;
        held.side = side;
        held.Fist();
        for (int i = 0; i < 95; ++i) held.At(0);
        Check(held.Extend(), "a fist held for seconds still punches");
        Attempt hip;
        hip.side = side;
        hip.Fist();
        for (int i = 0; i < 6; ++i) hip.At(0);
        Check(hip.Extend(), "closed since before the guard, a punch from the chest");
        Attempt low;
        low.side = side;
        low.Fist();
        const auto from = core::Vec3{(side ? 0.21f : -0.21f), -0.50f, -0.10f};
        bool struck = false;
        for (int i = 0; i <= 9; ++i) {
            low.tick += 20;
            low.hands.grips[side] = core::Pose{{}, {from.x, from.y + 0.02f * i, from.z - 0.05f * i}};
            struck |= low.motion.Press(low.tick, low.head, low.hands);
        }
        Check(struck, "a fist coming up from the belt, closed all the way, with no pause");
    }
}

void NotAPunch() {
    Attempt reach;
    reach.Fist(0);
    reach.hands.curls[1] = {0, 0.1f, 0};
    Check(!reach.Extend(), "an open hand reaching out is not a fist");
    Attempt mid;
    mid.Fist();
    mid.hands.curls[1] = {0, 0.2f, 0};
    bool closing = false;
    for (int i = 1; i <= 8; ++i) {
        if (i > 6) mid.hands.curls[1] = {0.8f, 0.9f, 0};  // the hand closes only at the end of the reach
        closing |= mid.At(i * 0.05f);
    }
    Check(!closing, "closing the hand at the end of a reach is not a punch");
    Attempt push;
    push.side = 1;
    push.Fist();
    bool both = false;
    for (int i = 1; i <= 8; ++i) {
        push.hands.grips[0] = core::Pose{{}, {-0.21f, -0.27f, -0.17f - i * 0.05f}};
        both |= push.At(i * 0.05f);
    }
    Check(!both, "both hands going out together is a push, not a punch");
    Attempt retreat;
    retreat.Fist();
    retreat.hands.grips[1] = core::Pose{{}, {0.21f, -0.27f, -0.17f}};
    bool backed = false;
    for (int i = 1; i <= 8; ++i) {
        retreat.head.position.z = 0.05f * i;  // the head leaves, the hand stays where it was
        backed |= retreat.motion.Press(retreat.tick += 20, retreat.head, retreat.hands);
    }
    Check(!backed, "a head backing away from a still hand");
    Attempt swing;
    swing.Fist();
    bool pendulum = false;
    for (int i = 1; i <= 20; ++i) pendulum |= swing.At(0.30f * i / 20, 20);  // 30 cm in 400 ms, like an arm while walking
    Check(!pendulum, "an arm swinging while walking");
    Attempt face;
    face.Fist();
    bool visor = false;
    for (int i = 1; i <= 8; ++i) {
        face.tick += 20;
        face.hands.grips[1] = core::Pose{{}, {0.21f - 0.02f * i, -0.27f + 0.04f * i, -0.17f - 0.02f * i}};
        visor |= face.motion.Press(face.tick, face.head, face.hands);
    }
    Check(!visor, "a hand rising to the headset");
    Attempt down;
    down.Fist();
    bool pull = false;
    for (int i = 1; i <= 8; ++i) {
        down.tick += 20;
        down.hands.grips[1] = core::Pose{{}, {0.21f, -0.27f - 0.06f * i, -0.17f - 0.01f * i}};
        pull |= down.motion.Press(down.tick, down.head, down.hands);
    }
    Check(!pull, "a strap pulled down");
}

// A whole punch at the chest's height: 45 cm out in 220 ms, starting and stopping smoothly, seen `rate` times a second.
// Gives the time from the first motion to the strike, or nothing.
struct Punch {
    int rate = 72;
    std::size_t side = 1;
    float reach = .45f, seconds = .22f, low = -.27f, grip = .9f, other = 0;
    float other_grip = .9f;
    bool walks = false;

    std::optional<int> Thrown(core::PunchMotion& motion, std::uint64_t& tick, bool enemy) const {
        const auto start = tick;
        for (int i = -4;; ++i) {
            const float t = static_cast<float>(i) / rate;
            if (t > seconds + .1f) return {};
            const float u = std::clamp(t / seconds, 0.f, 1.f);
            const float out = u * u * u * (10 + u * (6 * u - 15));
            tick = start + static_cast<std::uint64_t>((i + 4) * 1000.f / rate) + 1;
            core::GripSample hands{tick};
            hands.curls[side] = {grip, grip, 0};
            hands.curls[1 - side] = {other_grip, other_grip, 0};
            hands.grips[side] = core::Pose{{}, {side ? .21f : -.21f, low, -.17f - reach * out}};
            hands.grips[1 - side] = core::Pose{{}, {side ? -.21f : .21f, -.27f, -.17f - other * out}};
            if (motion.Press(tick, {}, hands, enemy, {}, walks)) return static_cast<int>(t * 1000);
        }
    }
    std::optional<int> Alone(bool enemy) const {
        core::PunchMotion motion;
        std::uint64_t tick = 5000;
        return Thrown(motion, tick, enemy);
    }
};

void WithAnEnemy() {
    for (const int rate : {30, 36, 45, 60, 72, 80, 90, 120})
        for (const std::size_t side : {0u, 1u}) {
            const Punch punch{.rate = rate, .side = side};
            const auto soon = punch.Alone(true), whole = punch.Alone(false);
            Check(soon && whole, "a natural punch is seen at every frame rate, by either hand");
            if (!soon || !whole) continue;
            Check(*soon <= 120, "before an enemy it counts while the fist still has half of its way to go");
            Check(*soon < *whole || rate <= 36, "and sooner than the whole stroke");
        }
    // Between two of these the game had been told 26 cm into the stroke, and the blow came after the fist.
    const Punch usual{};
    Check(*usual.Alone(true) + 20 <= *usual.Alone(false), "at 72 Hz the button goes down at least 20 ms sooner");

    for (const bool enemy : {false, true}) {
        core::PunchMotion motion;
        std::uint64_t tick = 5000;
        Check(Punch{.side = 1}.Thrown(motion, tick, enemy).has_value(), "the right hand first");
        tick += 100;  // the press of the first is over
        Check(Punch{.side = 0, .seconds = .2f}.Thrown(motion, tick, enemy).has_value() == enemy,
              "the left hand follows at once only against an enemy");
    }
    core::PunchMotion same;
    std::uint64_t tick = 5000;
    Check(Punch{}.Thrown(same, tick, true).has_value(), "one punch");
    tick += 100;
    Check(!Punch{}.Thrown(same, tick, true), "the same hand needs its half second");

    // The first centimetres, long before anybody can tell a punch.
    const auto leaves = [](float grip, float low, float step, int steps = 3) {
        core::PunchMotion motion;
        std::uint64_t now = 100;
        core::GripSample hands{now};
        hands.curls.fill({1, grip, 0});
        const auto at = [&](float out) {
            hands.time = now += 14;
            hands.grips = {core::Pose{{}, {-.21f, low, -.17f - out}}, core::Pose{{}, {.21f, -.27f, -.17f}}};
            motion.Press(now, {}, hands, true);
            return motion.Leaving(now);
        };
        for (int i = 0; i < 10; ++i) Check(!at(0), "a fist on guard is not leaving");
        bool left = false;
        for (int i = 1; i <= steps; ++i) left |= at(step * static_cast<float>(i));
        Check(!motion.Leaving(now + 1), "only the sample it was seen in counts");
        return left;
    };
    Check(leaves(.9f, -.27f, .018f), "five centimetres of a fist that goes out");
    Check(!leaves(.9f, -.27f, .008f, 12), "not a slow one, however far it goes");
    Check(!leaves(.3f, -.27f, .018f), "nor an open hand");
    Check(!leaves(.9f, -.55f, .018f), "nor an arm that swings beside the hip");
}

// The same hands near an enemy, doing something else.
void BesideAnEnemy() {
    Check(!Punch{.grip = .1f}.Alone(true), "an open hand reaching for cargo");
    Check(!Punch{.grip = .5f}.Alone(true), "a hand that is half closed");
    Check(!Punch{.seconds = .9f}.Alone(true), "a slow reach with a closed hand");
    Check(!Punch{.reach = .08f, .seconds = .1f}.Alone(true), "a twitch");
    Check(!Punch{.other = .45f}.Alone(true), "both hands pushing");
    Check(!Punch{.low = -.55f}.Alone(true), "a hand at the hip, with a holster or a hanging arm");
    Check(Punch{.low = -.55f, .walks = true}.Alone(true).has_value(), "but the quick fist of one who runs comes from there");
    Check(!Punch{.seconds = .45f, .low = -.55f, .walks = true}.Alone(true), "not a slow hand");
    Check(!Punch{.low = -.55f, .other = .45f, .walks = true}.Alone(true), "nor both");
    Check(!Punch{.reach = .27f, .seconds = .11f, .other = .15f}.Alone(true), "nor a push with the other hand going along a little");
    Check(Punch{.reach = .27f, .seconds = .11f, .other = .15f, .walks = true}.Alone(true).has_value(), "unless he walks, when the arms are both under way");
    for (const int rate : {30, 72, 120})
        for (const float hertz : {.8f, 1.0f, 1.3f}) {
            core::PunchMotion motion;
            for (int i = 0; i < rate * 6; ++i) {  // arms that swing 30 cm in turn, fists closed, as he walks up to somebody
                const float swing = .15f * std::sin(6.2832f * hertz * i / rate);
                core::GripSample hands{5000 + static_cast<std::uint64_t>(i) * 1000 / rate};
                hands.curls.fill({1, 1, 0});
                hands.grips = {core::Pose{{}, {-.24f, -.45f, -.15f + swing}}, core::Pose{{}, {.24f, -.45f, -.15f - swing}}};
                Check(!motion.Press(hands.time, {}, hands, true), "arms swinging on a walk");
            }
        }
    // The headset loses the hand for some frames of the stroke, or it comes back somewhere else.
    for (const int lost : {2, 4, 6}) {
        core::PunchMotion motion;
        bool struck = false;
        for (int i = 0; i < 16; ++i) {
            core::GripSample hands{5000 + static_cast<std::uint64_t>(i) * 14};
            hands.curls.fill({1, 1, 0});
            hands.grips = {core::Pose{{}, {-.21f, -.27f, -.17f}}, core::Pose{{}, {.21f, -.27f, -.17f - .03f * static_cast<float>(std::max(0, i - 3))}}};
            if (i >= 3 && i < 3 + lost) hands.grips[1].reset();
            struck |= motion.Press(hands.time, {}, hands, true) && i < 3 + lost + 5;
        }
        Check(!struck, "a hand that was lost cannot strike with what is left of the stroke at once");
    }
}

// A stroke that is not a straight one ahead: from one place to another, seen from the head (right, up, back), with a bow
// to one side of it, at an enemy who stands at `enemy`.
struct Stroke {
    core::Vec3 from, to, bow{}, enemy{};
    float seconds = .22f, grip = .9f;
    std::size_t side = 1;
    int rate = 72;
    bool known = true;            // the game says how far the enemy is
    float body = 0;               // degrees the whole body turns to the left while it lasts, hands and head together
    core::Vec3 step{}, other{};   // how far the whole body and the other hand go in that time
    int lost = -1;                // a frame without the hand
    float opens = 9;              // when the hand lets go, in seconds

    std::optional<int> Thrown(core::PunchMotion& motion, std::uint64_t& tick) const {
        const auto start = tick;
        for (int i = -5;; ++i) {
            const float t = static_cast<float>(i) / rate;
            if (t > seconds + .1f) return {};
            const float u = std::clamp(t / seconds, 0.f, 1.f), out = u * u * u * (10 + u * (6 * u - 15));
            const float turned = body * out * 3.14159265f / 180;
            const core::Quat turn{0, std::sin(turned / 2), 0, std::cos(turned / 2)};
            const auto place = [&](core::Vec3 hand) { return core::Rotate(turn, hand) + step * out; };
            tick = start + static_cast<std::uint64_t>((i + 5) * 1000.f / rate) + 1;
            core::GripSample hands{tick};
            const float held = t < opens ? grip : 0;
            hands.curls.fill({held, held, 0});
            const auto fist = place(from + (to - from) * out + bow * (4 * out * (1 - out)));
            if (i != lost) hands.grips[side] = core::Pose{{}, fist};
            const auto rest = place(core::Vec3{side ? -.18f : .18f, -.30f, -.20f} + other * out);
            hands.grips[1 - side] = core::Pose{{}, rest};
            core::PunchMotion::Gaps gaps;
            if (known) {
                gaps[side] = std::hypot(fist.x - enemy.x, fist.z - enemy.z);
                gaps[1 - side] = std::hypot(rest.x - enemy.x, rest.z - enemy.z);
            }
            if (motion.Press(tick, {turn, step * out}, hands, false, gaps)) {
                Check(motion.side() == side, "by the hand that struck");
                return static_cast<int>(t * 1000);
            }
        }
    }
    std::optional<int> Alone() const {
        core::PunchMotion motion;
        std::uint64_t tick = 5000;
        return Thrown(motion, tick);
    }
    Stroke Mirrored() const {
        Stroke m = *this;
        for (auto* v : {&m.from, &m.to, &m.bow, &m.enemy, &m.step, &m.other}) v->x = -v->x;
        m.side = 1 - side;
        m.body = -body;
        return m;
    }
};

// The blows that the straight rule never saw, at an enemy beside him or a little behind.
void AnyWay() {
    const struct {
        const char* what;
        Stroke stroke;
    } blows[] = {
        {"a hook, from the outside in", {{.34f, -.25f, -.22f}, {-.12f, -.20f, -.48f}, {.06f, 0, -.05f}, {-.15f, 0, -.65f}}},
        {"an uppercut", {{.18f, -.46f, -.25f}, {.08f, -.12f, -.46f}, {}, {.05f, 0, -.65f}}},
        {"a stroke across the body", {{.20f, -.27f, -.18f}, {-.38f, -.24f, -.30f}, {0, 0, -.08f}, {-.70f, 0, -.35f}}},
        {"a stroke at somebody straight to the right", {{.22f, -.27f, -.12f}, {.62f, -.22f, -.14f}, {}, {.85f, 0, -.15f}}},
        {"at somebody to the right and a little behind", {{.24f, -.27f, -.08f}, {.60f, -.22f, .16f}, {}, {.80f, 0, .28f}}},
        {"at somebody at half right", {{.21f, -.27f, -.17f}, {.52f, -.20f, -.46f}, {}, {.65f, 0, -.62f}}},
        {"a back hand, out from the other shoulder", {{-.12f, -.24f, -.24f}, {.40f, -.20f, -.38f}, {0, 0, -.06f}, {.70f, 0, -.45f}}},
    };
    for (const auto& blow : blows)
        for (const int rate : {30, 36, 45, 60, 72, 90, 120}) {
            Stroke stroke = blow.stroke;
            stroke.rate = rate;
            for (const auto& s : {stroke, stroke.Mirrored()}) {
                const auto at = s.Alone();
                if (!at) std::printf("%d poses a second, hand %zu\n", rate, s.side);
                Check(at.has_value(), blow.what);
                Check(!at || *at <= 190, "while the fist is still on its way");
                Stroke alone = s;
                alone.known = false;
                Check(rate < 60 || !alone.Alone() || alone.Alone() >= at, "nobody near: only the straight one ahead counts");
                Stroke far = s;
                far.enemy = far.enemy * 3.5f;
                Check(rate < 60 || !far.Alone() || far.Alone() >= at, "nor does anybody out of his reach change that");
            }
        }
    const Stroke right = blows[3].stroke;
    Stroke far = right, alone = right, open = right, half = right, slow = right, both = right, away = right, lost = right;
    far.enemy = {2.2f, 0, -.15f};
    Check(!far.Alone(), "a stroke to the side at nobody");
    alone.known = false;
    Check(!alone.Alone(), "or without the game's word on where anybody is");
    open.grip = .1f, half.grip = .5f;
    Check(!open.Alone() && !half.Alone(), "an open or a half closed hand");
    slow.seconds = .9f;
    Check(!slow.Alone(), "a slow reach");
    both.other = both.to - both.from;
    Check(!both.Alone(), "both hands that go the same way");
    away.enemy = {-.55f, 0, -.35f};
    Check(!away.Alone(), "a stroke that leaves the enemy");
    for (int frame = 5; frame <= 9; ++frame) {
        lost.lost = frame;
        core::PunchMotion motion;
        std::uint64_t tick = 5000;
        lost.Thrown(motion, tick);  // whatever it says, never by a jump: Press checks the pieces on both sides of the gap
    }
    // One stroke, one press: out, back to the guard, and out again before the hand may strike again.
    core::PunchMotion motion;
    std::uint64_t tick = 5000;
    Check(right.Thrown(motion, tick).has_value(), "one blow to the side");
    tick += 95;  // the press is over
    Stroke home = right;
    std::swap(home.from, home.to);
    Check(!home.Thrown(motion, tick), "the way home is no blow");
    Check(!right.Thrown(motion, tick) || tick >= 5000 + 500, "and the same hand waits its half second");
}

// What the hands do beside an enemy that is no blow. He stands right there, so nothing but the motion can tell.
void NoBlowBesideHim() {
    const core::Vec3 him{.35f, 0, -.65f};
    const struct {
        const char* what;
        Stroke stroke;
    } others[] = {
        {"to the ear, for the scanner", {{.24f, -.45f, -.25f}, {.13f, -.03f, -.02f}, {}, him, .25f}},
        {"to the mouth, to hold the breath", {{.22f, -.42f, -.25f}, {.02f, -.09f, -.13f}, {}, him, .25f}},
        {"to the strap at the shoulder", {{.22f, -.40f, -.25f}, {.16f, -.17f, -.02f}, {}, him, .25f}},
        {"from the strap, down", {{.16f, -.17f, -.02f}, {.22f, -.48f, -.25f}, {}, him, .25f}},
        {"into the backpack", {{.22f, -.25f, -.35f}, {.20f, -.08f, .18f}, {.12f, .05f, 0}, him, .30f}},
        {"to the holster at the hip", {{.24f, -.35f, -.28f}, {.24f, -.72f, .02f}, {}, him, .25f}},
        {"out of the holster", {{.24f, -.72f, .02f}, {.22f, -.30f, -.35f}, {}, him, .30f}},
        {"down to cargo on the ground", {{.22f, -.35f, -.25f}, {.20f, -.95f, -.45f}, {}, him, .30f}},
        {"home to the chest", {{.45f, -.25f, -.50f}, {.18f, -.30f, -.18f}, {}, him, .22f}},
        {"across the face, to the other ear", {{.34f, -.14f, -.10f}, {-.18f, -.06f, -.04f}, {0, 0, -.10f}, {-.15f, 0, -.55f}, .22f}},
    };
    for (const auto& other : others)
        for (const int rate : {30, 45, 72, 120})
            for (Stroke s : {other.stroke, other.stroke.Mirrored()}) {
                s.rate = rate;
                Check(!s.Alone(), other.what);
            }
    // A closed hand that comes from behind the shoulder and goes straight ahead for half a metre is a blow by the old rule,
    // and only the free hands that the game reports keep it from being one. The new rule adds nothing to it.
    for (const int rate : {30, 45, 72, 120}) {
        Stroke pack{.from = {.20f, -.10f, .16f}, .to = {.22f, -.25f, -.35f}, .enemy = him, .seconds = .30f, .rate = rate};
        const auto near = pack.Alone();
        pack.known = false;
        Check(near == pack.Alone(), "out of the backpack, behind the shoulder");
    }
    // A hand that opens on the way throws or lets go. It is no fist, whatever it was at the start.
    for (const int rate : {30, 45, 72, 120}) for (float opens = .02f; opens < .2f; opens += .01f) {
        Stroke open{.from = {.21f, -.27f, -.17f}, .to = {.52f, -.20f, -.46f}, .enemy = {.65f, 0, -.62f}, .rate = rate};
        Check(open.Alone().has_value(), "a closed hand on this way strikes");
        open.opens = opens;
        const auto at = open.Alone();
        Check(!at || static_cast<float>(*at) < opens * 1000, "an open one does not");
    }
    for (const int rate : {30, 45, 72, 120}) {
        const core::Vec3 guard{.22f, -.28f, -.22f};
        for (const float degrees : {40.f, -40.f, 90.f, -90.f}) {
            Stroke body{.from = guard, .to = guard, .enemy = him, .seconds = .3f, .rate = rate, .body = degrees};
            Check(!body.Alone(), "fists on guard while he turns on his heel");
        }
        for (const core::Vec3 step : {core::Vec3{.4f, 0, 0}, core::Vec3{0, 0, -.4f}, core::Vec3{-.3f, 0, -.3f}}) {
            Stroke walk{.from = guard, .to = guard, .enemy = him, .seconds = .35f, .rate = rate, .step = step};
            Check(!walk.Alone(), "or while he steps aside");
        }
        // Arms that swing beside the body, fists closed, on a walk and on a run in place.
        for (const float hertz : {.8f, 1.f, 1.3f, 1.8f})
            for (const float low : {-.52f, -.45f}) {
                core::PunchMotion motion;
                bool struck = false;
                for (int i = 0; i < rate * 6; ++i) {
                    const float swing = .13f * std::sin(6.2832f * hertz * static_cast<float>(i) / static_cast<float>(rate));
                    core::GripSample hands{5000 + static_cast<std::uint64_t>(i) * 1000 / rate};
                    hands.curls.fill({1, 1, 0});
                    hands.grips = {core::Pose{{}, {-.24f, low, -.12f + swing}}, core::Pose{{}, {.24f, low, -.12f - swing}}};
                    struck |= motion.Press(hands.time, {}, hands, false, {.6f, .6f});
                }
                if (struck) std::printf("%.1f Hz, %.2f, %d poses\n", hertz, low, rate);
                Check(!struck, "arms that swing beside the hip");
            }
    }
}

// Left and right in turn on a walk. In his own quickest rows the other fist comes back by 0.8 of the way, to 0.31 to 0.34
// below the eyes. The arm behind a run goes to the belt.
void InTurnOnAWalk() {
    for (const int rate : {30, 45, 72, 90, 120}) for (const bool enemy : {false, true}) for (const float back : {0.f, .4f, .8f, 1.f})
        for (const float height : {-.31f, -.34f, -.44f, -.50f}) for (const bool walks : {false, true}) for (const std::size_t side : {0u, 1u}) {
            core::PunchMotion motion;
            core::GripSample hands{0};
            for (auto& curl : hands.curls) curl = {.8f, .9f, .5f};
            bool struck = false;
            const float travel = .50f;
            for (int i = 0; i < rate; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(rate), u = std::clamp((t - .5f) / .2f, 0.f, 1.f);
                const float way = u * u * (3 - 2 * u), out = side ? 1.f : -1.f;
                hands.grips[side] = core::Pose{{}, {out * (.20f - .1f * way), height + .08f * way, -.08f - travel * way}};
                hands.grips[1 - side] = core::Pose{{}, {-.18f * out, height, -.08f - travel * back * (1 - way)}};
                struck |= motion.Press(1000 + static_cast<std::uint64_t>(1000 * t), {}, hands, enemy, {}, walks);
            }
            const bool pumps = walks && back >= .8f && height < -.40f;
            // Below the belt of a guard, .48, the start of a stroke never counted before an enemy.
            if (!pumps && enemy && height < -.48f) continue;
            const auto what = std::string(pumps ? "arms that run strike nobody" : "a punch is a punch") + ", " + std::to_string(rate) + " Hz, back " +
                              std::to_string(back) + ", " + std::to_string(height) + (walks ? ", walking" : ", standing") + (enemy ? ", enemy" : "");
            Check(struck != pumps, what.c_str());
        }
}

void Report() {
    const auto moving = R"({"ok": true, "near": [false, false], "cargo_pending": true, "weapon": false, "vehicle": false, "bare": true})";
    Check(!core::BareHands(moving) && !core::StrapsClear(moving),
          "a moving piece still owns its gesture after its palm leaves the nearby list");
    Check(core::BareHands(R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "bare": true})"),
          "only an explicit report of two free hands");
    Check(core::BareHands(R"({"ok": true, "bare": true, "near": [false, false], "weapon": false, "vehicle": false})"),
          "additional fields after bare preserve existing gestures");
    Check(!core::BareHands(R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "bare": trueish})"),
          "a malformed bare flag cannot arm melee");
    for (const char* reply : {R"({"ok": true, "bare": true})", R"({"ok": false, "stale": true})",
                              R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "bare": false})",
                              R"({"ok": true, "near": [true, false], "weapon": false, "vehicle": false, "bare": true})",
                              R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": true, "bare": true})"}) {
        Check(!core::BareHands(reply), "blocked or unknown hands");
    }
    Check(core::Hurt(R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "hurt": true, "hands": ["busy", "busy"]})"), "a hit holds him, and with it his hands");
    for (const char* reply : {R"({"ok": false, "stale": true})", R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false})",
                              R"({"ok": true, "near": [false, false], "weapon": true, "vehicle": false, "hurt": true})",
                              R"({"ok": true, "near": [true, false], "weapon": false, "vehicle": false, "hurt": true})"})
        Check(!core::Hurt(reply), "no hit, or hands that have something else to do");
}

#ifdef DS2VR_WITH_REPLAYS
void FromBelowTheHip() {
    struct At { int ms; core::Vec3 right, left; };
#include "recorded_uppercut.inl"
    // As it was, and as a hand that goes the same way at a third of the speed, which is no blow.
    for (const int slow : {1, 3}) for (const int step : {0, 11, 14}) {
        core::PunchMotion motion;
        core::GripSample hands{0};
        hands.curls.fill({1, 1, 0});
        std::optional<int> struck;
        const auto show = [&](int ms, const At& a, const At& b, float t) {
            const auto between = [&](core::Vec3 from, core::Vec3 to) {
                const auto at = from + (to - from) * t;
                return core::Vec3{at.x / 100, at.y / 100, -at.z / 100};
            };
            const auto right = between(a.right, b.right), left = between(a.left, b.left);
            hands.grips = {core::Pose{{}, left}, core::Pose{{}, right}};
            const auto gap = [](core::Vec3 fist) { return std::optional(std::hypot(fist.x, fist.z + 1.1f)); };
            if (motion.Press(1000 + ms, {}, hands, true, {gap(left), gap(right)}, true) && !struck) struck = ms;
        };
        if (!step) for (const auto& at : kPath) show(at.ms * slow, at, at, 0);
        else for (std::size_t i = 0; i + 1 < std::size(kPath); ++i)
            for (int ms = (kPath[i].ms * slow + step - 1) / step * step; ms < kPath[i + 1].ms * slow; ms += step)
                show(ms, kPath[i], kPath[i + 1], static_cast<float>(ms - kPath[i].ms * slow) / static_cast<float>((kPath[i + 1].ms - kPath[i].ms) * slow));
        Check(slow > 1 || (struck && *struck <= 605), "an uppercut from below the hip is a blow");
        Check(slow == 1 || !struck, "a hand that comes up from there slowly is none");
    }
}
#endif

// Both fists before the mouth or the face, one near the other, are his guard. A straight blow, a hook and one from below start there,
// and either hand, though it may be a little on the other side.
void FromTheShield() {
    struct Way { core::Vec3 to; const char* what; };
    for (const float high : {-.10f, -.02f, .04f}) for (const float across : {.07f, -.10f}) for (const std::size_t side : {0u, 1u})
        for (const int step : {8, 11, 14, 33}) for (const bool known : {false, true})
            for (const auto& way : {Way{{0, -.05f, -.42f}, "straight"}, Way{{-.30f, 0, -.20f}, "hook"}, Way{{0, .10f, -.30f}, "from below"}}) {
                if (!known && way.to.z > -.4f) continue;  // with nobody there only a straight one counts
                core::PunchMotion motion;
                core::GripSample hands{0};
                hands.curls.fill({1, 1, 0});
                bool early = false, struck = false, leaves = false;
                for (int ms = 0; ms <= 700; ms += step) {
                    const float t = std::clamp((static_cast<float>(ms) - 400) / 160, 0.f, 1.f), sign = side ? 1.f : -1.f;
                    for (const std::size_t hand : {0u, 1u}) {
                        const core::Vec3 out = way.to * (t * t * (3 - 2 * t));
                        const float own = hand ? 1.f : -1.f;
                        core::Vec3 at{own * (hand == side ? across : std::max(.07f, -across + .08f)), high, -.22f};
                        if (hand == side) at = at + core::Vec3{sign * out.x, out.y, out.z};
                        hands.grips[hand] = core::Pose{{}, at};
                    }
                    const auto gap = [&](std::size_t hand) { return known ? std::optional(std::hypot(hands.grips[hand]->position.x, hands.grips[hand]->position.z + .95f)) : std::nullopt; };
                    const bool press = motion.Press(1000 + static_cast<std::uint64_t>(ms), {}, hands, known, {gap(0), gap(1)});
                    leaves |= motion.Leaving(1000 + static_cast<std::uint64_t>(ms));
                    (ms <= 400 ? early : struck) |= press;
                }
                Check(!early, "fists held before the face strike nobody");
                Check(struck, (std::string("a blow from the guard before the face: ") + way.what).c_str());
                if (step < 30) Check(leaves, "and the triggers of the guard are let go as it begins");
            }
}

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
    FromBelowTheHip();
#endif
    FromTheShield();
    InTurnOnAWalk();
    BothSides();
    Reject();
    Natural();
    NotAPunch();
    WithAnEnemy();
    BesideAnEnemy();
    AnyWay();
    NoBlowBesideHim();
    Report();
    return failures ? 1 : 0;
}
