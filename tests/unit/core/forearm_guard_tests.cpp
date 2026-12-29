// Raised forearms and gestures that must not raise a guard.
#include "core/forearm_guard.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

core::Quat About(core::Vec3 axis, float degrees) {
    const float half = degrees * std::numbers::pi_v<float> / 360;
    return {axis.x * std::sin(half), axis.y * std::sin(half), axis.z * std::sin(half), std::cos(half)};
}

// A hand to its own side, from the eyes, with the forearm this much upright and the thumb on top (or below).
struct Hand {
    float out, up, front, upright;
    bool thumb_up = true, seen = true, loaded = false, fist = true;
};

struct Player {
    core::ForearmGuard guard;
    std::uint64_t now = 1000;
    float facing = 0, looking = 0;  // degrees: the whole body to the left, and the head up

    bool Frame(std::uint64_t ms, Hand left, Hand right, bool head_seen = true) {
        now += ms;
        const auto body = About({0, 1, 0}, facing);
        const core::Vec3 eyes{1.2f, 1.7f, -.4f};
        const auto pose = [&](Hand hand, float side) {
            const float pitch = std::acos(-hand.upright) * 180 / std::numbers::pi_v<float>;
            const auto turned = About({1, 0, 0}, hand.thumb_up ? pitch : -pitch);
            return core::ForearmGuard::Arm{
                hand.seen ? std::optional(core::Pose{core::Multiply(body, turned),
                                                     eyes + core::Rotate(body, {side * hand.out, hand.up, -hand.front})}) : std::nullopt,
                hand.loaded, hand.fist};
        };
        const auto head = core::Pose{core::Multiply(body, About({1, 0, 0}, looking)), eyes};
        guard.Track(now, head_seen ? std::optional(head) : std::nullopt, {pose(left, -1), pose(right, 1)});
        return guard.raised();
    }
    // Milliseconds until the guard is up, or 0 when it never is.
    int Raises(Hand left, Hand right, int ms = 600, int step = 14) {
        for (int t = step; t <= ms; t += step) if (Frame(step, left, right)) return t;
        return 0;
    }
};

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_guard.inl"
#else
// Synthetic stances in metres from the eyes.
constexpr Hand kFist{.08f, -.13f, .20f, .70f}, kOtherFist{.09f, -.12f, .21f, .72f};
constexpr Hand kHigh{.08f, .02f, .18f, .80f}, kOtherHigh{.09f, .01f, .20f, .80f};
constexpr Hand kLow{.08f, -.22f, .22f, .70f}, kOtherLow{.09f, -.21f, .20f, .72f};
constexpr std::pair<Hand, Hand> kBlocks[]{{kFist, kOtherFist}, {kHigh, kOtherHigh}};
constexpr std::pair<Hand, Hand> kChest[]{{{.10f, -.36f, .20f, .7f}, {.10f, -.36f, .20f, .7f}}};
constexpr Hand kWalk{.2f, -.55f, .12f, -.2f}, kOtherWalk{.22f, -.50f, .13f, -.2f}, kRest{.25f, -.70f, .02f, 0};
#endif

void Stances() {
    for (const int step : {33, 14, 11, 8}) {  // 30, 72, 90 and 120 pictures a second
        for (const auto& [left, right] : {std::pair{kFist, kOtherFist}, {kHigh, kOtherHigh}, {kLow, kOtherLow}}) {
            Player p, mirrored;
            const int raised = p.Raises(left, right, 600, step);
            Check(raised > 0 && raised <= 170, "his own stance is a shield within a sixth of a second");
            Check(mirrored.Raises(right, left, 600, step) == raised, "and so is its mirror image");
        }
    }
    for (const auto& [left, right] : kBlocks) {
        Player p, open;
        Check(p.Raises(left, right, 600, 42) > 0, "each block of his counts");
        auto loose = left;
        loose.fist = false;
        Check(!open.Raises(loose, right), "and needs both fists closed");
    }
    for (const auto& [left, right] : kChest) {
        Player p;
        Check(!p.Raises(left, right, 2000, 42), "his fists at the chest are no guard");
    }
    Player wide;
    Check(!wide.Raises({.20f, -.17f, .20f, .60f}, {.20f, -.17f, .20f, .60f}), "nor are two fists far from each other");
    for (const float facing : {90.f, 180.f, -120.f}) {
        Player p;
        p.facing = facing;
        Check(p.Raises(kFist, kOtherFist) > 0, "whichever way the player stands in the room");
    }
    for (const float looking : {-75.f, -30.f, 35.f, 75.f}) {
        Player p;
        p.looking = looking;
        Check(p.Raises(kFist, kOtherFist) > 0, "and with the head bent to the ground or the sky");
    }
}

