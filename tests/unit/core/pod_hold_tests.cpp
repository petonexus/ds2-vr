// The pod in both hands: it starts where the animation has it, goes and turns with the gloves, and goes back.
#include "core/pod_hold.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

using core::Length;
using core::Placed;
using core::Pose;
using core::Quat;
using core::Vec3;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "pod_hold: %s\n", why);
    std::exit(1);
}
Quat Turn(Vec3 axis, float degrees) {
    const float half = degrees * .008726646f;
    const auto s = axis * (std::sin(half) / Length(axis));
    return {s.x, s.y, s.z, std::cos(half)};
}
float Apart(Quat a, Quat b) {  // degrees
    const float dot = std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
    return 2 * std::acos(std::fmin(1.f, dot)) * 57.29578f;
}
bool Near(Vec3 a, Vec3 b, float most = .002f) { return Length(a - b) < most; }

constexpr float kFrameMs = 1000.f / 90;
constexpr Vec3 kRight{1, 0, 0}, kAhead{0, 1, 0}, kUp{0, 0, 1};  // the axes of the game: Z is up

// The animation: the pod 40 cm ahead at the height of the belly, a hand low on each side of it, and rocking by itself a little.
core::PodHold::Hands Animated(Vec3 sway = {}) {
    core::PodHold::Hands hands;
    hands.pod = {Turn(kUp, 20), Vec3{0, .40f, 1.05f} + sway};
    hands.animated = {Pose{Turn(kAhead, 35), Vec3{-.14f, .36f, 1.f} + sway}, Pose{Turn(kAhead, -35), Vec3{.14f, .36f, 1.f} + sway}};
    hands.grips = {Pose{Turn(kAhead, 15), {-.12f, .36f, .97f}}, Pose{Turn(kAhead, -10), {.13f, .37f, .98f}}};
    hands.body = {};
    return hands;
}
Vec3 Middle(const std::array<Pose, 2>& both) { return (both[0].position + both[1].position) * .5f; }

core::PodHold Held() {
    core::PodHold hold;
    for (int i = 0; i < 60; ++i) hold.Follow(Animated(), true, kFrameMs);
    return hold;
}

void Taking() {
    core::PodHold hold;
    auto hands = Animated();
    Check(!hold.holds() && hold.part() == 0, "at first the pod is the game's");
    hold.Follow(hands, false, kFrameMs);
    Check(!hold.holds() && hold.part() == 0, "and it stays so while the hands do not have it");
    hold.Follow(std::nullopt, true, kFrameMs);
    Check(!hold.holds(), "or are not seen");
    float before = 0;
    Vec3 last = hands.pod.position;
    for (int i = 0; i < 45; ++i) {
        hold.Follow(hands, true, kFrameMs);
        Check(hold.holds() && hold.part() >= before, "the hands take it, little by little");
        const auto at = hold.Between(hands.pod);
        Check(Length(at.position - last) < .01f, "without a jump");
        before = hold.part(), last = at.position;
    }
    Check(hold.part() == 1, "and have it in under half a second");
    Check(Near(Middle(hold.gloves()), Middle(hands.grips)), "the gloves are where the hands are");
    Check(Apart(hold.pod().orientation, hands.pod.orientation) < .5f, "the pod stays upright, whatever way the wrists came");
    // The gloves lie on it as the hands of the animation do.
    const auto lies = Placed(core::Inverse(hands.pod), hands.animated[1]), glove = Placed(core::Inverse(hold.pod()), hold.gloves()[1]);
    Check(Near(lies.position, glove.position) && Apart(lies.orientation, glove.orientation) < .2f, "each on its own side of the pod");
}

