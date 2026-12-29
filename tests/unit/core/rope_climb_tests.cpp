// Climbing a rope hand over hand, against a stand-in for the game that climbs at its own pace.
#include "core/rope_climb.h"

#include <cstdio>
#include <functional>
#include <span>
#include <tuple>
#include <vector>

namespace {

int failures = 0;

void Check(bool ok, const char* why, const char* where = "") {
    if (ok) return;
    std::fprintf(stderr, "rope climb: %s %s\n", why, where);
    ++failures;
}

// The game only takes "up" or nothing. It starts late, climbs at its own speed and stops a little after the stick. Against a wall
// it goes in whole steps instead, and ends one that has begun without the stick (simulator run S028, 004).
struct Game {
    static constexpr double kStep = .40, kStepMs = 170, kWindUpMs = 330;
    double height = 0, top = 100, speed = .45, start_ms = 150, coast_ms = 100;
    int mode = 2;
    double left = 0;  // of the step
    int steps = 0;
    bool upside_down = false;
    double pushed_ms = 0, coasting_ms = 0;
    double aside = 0;  // where a swing has him now

    int going = 1;

    void Run(int way, double ms) {
        if (way && way != going && left <= 0) going = way, pushed_ms = coasting_ms = 0;
        pushed_ms = way == going ? pushed_ms + ms : 0;
        if (mode == 1) {
            if (left <= 0 && pushed_ms > kWindUpMs) left = kStep, steps += going;
            if (left <= 0) return;
            const double rise = (std::min)(left, kStep * ms / kStepMs);
            height += going * rise;
            if ((left -= rise) <= 1e-9) left = pushed_ms = 0;
            return;
        }
        if (pushed_ms > start_ms) coasting_ms = coast_ms;
        else coasting_ms -= ms;
        if (coasting_ms > 0 || pushed_ms > start_ms) height = (std::min)(top, height + going * (upside_down ? -1 : 1) * speed * ms / 1000);
    }
    core::RopeSpot Spot() const { return {mode, {120.5 + aside, -40.25, 300 + height}}; }
};

struct Climber {
    core::RopeClimb climb;
    Game game;
    core::Pose head{{0, 0, 0, 1}, {0, 1.7f, 0}};
    core::GripSample hands{};
    double now = 5000, game_ms = 0;
    double hz = 90, game_hz = 90;
    int up = 0;  // below zero down
    bool seen = true;
    double down_ms = 0;
    double asked_ms = 0;

    Climber() {
        hands.grips = {core::Pose{{0, 0, 0, 1}, {-.2f, 1.6f, -.4f}}, core::Pose{{0, 0, 0, 1}, {.2f, 1.6f, -.4f}}};
        for (auto& curl : hands.curls) curl.grip = 0;
        Wait(100);
    }
    core::Vec3& At(std::size_t side) { return hands.grips[side]->position; }
    float& Grip(std::size_t side) { return hands.curls[side].grip; }

