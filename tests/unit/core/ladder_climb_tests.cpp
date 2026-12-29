// Hands on a ladder: what a closing hand takes, how the glove lies on it, and how far the player climbs by it.
#include "core/ladder_climb.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ladder climb: %s\n", why);
    std::exit(1);
}

core::Quat About(core::Vec3 axis, float degrees) {
    const float half = degrees * 3.14159265f / 360;
    const auto v = axis * std::sin(half);
    return {v.x, v.y, v.z, std::cos(half)};
}

// Upright, half a metre before the eyes. The player is 5 m up. The ladder that he carries is 23 cm wide (S036/013).
constexpr float kNarrow = .233f;
core::LadderSpot Upright(float body = 5, float width = .44f) { return {{0, .12f - body, -.5f}, {1, 0, 0}, {0, 1, 0}, width, .03f, 9, body}; }

// The thumb of a fist on a rung points inward, and on a rail up.
const core::Quat kInward[2]{About({0, 1, 0}, -90), About({0, 1, 0}, 90)};
const core::Quat kThumbUp = About({1, 0, 0}, 90);

void WhatAHandTakes() {
    const auto spot = Upright();
    const float rung = spot.At(17 * core::kRungGap + .03f, 0).y;  // one at the height of the chest
    for (const std::size_t side : {0u, 1u}) {
        const float out = side ? 1.f : -1.f;
        for (const float off : {-.11f, 0.f, .11f}) {
            const auto hold = core::TakeLadder(spot, {kInward[side], {out * .12f, rung + off, -.42f}}, side);
            Check(hold && !hold->rail && std::abs(spot.At(hold->along, 0).y - rung) < .001f && std::abs(hold->aside - out * .12f) < .001f,
                  "the nearest rung, where the hand is along it");
            Check(hold->way == (side ? -1 : 1), "with the thumb inward");
        }
        const auto rail = core::TakeLadder(spot, {kThumbUp, {out * .25f, rung + .1f, -.45f}}, side);
        Check(rail && rail->rail && std::abs(rail->aside - out * .22f) < .001f && rail->way == 1 &&
                  std::abs(spot.At(rail->along, 0).y - rung - .1f) < .001f,
              "a rail at the very height of the hand");
        // At the corner of a rung and a rail the fist says which of them it is for.
        const core::Vec3 corner{out * .19f, rung + .02f, -.48f};
        Check(core::TakeLadder(spot, {kThumbUp, corner}, side)->rail, "a fist with the thumb up is for the rail");
        Check(!core::TakeLadder(spot, {kInward[side], corner}, side)->rail, "and one across is for the rung");
        // A fist that points at the ladder is square to both. It turns the usual way.
        Check(core::TakeLadder(spot, {{}, {out * .10f, rung, -.45f}}, side)->way == (side ? -1 : 1), "a pointing fist turns inward");
        for (const core::Vec3 away : {core::Vec3{out * .12f, rung, -.20f}, core::Vec3{out * .12f, rung, -.80f},
                                      core::Vec3{out * .40f, rung, -.45f}, core::Vec3{out * .12f, spot.At(9.3f, 0).y, -.5f},
                                      core::Vec3{out * .12f, spot.foot.y - .3f, -.5f}, core::Vec3{NAN, rung, -.45f}})
            Check(!core::TakeLadder(spot, {kInward[side], away}, side), "nothing away from the ladder");
    }
    auto bare = spot;
    bare.width = 0;
    const auto hold = core::TakeLadder(bare, {kThumbUp, {.21f, rung + .02f, -.48f}}, 1);
    Check(hold && !hold->rail, "a ladder without rails has only rungs");
}