void Moving() {
    auto hold = Held();
    auto hands = Animated();
    const auto from = hold.pod();
    // The animation rocks its own hands. The player's stand still, and so does the pod.
    for (int i = 0; i < 30; ++i) hold.Follow(Animated({.03f * std::sin(i * .3f), 0, .02f * std::cos(i * .3f)}), true, kFrameMs);
    Check(Near(hold.pod().position, from.position, .004f) && Apart(hold.pod().orientation, from.orientation) < .5f,
          "hands at rest keep the pod at rest while the animation rocks");
    // 22 cm to the side and back, as his widest rock on 22 December.
    for (int i = 0; i <= 40; ++i) {
        const Vec3 to{.22f * std::sin(i * .157f), 0, .03f * std::sin(i * .314f)};
        auto moved = hands;
        for (auto& grip : moved.grips) grip.position = grip.position + to;
        hold.Follow(moved, true, kFrameMs);
        Check(Near(hold.pod().position, from.position + to), "it goes as far as the hands go, in the same frame");
        Check(Near(Middle(hold.gloves()), Middle(moved.grips)), "and the gloves stay on it");
    }
    // One hand up and the other one down tips it by as much as the line between them.
    auto tipped = hands;
    tipped.grips[0].position = tipped.grips[0].position + Vec3{0, 0, .05f};
    tipped.grips[1].position = tipped.grips[1].position - Vec3{0, 0, .05f};
    hold.Follow(tipped, true, kFrameMs);
    const float tip = Apart(hold.pod().orientation, from.orientation);
    Check(tip > 18 && tip < 25, "one hand higher than the other tips it");
    Check(core::Rotate(hold.pod().orientation, core::Rotate(core::Conjugate(from.orientation), kRight)).z < -.3f, "down on the side of the lower hand");
    // Both wrists turned about the line between the hands roll it with them.
    auto rolled = hands;
    for (auto& grip : rolled.grips) grip.orientation = core::Multiply(Turn(kRight, 25), grip.orientation);
    hold.Follow(rolled, true, kFrameMs);
    const float roll = Apart(hold.pod().orientation, from.orientation);
    Check(roll > 23 && roll < 27, "both wrists roll it");
    // One wrist alone does half of it, and a wrist that turns about another line does nothing.
    rolled.grips[1] = hands.grips[1];
    hold.Follow(rolled, true, kFrameMs);
    Check(std::abs(Apart(hold.pod().orientation, from.orientation) - 12.5f) < 1.5f, "one wrist half as much");
    // A player who turns round takes it along: his hands and his chest go round together.
    auto round = hands;
    const auto turn = Turn(kUp, 90);
    const auto about = [&](Pose& pose) { pose = {core::Multiply(turn, pose.orientation), core::Rotate(turn, pose.position)}; };
    for (auto& grip : round.grips) about(grip);
    for (auto& grip : round.animated) about(grip);
    about(round.pod);
    round.body = turn;
    hold.Follow(round, true, kFrameMs);
    Check(Near(hold.pod().position, core::Rotate(turn, from.position), .004f) && Apart(hold.pod().orientation, core::Multiply(turn, from.orientation)) < 1,
          "a turn of the whole body takes it round");
}

// In run S075 the hands took the pod while the animation still turned it: that way stayed, a third of a turn off.
void Arriving() {
    core::PodHold hold;
    const auto coming = [](float ms) {
        auto hands = Animated();
        const float left = std::fmax(0.f, 1 - ms / 900);
        const auto turned = Turn({.3f, .2f, 1}, 126 * left);
        const auto from = hands.pod.position;
        for (auto* pose : {&hands.pod, &hands.animated[0], &hands.animated[1]})
            *pose = {core::Multiply(turned, pose->orientation), from + core::Rotate(turned, pose->position - from) + Vec3{0, -.1f * left, -.15f * left}};
        return hands;
    };
    float ms = 0;
    auto last = hold.Between(coming(0).pod);
    for (; ms < 1600; ms += kFrameMs) {
        const auto hands = coming(ms);
        hold.Follow(hands, true, kFrameMs);
        const auto now = hold.Between(hands.pod);
        Check(Apart(now.orientation, last.orientation) < 6, "it turns on into the hands without a jump");
        last = now;
    }
    Check(Apart(hold.pod().orientation, Animated().pod.orientation) < 1, "the pod stands as the animation leaves it, not as it brings it");
    Check(Near(Middle(hold.gloves()), Middle(Animated().grips), .02f), "between the hands");
}

// A picture that stalls for a moment, as the simulator's did twice in that run, or a hand that the headset does not see.
void Losing() {
    auto hold = Held();
    auto tipped = Animated();
    tipped.grips[0].position.z += .05f;
    hold.Follow(tipped, true, kFrameMs);
    const auto pod = hold.pod();
    for (float ms = 0; ms < 430; ms += kFrameMs) {
        hold.Follow(std::nullopt, true, kFrameMs);
        Check(hold.holds() && hold.part() == 1 && Near(hold.pod().position, pod.position) && Apart(hold.pod().orientation, pod.orientation) < .1f,
              "hands that are lost for a moment keep it where it is");
    }
    hold.Follow(tipped, true, kFrameMs);
    Check(Apart(hold.pod().orientation, pod.orientation) < .5f, "and go on with it as they had it");
    for (float ms = 0; ms < 560; ms += kFrameMs) hold.Follow(std::nullopt, true, kFrameMs);
    Check(!hold.holds(), "hands that stay away do not");
}

void Limits() {
    auto hold = Held();
    const auto game = Animated().pod.position;
    const auto to = [&](Vec3 move) {
        auto hands = Animated();
        for (auto& grip : hands.grips) grip.position = grip.position + move;
        hold.Follow(hands, true, kFrameMs);
        return hold.pod().position;
    };
    Check(Length(to({0, .9f, 0}) - game) < core::PodHold::kFarthest + .001f, "arms stretched out do not pull it off its cord");
    Check(to({0, -.5f, 0}).y > game.y - core::PodHold::kNearer - .001f, "and it does not go into the chest");
    Check(Near(Placed(core::Inverse(hold.pod()), hold.gloves()[0]).position,
               Placed(core::Inverse(Animated().pod), Animated().animated[0]).position), "there the gloves stay on the pod, not on the hands");
    auto together = Animated();
    together.grips[1].position = together.grips[0].position + Vec3{.001f, 0, 0};
    hold.Follow(together, true, kFrameMs);
    Check(std::isfinite(Length(hold.pod().position)) && Apart(hold.pod().orientation, Animated().pod.orientation) < 90, "hands that touch turn it no further");
}