void Unsteady() {
    Player p;
    Check(p.Raises(kFist, kOtherFist) > 0, "raise the arms");
    bool held = true;
    for (int i = 0; i < 400; ++i) {
        const float t = i * .014f;
        auto left = kFist, right = kOtherFist;
        left.up += .03f * std::sin(9 * t), left.front += .03f * std::sin(7 * t + 1), left.upright += .12f * std::sin(5 * t);
        right.up += .03f * std::sin(8 * t + 2), right.out += .03f * std::sin(11 * t), right.upright += .12f * std::sin(6 * t + 1);
        held &= p.Frame(14, left, right);
    }
    Check(held, "hands that shake by three centimetres keep the shield up");
    auto lower = kOtherFist;
    lower.up = -.27f, lower.upright = .34f;
    for (int i = 0; i < 100; ++i) held &= p.Frame(14, kFist, lower);
    Check(held, "one forearm may sink");
    Player uneven;
    Check(uneven.Raises(lower, kFist) > 0, "and may be lower from the start");
    for (int i = 0; i < 12; ++i) held &= p.Frame(14, kFist, kWalk);
    for (int i = 0; i < 30; ++i) held &= p.Frame(14, kFist, kOtherFist);
    Check(held, "an arm that drops out for a sixth of a second and returns changes nothing");
}

void OutOfSight() {
    for (const bool head : {true, false}) {
        Player p;
        Check(p.Raises(kFist, kOtherFist) > 0, "raise the arms");
        auto lost = kFist;
        lost.seen = false;
        bool held = true;
        for (int i = 0; i < 20; ++i) held &= p.Frame(14, lost, kOtherFist, head);  // 280 ms
        Check(held, "a hand the cameras lose for a quarter of a second stays where it was");
        held = false;
        for (int i = 0; i < 25; ++i) held = p.Frame(14, lost, kOtherFist, head);  // 630 ms by now
        Check(!held, "but not for good");
        Check(p.Raises(kFist, kOtherFist) > 0, "and the shield is back as soon as both are seen again");
    }
    Player gap;
    Check(gap.Raises(kFist, kOtherFist) > 0 && !gap.Frame(2000, kFist, kOtherFist), "after a pause the arms have to wait again");
    Check(!gap.Frame(14, kWalk, kOtherWalk) && gap.Raises(kFist, kOtherFist) > 0, "and then count again");
    Player back;
    back.Raises(kFist, kOtherFist);
    back.now = 500;
    Check(!back.Frame(1, kFist, kOtherFist), "a clock that runs backwards starts over");
}

void Loaded() {
    Hand crate{.18f, -.38f, .25f, -.2f, true, true, true};
    Player p;
    Check(p.Raises(crate, kOtherFist) > 0, "the free arm shields while the other holds a piece up, however that hand is turned");
    auto open = kOtherFist;
    open.fist = false;
    Player beside;
    Check(beside.Raises(crate, open) > 0, "with an open hand as well");
    crate.up = -.60f;
    Player hanging, both, other;
    Check(!hanging.Raises(crate, kOtherFist), "a piece carried low is no shield");
    crate.up = -.38f;
    Check(!both.Raises(crate, crate), "nor are two pieces");
    Check(!other.Raises(crate, kOtherWalk), "nor a piece held up beside an arm that is not");
}

void Lowering() {
    Player p;
    Check(p.Raises(kFist, kOtherFist) > 0, "raise the arms");
    int ms = 0;
    while (ms < 1000 && p.Frame(14, kWalk, kOtherWalk)) ms += 14;
    Check(ms > 0 && ms <= 210, "arms that go down let go within a fifth of a second");
}