// Hands are as far apart before a narrow ladder as before a wide one, 25 cm to each side.
void ANarrowLadder() {
    const auto spot = Upright(5, kNarrow);
    const float rung = spot.At(17 * core::kRungGap + .03f, 0).y;
    for (const std::size_t side : {0u, 1u}) {
        const float out = side ? 1.f : -1.f;
        for (const float aside : {.02f, .12f, .25f, .33f}) {
            for (const float up : {-.12f, 0.f, .12f}) {
                for (const auto& fist : {kThumbUp, kInward[side]}) {
                    const core::Vec3 hand{out * aside, rung + up, -.42f};
                    const auto hold = core::TakeLadder(spot, {fist, hand}, side);
                    Check(hold && std::abs(hold->aside) <= kNarrow / 2 + .001f, "a hand beside a narrow ladder takes it");
                    Check(std::abs(spot.At(hold->along, 0).y - hand.y) < .13f, "at its own height");
                }
            }
        }
        Check(!core::TakeLadder(spot, {kThumbUp, {out * .40f, rung, -.42f}}, side), "but not from an arm away");
    }
}

void TheGloveLiesOnTheBar() {
    auto spot = Upright();
    // One that leans away, seen a little from the side.
    const auto lean = core::Multiply(About({0, 1, 0}, 25), About({1, 0, 0}, -15));
    spot.across = core::Rotate(lean, {1, 0, 0});
    spot.up = core::Rotate(lean, {0, 1, 0});
    for (const bool rail : {false, true}) {
        for (const int way : {1, -1}) {
            for (const float roll : {-40.f, 0.f, 70.f}) {
                const core::LadderHold hold{rail, 5.53f, .1f, way};
                const auto bar = (rail ? spot.up : spot.across) * static_cast<float>(way);
                // A wrist that is up to 60 degrees off the bar, and turned about it.
                const auto along = core::RotationBetween({0, 0, -1}, bar);
                const auto own = core::Multiply(core::Multiply(About({.6f, .8f, 0}, 55), About(bar, roll)), along);
                const auto glove = core::LadderGrip(spot, hold, {own, {.3f, .2f, -.1f}});
                Check(core::Length(core::Rotate(glove.orientation, {0, 0, -1}) - bar) < .001f, "the bar runs through the fist");
                Check(core::Length(glove.position - spot.At(5.53f, .1f)) < .001f, "and the palm is on it");
                const auto turned = core::Multiply(glove.orientation, core::Conjugate(own));
                const float least = std::acos(std::clamp(core::Dot(core::Rotate(own, {0, 0, -1}), bar), -1.f, 1.f));
                Check(std::abs(2 * std::acos(std::min(1.f, std::abs(turned.w))) - least) < .003f, "with no turn that is not needed");
            }
        }
    }
    // The rungs were found a little higher after the hand had closed: it goes along, and stays on its own one.
    spot.first = .06f;
    Check(core::Length(core::LadderGrip(spot, {false, 5.53f, 0, 1}, {}).position - spot.At(5.56f, 0)) < .001f, "a hand keeps its rung");
}

// The game climbs in whole steps. It takes a push after a moment, and goes on while the stick is up at the end of one.
struct Game {
    float step = .28f, speed = .95f;
    bool blocked = false;
    float body = 5, left = 0;
    int way = 0;
    unsigned pushed = 0;
    std::vector<int> steps;

    void Frame(int stick, unsigned ms) {
        if (left <= 0) {
            pushed = stick ? pushed + ms : 0;
            if (stick && pushed >= 90 && !blocked) {
                left = step;
                way = stick;
                steps.push_back(stick);
            }
        }
        if (left > 0) {
            const float moved = std::min(left, speed * static_cast<float>(ms) / 1000);
            left -= moved;
            body += moved * static_cast<float>(way);
            if (left < 1e-5f) {
                left = 0;
                pushed = stick == way ? 90 : 0;
            }
        }
    }
};

struct Player {
    core::LadderClimb climb;
    Game game;
    core::GripSample hands{};
    core::Vec3 head;
    float width = .44f;
    std::uint64_t now = 1000;
    unsigned ms = 11;
    int stick = 0;
    unsigned pushed_ms = 0, rested_ms = 1000, shortest_turn = 1000;
    int last_way = 0;
    float farthest = 0;  // from a glove to its controller

