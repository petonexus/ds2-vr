// The R42 comparison (own.single 1) with known arms. The player defaults are covered by one_eye_steady.
#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "ds2/hand_cargo.h"
#include "ds2/one_eye.h"

namespace {

using namespace ds2::one_eye;
constexpr std::array<core::Frustum, 2> kFields{{{-1.2f, 1.2f, -1.2f, 1.2f}, {-1.2f, 1.2f, -1.2f, 1.2f}}};
constexpr core::Vec3 kEyes{0, .1f, 1.7f};
std::atomic<double> g_arms = 1, g_none = 0;
double g_starts = -1;
int g_failures = 0;
ds2::HandsNow g_body{};
double g_walked = 0, g_speed = 0;
unsigned g_told = 3;  // the arms that the pictures are told of. 4: both, and each time one that nobody can follow
float g_comes = 0;    // metres that the hand goes up and down, once in .9 seconds

void Check(bool ok, const char* what) { std::printf("%s: %s\n", ok ? "ok" : "FAIL", what), g_failures += !ok; }

// His right hand, its knuckles there in the axes of his body: x right, y ahead, z up. Its controller is `short_by` metres farther on.
// `aside`: how far it is swung from there while the elbow stays.
void Hold(core::Vec3 knuckles, float short_by = 0, float aside = 0) {
    const auto elbow = knuckles - core::Vec3{-.08f, .32f, .15f};
    knuckles.x += aside;
    const auto wrist = knuckles - core::Vec3{0, .1f, .03f};
    g_body.limbs[1] = core::LimbNow{elbow, wrist, {1, 0, 0}}, g_body.glove_knuckles[1] = knuckles;
    g_body.drawn_palms[1] = core::PalmNow{}, g_body.drawn_palms[1]->at = knuckles;
    g_body.palms[1] = knuckles + core::Vec3{0, short_by, 0};
}

// So many milliseconds with a pair in every 33 and the arms told in every 11. B: both eyes. The hand is at `at`, or goes to and fro beside it at 1.5 m/s, inwards.
std::string Pairs(int milliseconds, core::Vec3 at, bool quick = false, float short_by = 0, bool drawn = true) {
    std::string out;
    const auto began = GetTickCount64();
    auto pair = began;
    for (auto now = began; now - began < static_cast<std::uint64_t>(milliseconds); Sleep(10), now = GetTickCount64()) {
        const float t = static_cast<float>(now - began) * .001f, aside = quick ? .15f * (std::sin(10 * t) - 1) : 0;
        Hold(at + core::Vec3{0, 0, g_comes * std::sin(7 * t)}, short_by, aside);
        TellArms(now, g_body);
        if (now < pair || !drawn) continue;
        pair = now + 33;
        decima::ViewFrustum eye{};
        eye.axis_forward = {0, 1, 0}, eye.axis_right = {1, 0, 0}, eye.axis_up = {0, 0, 1};
        static auto before = now;
        g_walked += g_speed * static_cast<double>(now - std::exchange(before, now)) * .001;
        eye.position[1] = static_cast<std::remove_reference_t<decltype(eye.position[1])>>(g_walked);
        out += Choose({eye, eye}, kFields, true) == Way::Both ? 'B' : '1';
        core::LimbsPosed limbs;
        static unsigned epoch = 0;
        epoch += g_told == 4;
        for (unsigned side = 0; side < 2; ++side) if (g_told == 4 || g_told >> side & 1) limbs[side].emplace().epoch = epoch;
        LimbsTold(limbs);
    }
    return out;
}
bool OneIn(const std::string& pairs) { return !pairs.empty() && pairs.find('B') == std::string::npos; }
// The quickness of a hand is known only after its first places, and a pair may still go by the one before.
bool BothIn(const std::string& pairs) { return pairs.size() > 6 && pairs.substr(6).find('1') == std::string::npos; }

}  // namespace