void NoShield() {
    const auto never = [](const char* what, const std::function<void(Player&, float, bool&)>& move) {
        for (const int step : {33, 14, 8}) {
            Player p;
            bool raised = false;
            for (int t = 0; t < 4000; t += step) move(p, t / 1000.f, raised), p.now += step;
            Check(!raised, what);
        }
    };
    const auto still = [&](const char* what, Hand left, Hand right) {
        never(what, [=](Player& p, float, bool& raised) { raised |= p.Frame(0, left, right); });
        never(what, [=](Player& p, float, bool& raised) { raised |= p.Frame(0, right, left); });
    };
    still("arms that hang or walk", kWalk, kOtherWalk);
    still("arms at rest", kRest, kRest);
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_watch_poses.inl"
#else
    constexpr std::pair<Hand, Hand> kReading[] {
        {{-.1f, -.30f, .20f, .2f, false}, kWalk},
        {{-.1f, -.10f, .20f, .6f, false}, kOtherWalk},
    };
#endif
    still("a wrist across the chest", kReading[0].first, kReading[0].second);
    still("a wrist held higher, thumb down", kReading[1].first, kReading[1].second);
    still("a finger on a wrist that is held up", {-.05f, -.20f, .30f, .20f, false}, {.05f, -.18f, .34f, .20f});
    still("one hand at the ear", {.13f, -.05f, .02f, .80f}, kOtherWalk);
    still("one hand at the ear beside a raised arm", {.13f, -.05f, .06f, .80f}, kOtherFist);  // as far in front as an ear reaches
    still("both hands at the ears", {.13f, -.05f, .02f, .80f}, {.13f, -.05f, .02f, .80f});
    still("one hand at the mouth", {.02f, -.10f, .12f, .60f}, kOtherWalk);
    still("a gun or a tool aimed with both hands", {.02f, -.20f, .45f, .10f}, {.08f, -.22f, .28f, .15f});
    still("handlebars", {.30f, -.45f, .40f, .10f}, {.30f, -.45f, .40f, .10f});
    still("two hands out for a grip in front", {.15f, -.15f, .60f, .45f}, {.15f, -.15f, .60f, .45f});
    still("hands on the straps", {.18f, -.42f, .15f, .40f}, {.18f, -.42f, .15f, .40f});
    still("hands over the head", {.15f, .30f, .20f, .90f}, {.15f, .30f, .20f, .90f});
    // Arms that swing in a run, from the hip to the chin, bent and against each other.
    for (const float rate : {1.4f, 2.2f, 3.f}) {
        const auto swing = [rate](float t, float phase) {
            const float s = .5f + .5f * std::sin(2 * std::numbers::pi_v<float> * rate * t + phase);
            return Hand{.17f, -.62f + .42f * s, -.12f + .42f * s, -.1f + .8f * s};
        };
        for (const float apart : {2.4f, std::numbers::pi_v<float>, 3.9f}) {  // half a stride, give or take an eighth
            never("arms that swing in a run", [&](Player& p, float t, bool& raised) { raised |= p.Frame(0, swing(t, 0), swing(t, apart)); });
        }
    }
    // Thrown up over the head and down again, at 1.3 metres a second.
    never("arms thrown up over the head", [](Player& p, float t, bool& raised) {
        const float u = std::min(1.f, std::fmod(t, 2.f) < 1 ? std::fmod(t, 2.f) / .7f : (2 - std::fmod(t, 2.f)) / .7f);
        const Hand hand{.16f, -.55f + .90f * u, .22f, -.2f + 1.1f * u};
        raised |= p.Frame(0, hand, hand);
    });
    // Both hands from the hips to the headset and down again, a little under half a second each way.
    never("hands on their way to the headset", [](Player& p, float t, bool& raised) {
        const float u = std::min(1.f, std::fmod(t, 2.f) < 1 ? std::fmod(t, 2.f) / .45f : (2 - std::fmod(t, 2.f)) / .45f);
        const Hand hand{.17f - .04f * u, -.60f + .58f * u, .16f - .12f * u, -.2f + .9f * u};
        raised |= p.Frame(0, hand, hand);
    });
    Player lost;
    for (int i = 0; i < 100; ++i) Check(!lost.Frame(14, kFist, kOtherFist, false), "without a head there is nothing to shield");
}

}  // namespace

int main() {
    Stances();
    Unsteady();
    OutOfSight();
    Loaded();
    Lowering();
    NoShield();
    if (!failures) std::puts("forearm guard: ok");
    return failures ? 1 : 0;
}