    explicit Player(unsigned frame_ms = 11, float step = .28f) : ms(frame_ms) {
        game.step = step;
        for (std::size_t side = 0; side < 2; ++side) hands.grips[side] = core::Pose{kInward[side], {side ? .12f : -.12f, 0, -.42f}};
        Wait(100);
    }
    void Frame(bool fresh = true) {
        now += ms;
        const auto spot = Upright(game.body, width);
        stick = climb.Step(now, hands, head, fresh ? std::optional(spot) : std::nullopt, fresh);
        if (stick) {
            if (last_way && last_way != stick) shortest_turn = std::min(shortest_turn, rested_ms);
            last_way = stick;
            rested_ms = 0;
            pushed_ms += ms;
        } else rested_ms += ms;
        for (std::size_t side = 0; side < 2; ++side) {
            const auto& hold = climb.hold(side);
            if (hold && hands.grips[side])
                farthest = std::max(farthest, core::Length(hands.grips[side]->position - spot.At(hold->along, hold->aside)));
        }
        game.Frame(stick, ms);
    }
    void Wait(unsigned time) { for (unsigned at = 0; at < time; at += ms) Frame(); }
    float& Y(std::size_t side) { return hands.grips[side]->position.y; }
    void Take(std::size_t side, float y) {
        hands.curls[side].grip = 0;
        Y(side) = y;
        Wait(60);
        hands.curls[side].grip = 1;
        Wait(60);
    }
    void Move(std::size_t side, float up, float speed = .6f) {
        const int frames = std::max(1, static_cast<int>(1000 * std::abs(up) / speed / static_cast<float>(ms)));
        const float from = Y(side);
        for (int i = 1; i <= frames; ++i) {
            Y(side) = from + up * static_cast<float>(i) / static_cast<float>(frames);
            Frame();
        }
    }
};

void HandOverHand() {
    struct Pull { float metres, speed; };
    for (const unsigned ms : {8u, 11u, 14u, 17u, 33u}) {
        for (const float step : {.25f, .28f}) {
            for (const auto [metres, speed] : {Pull{.25f, .6f}, Pull{.35f, .6f}, Pull{.35f, 1.2f}, Pull{.30f, .15f}, Pull{.45f, .5f}}) {
                for (const int way : {1, -1}) {
                    Player p(ms, step);
                    const float from = p.game.body;
                    for (int i = 0; i < 8; ++i) {
                        const std::size_t side = i % 2;
                        p.Take(side, way > 0 ? -.1f : -.1f - metres);
                        Check(p.climb.hold(side).has_value(), "a hand that closes at the ladder holds it");
                        p.hands.curls[1 - side].grip = 0;
                        p.Move(side, static_cast<float>(-way) * metres, speed);
                    }
                    p.Wait(900);
                    const float climbed = (p.game.body - from) * static_cast<float>(way), pulled = 8 * metres;
                    if (std::abs(climbed - pulled) > .30f)
                        std::fprintf(stderr, "%u ms, step %.2f, pull %.2f at %.2f, way %d: %.2f of %.2f\n", ms, step, metres, speed, way, climbed, pulled);
                    Check(std::abs(climbed - pulled) <= .30f, "the player climbs as far as the hands pull, to a step");
                    Check(std::ranges::all_of(p.game.steps, [&](int each) { return each == way; }), "with no step the other way");
                    Check(p.farthest < .55f, "and each glove stays within reach of its hand");
                    Check(!p.stick, "and rests at the end");
                }
            }
        }
    }
}