// His hands on 22 December: closed 52 cm below the eyes and 3 cm ahead of them, then up by 25 cm and ahead by 22 cm and back,
// some 0.65 s each way. The animation holds the pod higher and well ahead of that.
void His() {
    core::PodHold hold;
    const float eyes = 1.5f;
    auto game = Animated();
    game.pod.position = {0, .30f, eyes - .36f};
    game.animated[0].position = {-.12f, .28f, eyes - .42f}, game.animated[1].position = {.12f, .28f, eyes - .42f};
    const auto hands = [&](float part) {
        auto now = game;
        now.grips[0].position = {-.06f, .03f + .22f * part, eyes - .52f + .25f * part};
        now.grips[1].position = {.07f, .02f + .22f * part, eyes - .51f + .25f * part};
        return now;
    };
    for (int i = 0; i < 60; ++i) hold.Follow(hands(0), true, kFrameMs);
    const auto low = hold.pod().position;
    Check(low.y > game.pod.position.y - core::PodHold::kNearer - .001f && low.y < game.pod.position.y, "hands at the belly have it just ahead of the chest");
    Check(std::abs(Middle(hold.gloves()).z - Middle(hands(0).grips).z) < .002f, "as low as they are");
    float highest = 0, farthest = 0, quickest = 0;
    auto last = low;
    for (int way = 0; way < 8; ++way)
        for (int i = 1; i <= 58; ++i) {
            const float part = .5f - .5f * std::cos(i / 58.f * 3.1415927f);
            hold.Follow(hands(way % 2 ? 1 - part : part), true, kFrameMs);
            const auto at = hold.pod().position;
            quickest = std::fmax(quickest, Length(at - last));
            last = at;
            highest = std::fmax(highest, at.z - low.z), farthest = std::fmax(farthest, at.y - low.y);
        }
    Check(highest > .249f, "it goes up as far as his hands do");
    Check(farthest > .10f, "and visibly ahead");
    Check(quickest < .012f, "and never faster than they go");
    // At the belly it is held off the chest, and there too the animation's own rocking does not move it.
    for (int i = 0; i < 400; ++i) hold.Follow(hands(0), true, kFrameMs);
    const auto still = hold.pod().position;
    for (int i = 0; i < 400; ++i) {
        auto sways = hands(0);
        const Vec3 sway{.05f * std::sin(i * .07f), .03f * std::cos(i * .07f), 0};
        sways.pod.position = sways.pod.position + sway;
        for (auto& hand : sways.animated) hand.position = hand.position + sway;
        hold.Follow(sways, true, kFrameMs);
        Check(Length(hold.pod().position - still) < .012f, "hands at rest have it at rest there as well");
    }
    const auto far = hands(1);
    for (int i = 0; i < 400; ++i) hold.Follow(far, true, kFrameMs);
    Check(Near(Middle(hold.gloves()), Middle(far.grips), .003f), "hands that stay out there have it in the palms");
}

void Giving() {
    auto hold = Held();
    auto hands = Animated();
    for (auto& grip : hands.grips) grip.position = grip.position + Vec3{.2f, 0, .1f};
    hold.Follow(hands, true, kFrameMs);
    auto last = hold.Between(hands.pod).position;
    int frames = 0;
    for (; hold.part() > 0 && frames < 100; ++frames) {
        hold.Follow(hands, false, kFrameMs);
        Check(!hold.holds(), "open hands let go at once");
        const auto at = hold.Between(hands.pod).position;
        Check(Length(at - last) < .03f, "and the pod goes back without a jump");
        last = at;
    }
    Check(Near(last, hands.pod.position) && frames * kFrameMs < 300, "to where the game has it, before the game puts it away");
    // The next hold starts from the way the pod is then, not from the last one.
    auto other = Animated();
    other.pod.orientation = Turn(kUp, -40);
    for (int i = 0; i < 60; ++i) hold.Follow(other, true, kFrameMs);
    Check(Apart(hold.pod().orientation, other.pod.orientation) < 1, "a new hold takes it as it is then");
    // Hands that are lost while it is theirs: it stays there, and goes back with them.
    hold.Follow(std::nullopt, false, kFrameMs);
    Check(!hold.holds() && hold.part() > 0, "lost hands give it back softly as well");
}

}  // namespace

int main() {
    Taking();
    Moving();
    Arriving();
    Losing();
    Limits();
    His();
    Giving();
}