    void Frame() {
        const double ms = 1000 / hz;
        now += ms;
        game_ms += ms;
        const bool fresh = game_ms >= 1000 / game_hz - 1e-6;
        if (fresh) {
            game.Run(up, game_ms);
            game_ms = 0;
        }
        const int wants = climb.Step(static_cast<std::uint64_t>(now), head, hands,
                                      seen && fresh ? std::optional(game.Spot()) : std::nullopt, fresh);
        if (fresh) up = wants;
        if (up) asked_ms += ms;
        if (up < 0) down_ms += ms;
    }
    void Wait(double ms) { for (const double end = now + ms; now < end;) Frame(); }
    // Moves one hand by `metres` at `speed` metres per second, evenly.
    void Move(std::size_t side, float metres, float speed) {
        const float from = At(side).y;
        const double began = now, took = 1000 * std::abs(metres) / speed;
        while (now < began + took) {
            Frame();
            At(side).y = from + metres * static_cast<float>((std::min)(1., (now - began) / took));
        }
        Frame();
    }
    // One pull, from a hand that comes up open, takes the rope over the other one and only then has that let go.
    void Pull(std::size_t side, float metres, float speed) {
        const auto other = 1 - side;
        Grip(side) = 0;
        At(side).y = 1.65f;
        Wait(60);
        Grip(side) = 1;
        Wait(60);
        Grip(other) = 0;
        Move(side, -metres, speed);
    }
};

// "Only by the grip, with my hand higher up": how far and how fast the arm goes on makes no difference.
void OneStepForEachHand() {
    for (const double hz : {30., 45., 60., 72., 90., 120.}) {
        for (const double game_hz : {hz, hz / 2}) {
            for (const std::size_t first : {0, 1}) {
                for (const float length : {.12f, .25f, .50f, .90f}) {
                    for (const float speed : {.25f, 1.f, 2.5f}) {
                        for (const int mode : {0, 1, 2}) {
                            Climber p;
                            p.hz = hz;
                            p.game_hz = game_hz;
                            p.game.mode = mode;
                            char name[120];
                            std::snprintf(name, sizeof name, "(%.0f Hz, game %.0f, first %zu, %.2f m at %.2f m/s, mode %d)", hz, game_hz, first, length, speed, mode);
                            constexpr int kPulls = 5;
                            for (int i = 0; i < kPulls; ++i) {
                                p.Pull((first + i) % 2, length, speed);
                                p.Wait(1300);  // the game is slower than the arm
                            }
                            const double steps = p.game.height / core::RopeClimb::kStep;
                            if (!(steps > kPulls - .4 && steps < kPulls + .6)) std::fprintf(stderr, "%.2f steps\n", steps);
                            Check(steps > kPulls - .4 && steps < kPulls + .6, "each hand that comes down a little takes him up one step", name);
                            if (mode == 1) Check(p.game.steps == kPulls, "of the game's own", name);
                            const double at = p.game.height;
                            p.Move((first + kPulls - 1) % 2, -.10f, .5f);
                            p.Wait(2000);
                            Check(p.game.height - at < .02 && !p.up, "and no farther, wherever that hand goes", name);
                        }
                    }
                }
            }
        }
    }
}

void AFasterArm() {
    // Three seconds of quick pulls with no rest: the game goes on at its own speed and stops soon after the hands do.
    Climber p;
    for (int i = 0; i < 6; ++i) p.Pull(i % 2, .5f, 2.5f);
    const double at = p.game.height;
    p.Wait(3000);
    Check(!p.up && p.game.height - at < 2 * core::RopeClimb::kStep, "a fast arm does not leave him climbing by himself");
}

// A hand that opens after its pull has had its step, and gets the whole of it. None is left waiting.
void TheStepIsWhole() {
    for (const int mode : {0, 1, 2}) {
        Climber p;
        p.game.mode = mode;
        p.Pull(1, .15f, .8f);
        p.Grip(1) = 0;
        p.Wait(1500);
        Check(p.game.height > .34 && p.game.height < .50 && !p.up, "a short pull is a whole step, also when the hand opens");
        const double at = p.game.height;
        p.Wait(1000);
        Check(p.game.height == at, "and then he hangs");
    }
}

// The next step needs the other hand, or the same one closed again above.
void OnlyAHandAbove() {
    Climber p;
    p.Pull(1, .30f, 1);
    p.Wait(1500);
    const double asked = p.asked_ms;
    for (int i = 0; i < 3; ++i) p.Move(1, .25f, 1), p.Move(1, -.25f, 1);
    Check(p.asked_ms == asked, "a closed hand that goes up and down again has had its step");
    for (const float over : {-.20f, 0.f, .05f}) {
        p.Grip(0) = 0;
        p.At(0).y = p.At(1).y + over;
        p.Wait(60);
        p.Grip(0) = 1;
        p.Wait(60);
        p.Move(0, -.20f, 1);
        p.Wait(400);
        Check(p.asked_ms == asked, "one that closes beside the hand that holds, or under it, climbs nothing");
    }
    p.Grip(0) = 0;
    p.At(0).y = p.At(1).y + .15f;
    p.Wait(60);
    p.Grip(0) = 1;
    p.Wait(60);
    p.Move(0, -.12f, 1);
    p.Wait(100);
    Check(p.asked_ms > asked, "one that closes over it does");

    for (const float under_eyes : {.35f, .20f}) {
        Climber q;
        q.At(1).y = q.head.position.y - under_eyes;
        q.Wait(60);
        q.Grip(1) = 1;
        q.Wait(60);
        q.Move(1, -.15f, .8f);
        q.Wait(300);
        Check((q.asked_ms > 0) == (under_eyes < core::RopeClimb::kShoulder), "with the other one open it has to be over the shoulder");
    }
    Climber t;  // it goes on up after closing, as his did
    t.Grip(1) = 1;
    t.Wait(60);
    t.Move(1, .10f, 1);
    t.Move(1, -.08f, 1);
    Check(!t.asked_ms, "8 cm are no pull");
    t.Move(1, -.04f, 1);
    t.Wait(60);
    Check(t.asked_ms > 0, "and it counts from the highest point");
}

// Hand under hand: he looks at where he goes, straight down too, and both hands are on the rope when the lower one goes up.
void DownHandUnderHand() {
    for (const double hz : {30., 72., 120.}) {
        for (const int mode : {1, 2}) {
            for (const float pitch : {0.f, -.9f, -1.3f, -1.57f, .5f}) {
                for (const bool both : {false, true}) {
                    Climber p;
                    p.hz = p.game_hz = hz;
                    p.game.mode = mode;
                    p.head.orientation = {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
                    char name[80];
                    std::snprintf(name, sizeof name, "(%.0f Hz, mode %d, pitch %.1f, %s)", hz, mode, pitch, both ? "both" : "one");
                    for (int i = 0; i < 4; ++i) {
                        const std::size_t side = i % 2, other = 1 - side;
                        p.Grip(side) = 0;
                        p.At(side).y = 1.25f;
                        p.Wait(60);
                        if (!both) p.Grip(other) = 0, p.Wait(60);
                        p.Grip(side) = 1;
                        p.Wait(60);
                        p.Move(side, .25f, .8f);
                        p.Wait(900);
                    }
                    if (!(p.game.height < -1.4 && p.game.height > -1.8)) std::fprintf(stderr, "%.2f m\n", p.game.height);
                    Check(p.game.height < -1.4 && p.game.height > -1.8, "each low hand that goes up takes him down one step", name);
                    p.Wait(1000);
                    Check(!p.up && p.down_ms == p.asked_ms, "and none of it up", name);
                }
            }
        }
    }
    // Not a hand that closed above and goes on up, nor a low one that moves a little, nor any of them on a slope.
    for (const auto& [from, metres, mode] : {std::tuple{1.60f, .35f, 1}, {1.30f, .15f, 1}, {1.30f, .30f, 0}, {1.30f, .30f, 3}}) {
        Climber p;
        p.game.mode = mode;
        p.At(1).y = from;
        p.Wait(60);
        p.Grip(1) = 1;
        p.Wait(60);
        p.Move(1, metres, .8f);
        p.Wait(500);
        Check(!p.asked_ms, "a hand that goes up elsewhere asks for nothing");
    }
}

// A step down before the one up has ended, and the other way about.
void TheOtherWay() {
    for (const int mode : {1, 2}) {
        for (const double wait : {0., 200., 500.}) {
            Climber p;
            p.game.mode = mode;
            p.Pull(1, .15f, 1);
            p.Wait(wait);
            p.Grip(0) = 0;
            p.At(0).y = p.At(1).y - .2f;
            p.Wait(60);
            p.Grip(0) = 1;
            p.Wait(60);
            const double top = p.game.height;
            p.Move(0, .25f, 1);
            p.Wait(1500);
            Check(p.down_ms > 0 && p.game.height < top + .1 && !p.up, "he goes down after a step up");
            const double low = p.game.height;
            p.Pull(1, .15f, 1);
            p.Wait(1500);
            Check(p.game.height > low + .3 && !p.up, "and up again");
        }
    }
    Climber p;  // the ground, where nothing goes on down
    p.game.height = p.game.top = 0;
    p.game.speed = 0;
    p.At(1).y = 1.3f;
    p.Wait(60);
    p.Grip(1) = 1;
    p.Wait(60);
    p.Move(1, .25f, 1);
    p.Wait(2500);
    Check(p.down_ms > 0 && !p.up, "he does not push against the ground for long");
}

void OnlyAHandThatHolds() {
    for (const float grip : {0.f, .3f, .6f}) {
        for (const std::size_t side : {0, 1}) {
            Climber p;
            p.Grip(side) = grip;
            for (int i = 0; i < 6; ++i) {
                p.Move(side, -.4f, 1);
                p.Move(side, .4f, 1);
            }
            Check(!p.asked_ms, "an open or half closed hand pulls nothing");
        }
    }
    Climber p;
    p.Grip(0) = 1;
    p.Wait(200);
    for (int i = 0; i < 5; ++i) p.Move(1, i % 2 ? .4f : -.4f, 1);
    Check(!p.asked_ms, "nor does the open hand while the other one holds");
    for (int i = 0; i < 4; ++i) p.Move(0, .1f, .5f);
    Check(!p.asked_ms && !p.game.height, "a closed hand that goes up asks for nothing");
}

void AHalfOpenGripStillHolds() {
    Climber p;
    p.Grip(1) = 1;
    p.Wait(100);
    p.Move(1, -.06f, .4f);
    p.Grip(1) = .5f;
    p.Move(1, -.06f, .4f);
    p.Wait(100);
    Check(p.asked_ms > 0, "a grip that eases does not lose the rope");
    p.Wait(1500);
    p.Grip(1) = .35f;
    p.Wait(60);
    p.At(1).y = 1.6f;
    p.Wait(60);
    p.Grip(1) = .7f;
    const double asked = p.asked_ms;
    p.Move(1, -.3f, 1);
    Check(p.asked_ms == asked, "one that opened has to close again to take it");
}

void BothHandsPullOnce() {
    for (const int mode : {1, 2}) {
        Climber p;
        p.game.mode = mode;
        p.Grip(0) = p.Grip(1) = 1;
        p.Wait(100);
        const float from = p.At(0).y;
        for (int i = 0; i < 90; ++i) {
            p.At(0).y = p.At(1).y = from - .3f * (i + 1) / 90;
            p.Frame();
        }
        p.Wait(1500);
        Check(p.game.height > .34 && p.game.height < .50, "two hands that pull together pull one rope");
    }
}

void HandsMayCross() {
    double heights[2];
    for (const int crossed : {0, 1}) {
        Climber p;
        if (crossed) std::swap(p.At(0).x, p.At(1).x);
        for (int i = 0; i < 6; ++i) {
            p.Pull(i % 2, .25f, .8f);
            p.Wait(400);
        }
        heights[crossed] = p.game.height;
    }
    Check(heights[0] == heights[1] && heights[0] > 1, "crossed hands climb the same");
}

void RegripInThePull() {
    Climber p;
    p.game.mode = 1;
    p.Grip(1) = 1;
    p.Wait(60);
    p.Move(1, -.06f, .8f);
    p.Grip(1) = 0;
    p.Wait(60);
    p.Grip(1) = 1;
    p.Wait(60);
    p.Move(1, -.06f, .8f);
    p.Wait(1000);
    Check(!p.game.steps, "a new grip counts from where it closes");
    p.Move(1, -.06f, .8f);
    p.Wait(1000);
    Check(p.game.steps == 1, "and pulls from there");
}

void Tremor() {
    for (const double hz : {30., 90.}) {
        Climber p;
        p.hz = p.game_hz = hz;
        p.Grip(0) = 1;
        const float y = p.At(0).y;
        for (int i = 0; i < 20 * hz; ++i) {
            p.At(0).y = y + .012f * std::sin(6.2831853f * 7 * static_cast<float>(i / hz)) + .004f * std::sin(static_cast<float>(i) * 1.7f);
            p.Frame();
        }
        Check(p.game.height < .03, "a trembling hand does not pump him up the rope");
    }
}

void LostTracking() {
    // The hand that holds goes out of sight: where it comes back counts for nothing.
    Climber p;
    p.Grip(1) = 1;
    p.Wait(60);
    p.Move(1, -.06f, 1);
    const auto pose = *p.hands.grips[1];
    p.hands.grips[1].reset();
    p.Wait(500);
    Check(!p.climb.Holding(), "a hand out of sight does not hold");
    p.hands.grips[1] = pose;
    p.At(1).y -= .3f;
    p.Wait(1000);
    Check(!p.asked_ms, "a hand found lower did not pull");
    p.Move(1, -.12f, 1);
    p.Wait(100);
    Check(p.asked_ms > 0, "and it goes on pulling without a new grip");

    // The free one goes out of sight: the pull does not notice.
    Climber q;
    q.Grip(1) = 1;
    q.Wait(60);
    q.hands.grips[0].reset();
    q.Move(1, -.25f, .5f);
    q.Wait(1000);
    Check(q.game.height > .34, "a free hand out of sight does not stop the other");
}

void MovedByTheGame() {
    // The rope lets him down while the hand rests: that is no pull, and the next pull does not make up for it.
    Climber p;
    p.Grip(1) = 1;
    p.Wait(60);
    for (int i = 0; i < 120; ++i) {
        p.game.height -= .001;
        p.Frame();
    }
    Check(!p.asked_ms, "a rope that sinks does not climb by itself");
    const double at = p.game.height;
    p.Move(1, -.3f, .6f);
    p.Wait(1300);
    Check(p.game.height - at > .34 && p.game.height - at < .50, "and the next pull counts as any other");

    // Against a wall only the height counts: a swing is not the way up.
    Climber q;
    for (int i = 0; i < 4; ++i) {
        q.Pull(i % 2, .15f, .5f);
        for (int k = 1; k <= 125; ++k) {
            q.game.aside = .25 * std::sin(k * .15);
            q.Frame();
        }
    }
    Check(q.game.height > 1.4 && q.game.height < 1.9, "he climbs as far while the rope swings");
}

void ALongStepOfTheGame() {
    // It goes far past the step. The next pull still answers.
    Climber p;
    p.game.speed = 1.2;
    p.game.coast_ms = 350;
    p.Pull(1, .12f, .5f);
    p.Wait(1000);
    Check(p.game.height > .6, "the game goes on after its step");
    const double at = p.game.height;
    p.Pull(0, .12f, .5f);
    p.Wait(1000);
    Check(p.game.height - at > .34, "a pull after a long step climbs");
}

void TheTop() {
    Climber p;
    p.game.top = .1;
    p.Pull(1, .4f, 1);
    p.Wait(3000);
    Check(!p.up && p.game.height == p.game.top, "he does not push against the top");
    const double asked = p.asked_ms;
    p.Wait(3000);
    Check(p.asked_ms == asked, "for as long as the hand rests");
    p.Pull(0, .2f, 1);
    p.Wait(60);
    Check(p.asked_ms > asked, "and the next pull tries again");
}

void TheWrongWay() {
    Climber p;
    p.game.upside_down = true;
    p.Grip(1) = 1;
    p.Wait(60);
    p.Move(1, -.5f, .5f);
    p.Wait(3000);
    Check(p.game.height > -.2 && !p.up, "a pull that takes him down stops");
    p.game.upside_down = false;
    p.Move(1, -.3f, .5f);
    Check(p.game.height < 0, "until the hand opens");
    p.Grip(1) = 0;
    p.At(1).y = 1.6f;
    p.Wait(200);
    p.Grip(1) = 1;
    p.Wait(60);
    const double at = p.game.height;
    p.Move(1, -.3f, .5f);
    p.Wait(500);
    Check(p.game.height > at + .2, "and takes the rope again");
}

void Interrupted() {
    Climber p;
    p.Grip(1) = 1;
    p.Wait(60);
    p.Move(1, -.2f, 1);
    p.climb.Interrupt();
    const double at = p.game.height;
    p.Move(1, -.3f, 1);
    p.Wait(500);
    Check(p.game.height - at < .06, "a menu ends the step, and a hand that was closed through it has to take the rope again");
}

void WithoutAnAnswer() {
    Climber p;
    p.Grip(1) = 1;
    p.Wait(60);
    p.seen = false;
    p.Wait(400);
    p.Move(1, -.3f, 1);
    Check(!p.asked_ms, "nothing is asked while the game does not say where he is");
    p.Wait(600);
    p.seen = true;
    p.Wait(600);
    Check(!p.asked_ms, "and an old pull is not paid late");
    p.Pull(0, .2f, 1);
    p.Wait(100);
    Check(p.asked_ms > 0, "the next one is");
    // A step of the world under him, as a load would do.
    p.game.height += 5;
    p.Wait(60);
    const double asked = p.asked_ms;
    p.Move(0, -.2f, 1);
    Check(p.asked_ms == asked && !p.up, "somewhere else he has to take the rope again");
}

void AHitch() {
    Climber p;
    p.Grip(1) = 1;
    p.Wait(60);
    p.now += 180;
    p.At(1).y -= .2f;
    p.Wait(900);
    Check(p.asked_ms > 0, "a dropped frame keeps the pull");
    Climber q;
    q.Grip(1) = 1;
    q.Wait(60);
    q.now += 900;
    q.At(1).y -= .2f;
    q.Wait(900);
    Check(!q.asked_ms, "a long stop does not");
}

void AnArmAtHisSide() {
    for (const auto place : {core::Vec3{.25f, .95f, -.1f}, core::Vec3{.2f, 1.4f, .3f}, core::Vec3{.9f, 1.5f, -.4f}}) {
        Climber p;
        p.At(1) = place;
        p.Wait(60);
        p.Grip(1) = 1;
        p.Wait(60);
        p.Move(1, -.3f, 1);
        Check(!p.asked_ms, "a hand that is not in front of him does not take the rope");
    }
}

#ifdef DS2VR_WITH_REPLAYS
// How his hands really went, at any rate of the headset.
struct Moment {
    int ms, head[3], yaw, left[3], left_grip, right[3], right_grip;
};
#include "rope_hands.inl"

// Each time that he took the rope over the other hand is one step, 13 and 12 of them. The last hand of the first part closed level with
// the other one, and began the first part closed.
void HisOwnHands() {
    const auto climb = [](std::span<const Moment> real, double hz, int mode) {
        Climber p;
        p.hz = p.game_hz = hz;
        p.game.mode = mode;
        std::size_t i = 0;
        const double began = p.now;
        while (p.now - began < real.back().ms) {
            const double at = p.now - began;
            while (i + 2 < real.size() && real[i + 1].ms <= at) ++i;
            const auto &a = real[i], &b = real[i + 1];
            const float t = static_cast<float>(std::clamp((at - a.ms) / (b.ms - a.ms), 0., 1.));
            const auto between = [&](const int (&from)[3], const int (&to)[3]) {
                return core::Vec3{from[0] + (to[0] - from[0]) * t, from[1] + (to[1] - from[1]) * t, from[2] + (to[2] - from[2]) * t} * .001f;
            };
            const float yaw = (a.yaw + (b.yaw - a.yaw) * t) * .0174533f;
            p.head = {{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}, between(a.head, b.head)};
            p.At(0) = between(a.left, b.left);
            p.At(1) = between(a.right, b.right);
            p.Grip(0) = a.left_grip * .01f;
            p.Grip(1) = a.right_grip * .01f;
            p.Frame();
        }
        p.Grip(0) = p.Grip(1) = 0;
        p.Wait(1500);
        Check(!p.up && !p.down_ms, "and he hangs when he lets go, and nothing took him down");
        return p;
    };
    for (const double hz : {30., 60., 72., 90., 120.}) {
        const auto first = climb(kFirst, hz, 1), second = climb(kSecond, hz, 1), slope = climb(kSecond, hz, 0);
        char name[80];
        std::snprintf(name, sizeof name, "(%.0f Hz: %d, %d and %.1f)", hz, first.game.steps, second.game.steps, slope.game.height / core::RopeClimb::kStep);
        Check(first.game.steps == 13 && second.game.steps == 12, "his own hands climb a step each up a wall", name);
        Check(slope.game.height > 11.5 * core::RopeClimb::kStep && slope.game.height < 13.5 * core::RopeClimb::kStep, "and as far on a slope", name);
    }
}
#endif

}  // namespace

int main() {
    OneStepForEachHand();
    AFasterArm();
    TheStepIsWhole();
    OnlyAHandAbove();
    DownHandUnderHand();
    TheOtherWay();
    OnlyAHandThatHolds();
    AHalfOpenGripStillHolds();
    BothHandsPullOnce();
    HandsMayCross();
    RegripInThePull();
    Tremor();
    LostTracking();
    MovedByTheGame();
    ALongStepOfTheGame();
    TheTop();
    TheWrongWay();
    Interrupted();
    WithoutAnAnswer();
    AHitch();
    AnArmAtHisSide();
#ifdef DS2VR_WITH_REPLAYS
    HisOwnHands();
#endif
    return failures != 0;
}