void NoStepWithoutAPull() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Player still(ms);
        still.Take(1, -.1f);
        for (int i = 0; i < 400; ++i) {
            still.Y(1) = -.1f + .03f * std::sin(.4f * static_cast<float>(i)) + .02f * std::sin(.07f * static_cast<float>(i));
            still.Frame();
        }
        Check(still.game.steps.empty() && still.climb.Holding(), "a hand that only trembles hangs there");

        Player open(ms);
        open.Move(0, -.4f);
        Check(open.game.steps.empty() && !open.climb.Holding(), "an open hand moves nobody");

        Player closed(ms);
        closed.Y(0) = 1;  // over the reach of anything near it: the closed hand comes to the ladder from outside
        closed.hands.grips[0]->position.z = 0;
        closed.Wait(60);
        closed.hands.curls[0].grip = 1;
        closed.Wait(60);
        closed.Y(0) = -.1f;
        closed.hands.grips[0]->position.z = -.42f;
        closed.Wait(60);
        closed.Move(0, -.4f);
        Check(closed.game.steps.empty() && !closed.climb.Holding(), "a fist that was closed before takes nothing on its way");

        Player nowhere(ms);
        nowhere.Take(0, -.1f);
        nowhere.Move(0, -.05f);
        const float body = nowhere.game.body;
        for (int i = 0; i < 100; ++i) {
            nowhere.now += ms;
            Check(!nowhere.climb.Step(nowhere.now, nowhere.hands, {}, {}, true) || static_cast<unsigned>(i) * ms <= 300,
                  "no push without the ladder");
        }
        Check(!nowhere.climb.Known() && !nowhere.climb.Holding() && nowhere.game.body == body, "a ladder that is gone is let go");
        nowhere.Wait(100);
        nowhere.Move(0, -.3f);
        Check(nowhere.game.steps.empty(), "and the hand opens before it takes the next one");
    }
}

void TheEndOfTheLadder() {
    for (const int way : {1, -1}) {
        Player p;
        p.game.blocked = true;
        p.Take(0, way > 0 ? .1f : -.3f);
        p.Move(0, static_cast<float>(-way) * .42f, 1);
        p.Wait(4000);
        Check(p.pushed_ms > 1400 && p.pushed_ms < 1900, "it pushes against the end for a moment only");
        p.game.blocked = false;
        p.Wait(500);
        Check(p.game.steps.empty(), "and what is left of the pull is gone");
        p.Take(1, way > 0 ? -.1f : -.3f);
        p.hands.curls[0].grip = 0;
        p.Move(1, static_cast<float>(-way) * .25f);
        p.Wait(600);
        Check(p.game.steps == std::vector<int>{way}, "the next pull is a new one");
    }
}

void TurningRound() {
    for (const unsigned ms : {8u, 11u, 17u, 33u}) {
        Player p(ms);
        p.Take(0, 0);
        p.Move(0, -.3f);
        p.Move(0, .5f);
        p.Wait(1200);
        Check(std::ranges::count(p.game.steps, 1) >= 1 && std::ranges::count(p.game.steps, -1) >= 1, "one hand goes up and down again");
        // The game keeps a direction for 0.12 s unless the stick rests in between.
        Check(p.shortest_turn >= 150, "with the stick at rest between the two");
    }
}

void TwoHands() {
    Player both;
    both.Take(0, 0);
    both.Take(1, 0);
    const float from = both.game.body;
    for (int i = 0; i < 45; ++i) {
        for (const std::size_t side : {0u, 1u}) both.Y(side) -= .28f / 45;
        both.Frame();
    }
    both.Wait(900);
    Check(std::abs(both.game.body - from - .28f) < .01f, "two hands pull him once");

    Player elder;
    elder.Take(0, 0);
    elder.Take(1, -.1f);
    elder.Move(0, -.3f);
    elder.Wait(900);
    Check(elder.game.steps == std::vector<int>{1}, "the hand that came first can pull too");
    elder.hands.curls[1].grip = 0;
    elder.Wait(50);
    Check(elder.climb.hold(0) && !elder.climb.hold(1), "and holds on alone");
}