int main() {
    SetEnvironmentVariableW(L"DS2VR_ONE_EYE", L"1");
    SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", L"1");
    live::Host host{};
    host.value = [](const char* name, double start) -> const std::atomic<double>* {
        static const std::atomic<double> compare = 1;
        if (!std::strcmp(name, "own.single")) return &compare;
        if (!std::strcmp(name, "own.arms")) return g_starts = start, &g_arms;
        return !std::strcmp(name, "own.near") ? &g_none : nullptr;
    };
    Hear(&host);
    Check(g_starts == 2, "it starts with the walk, and leaves both eyes for a quick hand");
    Begin(), Ready(true);
    g_body.held = decima::HandState{.action = 1};
    g_body.body = {{}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    g_body.head = core::Pose{core::FromAxes({1, 0, 0}, {0, 0, 1}, {0, -1, 0}), kEyes}, g_body.room = *g_body.head;
    g_body.limbs[0] = core::LimbNow{{-.25f, 0, 1.1f}, {-.27f, 0, .9f}, {-1, 0, 0}}, g_body.glove_knuckles[0] = core::Vec3{-.27f, .02f, .82f};  // it hangs
    g_body.drawn_palms[0] = core::PalmNow{}, g_body.palms[0] = g_body.drawn_palms[0]->at;
    constexpr core::Vec3 kBefore{.1f, .5f, 1.6f}, kHip{.25f, .1f, .9f};

    Pairs(600, kBefore);
    Check(KnowsArms() && OneIn(Pairs(500, kBefore)), "one eye for a hand at rest in view");
    Check(OneIn(Pairs(600, kBefore, true)), "and as it goes fast, where its arm is known");
    g_speed = 1.5;
    Check(OneIn(Pairs(600, kBefore)), "and on a walk with it in view");
    g_arms = 2;
    Check(KnowsArms() && OneIn(Pairs(600, kBefore)), "also with own.arms 2");
    g_speed = 0;
    Pairs(500, kBefore);
    Check(BothIn(Pairs(600, kBefore, true)), "which leaves both for the quick hand");
    g_speed = 1.5, Pairs(600, kBefore);
    g_arms = 0;
    Check(!KnowsArms() && BothIn(Pairs(600, kBefore)), "for which both are drawn with own.arms 0");
    g_speed = 0;
    Pairs(500, kBefore);
    Check(BothIn(Pairs(600, kBefore, true)), "as for the quick hand");
    g_arms = 1;

    Pairs(600, kHip);
    const auto comes = Pairs(900, kBefore, true);
    std::printf("a quick hand comes into view: %s\n", comes.c_str());
    Check(comes.find('B') < 4 && std::ranges::count(comes, 'B') >= 5, "both as a quick hand comes into view: the made eye has never seen it");
    Check(comes.size() > 12 && comes.substr(comes.size() - 6) == "111111", "and one again though it stays quick");

    Pairs(600, kHip), Pairs(250, kBefore, true, 0, false);
    const auto late = Pairs(300, kBefore, true);
    std::printf("it came while no picture was drawn: %s\n", late.c_str());
    Check(late.starts_with("BBBB"), "both too where the time went by without a picture of it");

    Pairs(500, kBefore);
    Check(BothIn(Pairs(600, kBefore, true, .08f)), "both where the hand stops short of its controller: nobody knows that arm");
    g_told = 1, Pairs(500, kBefore);
    Check(BothIn(Pairs(600, kBefore, true)), "and where the pictures cannot be told where it was");
    g_told = 2, Pairs(500, kBefore);
    Check(OneIn(Pairs(600, kBefore, true)), "which does not matter for the arm out of view");
    g_told = 3, Pairs(500, kBefore);
    g_body.elsewhere = 2;
    Check(BothIn(Pairs(600, kBefore, true)), "and where it is closed on something");
    g_body.elsewhere = 0;
    Pairs(500, kBefore);
    g_speed = 1.5, g_comes = .12f;
    const auto over = Pairs(900, {.1f, .5f, 1.4f});
    std::printf("more and more of a sleeve comes in: %s\n", over.c_str());
    Check(std::ranges::count(over, 'B') * 4 > std::ssize(over), "both while more of a sleeve comes in over the edge");
    g_comes = .01f, Pairs(500, {.1f, .5f, 1.4f});
    Check(OneIn(Pairs(900, {.1f, .5f, 1.4f})), "and one where that is next to nothing");
    g_comes = 0, g_told = 4, Pairs(500, kBefore);
    Check(BothIn(Pairs(600, kBefore)), "both where the arm of the picture before is another one");
    g_told = 3, g_speed = 0, Pairs(500, kBefore);
    // He looks 50 degrees down as he walks: his chest and his feet are in view, and of those nobody knows how they went.
    const float c = std::cos(.87f), s = std::sin(.87f);
    g_body.head->orientation = core::FromAxes({1, 0, 0}, {0, s, c}, {0, -c, s});
    g_speed = 1.5;
    Check(BothIn(Pairs(600, {.1f, .4f, 1.2f})), "and on a walk with his legs in view");
    std::printf(g_failures ? "one eye, known arms: %d checks failed\n" : "one eye, known arms: all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