// Knees that bend and a step back take the hands along with the head.
void TheWholeBodyMoves() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        for (const float down : {.35f, -.35f}) {
            Player p(ms);
            p.Take(0, 0);
            const auto all = [&](float by) {
                const int frames = static_cast<int>(800 / ms);
                for (int i = 0; i < frames; ++i) {
                    p.head.y += by / static_cast<float>(frames);
                    p.Y(0) += by / static_cast<float>(frames);
                    p.Frame();
                }
                p.Wait(600);
            };
            all(-down);
            Check(p.game.steps.empty() && p.climb.hold(0), "a squat with the hand on a rung is no pull");
            all(down);
            Check(p.game.steps.empty(), "nor is standing up again");
            p.head.y -= down;
            p.Wait(600);
            Check(p.game.steps.empty(), "and the head alone moves nobody");
            const float from = p.game.body;
            p.Move(0, -.28f);
            p.Wait(900);
            Check(std::abs(p.game.body - from - .28f) < .01f, "the arm still pulls all of its own way");
        }
        // A head that nods with each pull and is never quite still.
        Player p(ms);
        const float from = p.game.body;
        for (int i = 0; i < 8; ++i) {
            const std::size_t side = i % 2;
            p.Take(side, -.1f);
            p.hands.curls[1 - side].grip = 0;
            const int frames = static_cast<int>(600 / ms);
            for (int at = 1; at <= frames; ++at) {
                const float part = static_cast<float>(at) / static_cast<float>(frames);
                p.Y(side) = -.1f - .35f * part;
                p.head.y = .02f * std::sin(6.283f * part) + (at % 2 ? .0003f : -.0003f);
                p.Frame();
            }
        }
        p.Wait(900);
        Check(std::abs(p.game.body - from - 8 * .35f) <= .45f, "and a living head takes little from the pulls");
    }
}

void LostHands() {
    Player p;
    p.Take(0, 0);
    const auto pose = p.hands.grips[0];
    core::GripSample drawn = p.hands;
    p.climb.Draw(drawn);
    Check(drawn.ladder[0] && !drawn.ladder[1] && !drawn.paused, "the hand on the ladder is drawn there, and the other is free");
    p.hands.grips[0].reset();
    p.Wait(500);
    drawn = p.hands;
    p.climb.Draw(drawn);
    Check(drawn.ladder[0] && drawn.grips[0] && drawn.paused == 1, "one that the cameras lose stays on it for a moment");
    p.hands.grips[0] = pose;
    p.Y(0) = -.3f;
    p.Wait(500);
    Check(p.game.steps.empty() && p.climb.hold(0), "and where it is found again is no pull");
    p.hands.grips[0].reset();
    p.Wait(1100);
    Check(!p.climb.Holding(), "but not for ever");

    Player away;
    away.Take(0, 0);
    away.hands.grips[0]->position.z = .2f;
    away.Wait(50);
    Check(!away.climb.Holding(), "an arm that is elsewhere holds nothing");

    Player gap;
    gap.Take(0, 0);
    gap.now += 400;
    gap.Frame();
    Check(!gap.climb.Holding(), "nor does one after a long silence");

    // The game answers a repeated tick with nothing. The hold goes on, and the step is still counted once.
    Player twice;
    twice.Take(0, 0);
    const float from = twice.game.body;
    for (int i = 0; i < 40; ++i) {
        twice.Y(0) -= .25f / 40;
        twice.Frame(i % 2 == 0);
    }
    twice.Wait(900);
    Check(std::abs(twice.game.body - from - .28f) < .01f, "a repeated tick takes nothing away");
}

}  // namespace

int main() {
    WhatAHandTakes();
    ANarrowLadder();
    TheGloveLiesOnTheBar();
    HandOverHand();
    NoStepWithoutAPull();
    TheEndOfTheLadder();
    TurningRound();
    TwoHands();
    TheWholeBodyMoves();
    LostHands();
}
