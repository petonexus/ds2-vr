// Which eyes the game draws with the option of one eye, and what the frames before count for.
#include "ds2/hand_cargo.h"
#include "ds2/one_eye.h"
#include "ds2/eyes.h"
#include "ds2/picture_form.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

namespace {

using ds2::one_eye::Way;

// Exercise the R42 changes of kind explicitly. The player defaults are covered by one_eye_steady.
const std::atomic<double>* Compare(const char* name) {
    static const std::atomic<double> compare = 1;
    return !std::strcmp(name, "own.single") ? &compare : nullptr;
}

// What a pair was drawn by before R42: one common field, and an arm that rests in view is no reason for both eyes.
bool Before(const char* name) { return !std::strcmp(name, "own.field") || !std::strcmp(name, "own.near"); }

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "one eye: %s (%s)\n", why, ds2::one_eye::Counted().why);
    std::exit(1);
}

// How many pairs were counted for this reason since `before`.
std::uint64_t For(const ds2::one_eye::Counts& before, std::string_view what) {
    const auto now = ds2::one_eye::Counted();
    for (std::size_t i = 0; i < now.whys.size(); ++i) if (now.whys[i].what == what) return now.whys[i].pairs - before.whys[i].pairs;
    Check(false, "there is such a reason");
    return 0;
}

constexpr std::array<core::Frustum, 2> kFields{{{-1.2f, 1, -1, 1}, {-1, 1.2f, -1, 1}}}, kSame{{{-1.2f, 1.2f, -1, 1}, {-1.2f, 1.2f, -1, 1}}};

decima::EyeViews Looking(double degrees) {
    decima::ViewFrustum eye{};
    const double a = degrees / 57.29578;
    eye.axis_forward = {static_cast<float>(std::sin(a)), static_cast<float>(std::cos(a)), 0};
    eye.axis_right = {static_cast<float>(std::cos(a)), static_cast<float>(-std::sin(a)), 0};
    eye.axis_up = {0, 0, 1};
    return {eye, eye};
}

std::string Ways(int frames, double degrees = 0, double step = 0) {
    std::string out;
    decima::EyeRecords pair{};
    for (int i = 0; i < frames; ++i) {
        if (step != 0) Sleep(10);
        const auto way = ds2::one_eye::Choose(Looking(degrees + i * step), kSame, true);
        ds2::one_eye::Sent(pair);
        out += way == Way::Both ? 'B' : way == Way::Left ? 'L' : 'R';
    }
    return out;
}

}  // namespace

int main() {
    using namespace ds2::one_eye;
    SetEnvironmentVariableW(L"DS2VR_ONE_EYE", L"1");
    SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", L"1");
    Check(Asked() && Begin(), "the form of the picture draws one eye");
    // First with one field for both eyes, which is a trial's now.
    static std::atomic<double> none = 0;
    live::Host one_field{};
    static std::atomic<double> grows = 1;  // own.across
    one_field.value = [](const char* name, double) -> const std::atomic<double>* { return !std::strcmp(name, "own.across") ? &grows : Before(name) ? &none : Compare(name); };
    Hear(&one_field);
    const auto field = [](const std::array<core::Frustum, 2>& wanted) {
        const auto now = SameField({kFields, .06f}).fields;
        return !std::memcmp(&now, &wanted, sizeof now);
    };
    Check(Ways(6) == "BBBBBB", "both eyes until the other one can be made");
    Check(field(kFields), "and each with its own field");
    Ready(true);
    Check(Choose(Looking(0), kFields, true) == Way::Both, "still both while each eye sees with a field of its own");
    Check(field(kSame), "but from now on they get one that holds both");
    const auto lens = SameField({kFields, .06f});
    Check(lens.own && !std::memcmp(&*lens.own, &kFields, sizeof kFields), "and the lens still says what each eye is to be shown of it");
    Check(Ways(5) == "LRLRL", "then the left one first, whose own last picture is one pair old, and in turn");

    ds2::SetEyeScale(.8f);
    Check(Alone() && ds2::EyeScale() == .8f, "with nothing found for one eye it is drawn as large as both");
    Check(ds2::FindEyeScale(.9f) && ds2::EyeScale() == .9f, "a share found for one eye holds while one is drawn");
    Riding(true);
    Check(Ways(1) == "R" && !Alone() && ds2::EyeScale() == .8f, "a vehicle asks for the share of both eyes at once");
    Check(Ways(3) == "LBB", "and gets both of them with the first pair that has it");
    Riding(false);
    Check(Ways(1) == "B" && ds2::EyeScale() == .9f, "the same the other way when he gets off");
    Check(Ways(4) == "BLRL", "and one again two pairs later");
    const auto before_ride = Counted();
    Riding(true);
    auto kinds = Ways(4);
    Riding(false);
    kinds += Ways(4);
    Check(std::ranges::count(kinds, 'B') == 4 && Counted().both - before_ride.both == 4 && Counted().single - before_ride.single == 4, "each pair is counted once");
    Check(For(before_ride, "riding") == 4, "and one with both eyes for what its size was told by, also after he got off");
    // As the renderer does it: the size is told before the kind is chosen, for the pair after.
    const auto apart = [](int pairs) {
        int wrong = 0;
        float drawn = 0, next = 0;
        for (int i = 0; i < pairs; ++i) {
            Riding(i / 7 % 2 == 1 || i % 11 == 0);  // long rides, and flickers of one pair
            drawn = std::exchange(next, ds2::EyeScale());
            const bool alone = Choose(Looking(0), kSame, true) != Way::Both;
            wrong += i > 3 && drawn != (alone ? .9f : .8f);
        }
        Riding(false), Ways(4);
        return wrong;
    };
    Check(apart(200) == 0, "no pair is drawn with the size of the other kind, however he gets on and off");
    static std::atomic<double> step = 1, single = 1;
    live::Host host{};
    host.value = [](const char* name, double) -> const std::atomic<double>* { return !std::strcmp(name, "own.step") ? &step : !std::strcmp(name, "own.relief") ? &none : &single; };
    Hear(&host);
    step = 0;
    Check(apart(200) > 60, "which many were, until R39");
    step = 2;
    Check(Ways(2) != "BB" && OneSize(), "a trial gives both kinds one size");
    Riding(true);
    Check(Ways(3) == "BBB" && ds2::EyeScale() == .9f, "the lone eye's, and then no kind waits");
    Riding(false);
    Check(Ways(4).find('B') == std::string::npos, "nor on the way back");
    // Wider than its tile: in steps of sixteen pixels, as the card has time, and only for an eye with a field of its own that the larger DLSS makes.
    static std::atomic<double> field_of_its_own = 1, wider = 1;
    static double wide_at_start = -1;
    step = 1;
    host.value = [](const char* name, double otherwise) -> const std::atomic<double>* {
        return !std::strcmp(name, "own.across") ? (wide_at_start = otherwise, &wider) : !std::strcmp(name, "own.field") ? &field_of_its_own : otherwise == 0 ? &none : &step;
    };
    Hear(&host);
    constexpr int kBoth = 3584;
    const auto width = [](float share, float least = 1) { return LoneWidth(kBoth, share, least); };
    Check(wide_at_start == 0, "it starts as large as each of both eyes");
    Check(Ways(2) != "BB" && width(1.1f) == 0 && MostShare(1, .8f) == 1, "not before the larger DLSS has made one");
    Check(ds2::EyeScale() == .9f && ds2::LoneEyeHasItsOwnSize(), "until then what the card has time for goes to height and width alike");
    Enlarged(true);
    Check(!width(1.1f), "nor before the card has room for its pictures");
    ds2::TellCardRoom(5000, false, GetTickCount64());
    Check(width(1.1f) == 2160 && width(1.2248f) == 2688 && width(9) == 2688, "as wide as the share says, up to what the larger DLSS makes");
    Check(!width(1) && !width(.9f) && !width(0), "at the least that he chose or less it has its tile");
    // He chose 80 %. The width comes first and leaves the size of the game's picture alone.
    Check(ds2::EyeScale() == .8f && !ds2::LoneEyeHasItsOwnSize(), "now the height stays what he chose");
    Check(width(.9f, .8f) == 2256 && !width(.8f, .8f) && !width(0, .8f), "and the same pixels stand side by side");
    for (float share = .8f; share < .8f * 1.2248f; share += .025f) Check(LoneSizeOf(share, .8f).height == .8f, "all the way up to half as many again");
    Check(LoneSizeOf(.8f * 1.2248f, .8f).height == .8f && width(.8f * 1.2248f, .8f) == 2688, "to the very last step of it");
    Check(std::abs(LoneSizeOf(1.1f, .8f).height - .898f) < .001f && width(1.1f, .8f) == 2688, "then the height goes on, at the full width");
    Check(LoneSizeOf(1.2248f, .8f).height == 1, "to all of it");
    Check(MostShare(1, .8f) > 1.22f && std::abs(MostShare(.8f, .8f) - .98f) < .001f, "the width needs no room of the height's");
    Riding(true);
    Check(Ways(1) == "B" && ds2::EyeScale() == .8f, "so no pair waits for another size when he gets on");
    Riding(false);
    Check(Ways(1) != "B", "nor when he gets off");
    wider = 1.25;
    Check(width(1.1f) == 2240 && LoneWidth(2867, 0, .8f) == 1776 && MostShare(1, .8f) == 1 && ds2::EyeScale() == .9f, "a trial says how wide");
    wider = 0;
    Check(!width(1.1f) && MostShare(1, .8f) == .8f, "off the watch has nothing to find for it");
    Check(ds2::EyeScale() == .8f && !ds2::LoneEyeHasItsOwnSize(), "and what it had found before counts for nothing: it is as large as each of both");
    wider = 1, field_of_its_own = 0;
    Check(!width(1.1f) && MostShare(1, .8f) == 1, "nor with the common field");
    field_of_its_own = 1;
    Enlarged(false);
    Check(!width(1.1f) && MostShare(1, .8f) == 1, "nor once DLSS has refused");
    Enlarged(true), Riding(true);
    Check(Ways(3).ends_with("B") && !width(1.1f), "and never a pair with both eyes");
    Riding(false);
    Check(!Ways(3).ends_with("B") && width(1.1f) == 2160, "(back to one eye)");
    Enlarged(false, true), Enlarged(true);
    Check(!width(1.1f) && MostShare(1, .8f) == 1, "a wide one that DLSS refused is not tried again, though it makes those of a tile");
    Hear(&host);
    Check(!width(1.1f), "nor when the same mod asks for its numbers again");
    Hear(nullptr), Hear(&host);
    Check(width(1.1f) == 2160, "until the mod starts anew");
    Hear(nullptr);
    Check(!width(1.1f) && MostShare(1, .8f) == .8f && field(kFields), "which has to be asked for, but not its own field");
    Enlarged(false);
    Ways(4);
    Hear(&one_field);
    ds2::SetEyeScale(.95f);
    Check(ds2::EyeScale() == .95f, "but never below what the player chose for both");
    ds2::HoldEyeScale(.85f);
    Check(ds2::EyeScale() == .85f && !ds2::FindEyeScale(.9f), "what a trial holds goes for both kinds");
    ds2::HoldEyeScale({});

    Missed();
    Check(Ways(6) == "BBBBLR", "after a pair that did not come whole both eyes start anew");
    Check(Choose(Looking(0), kSame, false) == Way::Both, "the first pair after something else has both");
    Check(Ways(5) == "BBBLR", "and so have the next three");
    Rest();
    Check(Ways(5) == "BBBBL", "the same after the pairs ended");

    Rained(GetTickCount64());
    Check(Ways(3) == "BBB", "both while it rains");
    Rained(GetTickCount64() - 1900);
    Check(Ways(1) == "B", "also in a short pause of the rain");
    Rained(GetTickCount64() - 2100);
    Check(Ways(2) != "BB", "and one again once it has stopped");
    Ways(6);
    static std::atomic<double> two = 2, heeds = 1;
    host.value = [](const char* name, double) -> const std::atomic<double>* {
        return !std::strcmp(name, "own.single") ? &two : !std::strcmp(name, "own.rain") ? &heeds : Before(name) ? &none : nullptr;
    };
    Hear(&host);
    Rained(GetTickCount64());
    Check(Ways(3).find('B') == std::string::npos, "one eye in the rain where a trial wants one everywhere");
    heeds = 2;
    Check(Ways(3) == "BBB" && std::string_view(Counted().why) == "rain", "and both where it asks for that too");
    heeds = 0;
    Check(Ways(3).find('B') == std::string::npos, "and never when the rain is not heeded");
    Hear(&one_field);
    Ways(6);

    const auto before_turn = Counted();
    // Fifteen degrees in ten milliseconds or more: on a busy computer Sleep took over thirty, and up to a hundred are fast enough.
    Check(Ways(4, 5, 15) == "BBBB", "both while the view turns fast");
    Check(std::string_view(Counted().why) == "a fast turn", "and it says so");
    Check(Ways(6, 50) == "BBBBLR", "and for a few pairs after it");
    Check(For(before_turn, "a fast turn") == 8 && Counted().both - before_turn.both == 8, "all of them counted for the turn");
    // Pairs do not come evenly: 60 degrees a second, of which most fall between two pairs that come at once.
    std::string uneven;
    for (int i = 0; i < 8; ++i) {
        if (i % 2 == 0) Sleep(30);
        uneven += Ways(1, 50 + i / 2 * 1.8 + (i % 2 ? 1.8 : .6));
    }
    Check(uneven == "LRLRLRLR", "a slow look stays one eye, however the pairs come");

    // Four centimetres in 16 ms: two and a half metres a second. Then a lean of one millimetre. By the clock, for on a busy computer Sleep takes long.
    auto going = [at = 0.f, last = std::chrono::steady_clock::now()](int frames, float step, const std::array<core::Frustum, 2>& fields = kSame) mutable {
        std::string out;
        decima::EyeRecords pair{};
        for (int i = 0; i < frames; ++i) {
            Sleep(10);
            const auto now = std::chrono::steady_clock::now();
            const float way_a_pair = step * std::chrono::duration<float, std::milli>(now - std::exchange(last, now)).count() / 16;
            auto eyes = Looking(27);
            eyes.left.position[1] = eyes.right.position[1] = at += way_a_pair;
            const auto way = Choose(eyes, fields, true);
            Sent(pair);
            out += way == Way::Both ? 'B' : way == Way::Left ? 'L' : 'R';
        }
        return out;
    };
    going(6, 0);
    Check(going(8, .04f) == "BBBBBBBB", "both while he walks: his sleeves go with him and the ground does not");
    Check(std::string_view(Counted().why) == "a walk with the arms in view", "and it says so");
    Check(field(kSame), "with the field that they had: a short walk does not make the game choose its far ground twice");
    Check(going(6, 0).substr(4) == "LR", "one again a few pairs after he stands");
    going(100, .04f);
    Check(field(kSame), "nor does a long one");
    Riding(true);
    going(100, .04f);
    Check(field(kFields), "after three seconds of a ride each has its own field, as without the option");
    Riding(false);
    Check(going(6, 0, kFields) == "BBBBBB" && field(kSame), "until one eye is enough again, which waits for the common one");
    Check(going(8, .001f).find('B') == std::string::npos, "and while he only leans");
    // As it starts: no common field, on foot and on a ride.
    static std::atomic<double> keeps = 1;
    host.value = [](const char* name, double) -> const std::atomic<double>* { return !std::strcmp(name, "own.field") ? &keeps : Compare(name); };
    Hear(&host);
    Check(going(8, 0, kFields).find('B') == std::string::npos && field(kFields), "with a field of its own each eye goes on alone");
    going(6, .04f, kFields);
    Check(going(6, 0, kFields).substr(4) == "LR" && field(kFields), "and nothing waits for another one after a walk");
    keeps = 0;
    Check(going(4, 0, kFields).ends_with("BB") && field(kSame), "without it the common one comes back, for which both are drawn");
    Hear(&one_field);
    going(8, 0);

    // The same walk with the arms hanging, then with a hand that comes up. The head's own axes: right, up, backwards.
    const auto tell = [&](float hand, float ahead, bool holds = false) {
        const Line arm{{{.2f, -.5f, 0}, {.25f, hand, -ahead}}};
        Arms(GetTickCount64(), {&arm, 1}, holds);
    };
    const auto walk = [&](int frames, float hand, float ahead, bool holds = false) {
        std::string out;
        for (int i = 0; i < frames; ++i) tell(hand, ahead, holds), out += going(1, .04f);
        return out;
    };
    const auto one_again = [&] {  // however busy the computer is
        for (int i = 0; i < 300; ++i) if (walk(4, -.8f, .1f).find('B') == std::string::npos) return true;
        return false;
    };
    Check(walk(1, -.8f, .1f) == "B", "both when the arms have only just gone down");
    Check(one_again(), "then a walk is drawn with one eye");
    Check(walk(1, -.45f, .3f) == "B", "both from the first pair in which a hand is near the lower edge, still outside it");
    Check(Counted().arms > 0 && Counted().arms < .12f, "which is told in metres");
    Check(walk(1, -.8f, .1f) == "B", "and not one again at once when it goes");
    Check(one_again(), "but a little later");
    Check(walk(1, -.8f, .1f, true) == "B", "both with a thing in a hand");
    Check(one_again(), "and one when it is put away");
    Sleep(250);
    Check(going(6, .04f).substr(4) == "BB", "both when nobody says any more where the arms are");

    // A body that stands and looks ahead, its arms hanging, in the axes of the model: x right, y ahead, z up.
    Choose(Looking(0), {{{-2, 2, -1.6f, 1.6f}, {-2, 2, -1.6f, 1.6f}}}, true);  // as tall as a headset's
    ds2::HandsNow body{};
    body.held = decima::HandState{.action = 1};
    const core::Vec3 eyes{0, .1f, 1.7f};
    const auto look = [&](float down) {
        const float c = std::cos(down), s = std::sin(down);
        body.head = core::Pose{core::FromAxes({1, 0, 0}, {0, s, c}, {0, -c, s}), eyes};
    };
    for (std::size_t side = 0; side < 2; ++side) {
        const float out = side ? 1.f : -1.f;
        body.limbs[side] = core::LimbNow{{.18f * out, 0, 1.45f}, {.25f * out, 0, 1.15f}, {out, 0, 0}};
        body.glove_knuckles[side] = core::Vec3{.27f * out, .1f, .85f};
    }
    look(0), TellArms(GetTickCount64(), body);
    Check(Counted().arms > .12f, "a standing body is out of sight of eyes that look ahead");
    look(.6f), TellArms(GetTickCount64(), body);
    Check(Counted().arms < .12f, "and in sight of eyes that look down");
    look(0), body.glove_knuckles[1] = core::Vec3{.2f, .4f, 1.5f}, TellArms(GetTickCount64(), body);
    Check(Counted().arms < 0, "a lifted hand is inside the picture");

    // The made eye's outlines have crumbs, so an arm that rests well in view may ask for both eyes, until it is all out again.
    static const std::atomic<double> asks = 1;
    live::Host by_arm{}, as_it_starts{};
    as_it_starts.value = [](const char* name, double) -> const std::atomic<double>* { return !std::strcmp(name, "own.field") ? &none : nullptr; };
    by_arm.value = [](const char* name, double) -> const std::atomic<double>* { return !std::strcmp(name, "own.field") ? &none : !std::strcmp(name, "own.near") ? &asks : Compare(name); };
    Hear(&by_arm), Ways(1);  // and from here on the field of Ways
    const auto rests = [&](float hand) {
        for (int i = 0; i < 8; ++i) Sleep(30), tell(hand, .42f);
        return Ways(6);
    };
    Check(rests(-.3f) == "BBBBBB" && std::string_view(Counted().why) == "an arm in view", "both while a hand rests in view, and it says why");
    Check(rests(-.4f) == "BBBBBB", "also when only its edge is left in view");
    Check(rests(-.8f).substr(4).find('B') == std::string::npos, "one when it is out");
    Check(rests(-.4f).substr(4).find('B') == std::string::npos, "and still one when only its edge comes in");
    Hear(&as_it_starts);
    Check(rests(-.3f).substr(4).find('B') == std::string::npos, "it asks for nothing unless own.near says so");
    // Where both eyes make the pairs late, an arm at rest gives way until it has gone; here each pair takes far longer than its time.
    Hear(&by_arm), rests(-.8f), Sleep(1100), Ways(1);
    PairLasts(1e-9);
    const auto yields = Counted().yields;
    Check(rests(-.3f) == "BBBBBB", "an arm that comes up has both eyes also while pairs are late");
    Ways(60);
    Check(rests(-.3f).substr(4).find('B') == std::string::npos && Counted().yields == yields + 1, "it gives way when they stay late, once");
    Check(rests(-.8f) != "" && rests(-.3f).find('B') == std::string::npos, "and is no new arm a quarter of a second later");
    rests(-.8f), Sleep(1100), Ways(1);
    Check(rests(-.3f) == "BBBBBB", "but it is after a second out of view");
    for (int i = 0; i < 10; ++i) tell(-.3f, .42f), Ways(6);
    Check(Ways(6).find('B') == std::string::npos, "which gives way again");
    live::Host stays{};
    stays.value = [](const char* name, double) -> const std::atomic<double>* { return !std::strcmp(name, "own.field") || !std::strcmp(name, "own.yield") ? &none : !std::strcmp(name, "own.near") ? &asks : Compare(name); };
    Hear(&stays);
    const auto held = Counted().yields;
    Check(rests(-.3f) == "BBBBBB" && Ways(80).find_first_not_of('B') == std::string::npos && Counted().yields == held, "with own.yield 0 both eyes stay, whatever the pace, and nothing is counted");
    Hear(&by_arm);
    Check(rests(-.3f) == "BBBBBB" && Counted().yields == held, "and the pairs before it was on again say nothing");
    // With own.relief both eyes are drawn for as long as the pairs come in time, and the lone eye keeps its least size.
    live::Host relieves{};
    relieves.value = [](const char* name, double) -> const std::atomic<double>* { return !std::strcmp(name, "own.field") || !std::strcmp(name, "own.near") ? &none : !std::strcmp(name, "own.relief") ? &asks : Compare(name); };
    rests(-.8f), Hear(&one_field), Ways(6), PairLasts(1000, .5f);
    Check(Ways(4).find('B') == std::string::npos && Counted().reliefs == 0, "one eye without it");
    Hear(&relieves);
    const auto fits = Counted();
    Check(Ways(200).substr(2).find_first_not_of('B') == std::string::npos && For(fits, "both eyes keep the pace") > 190 && Counted().his, "both while they keep the pace, however long, and the form is no longer on its way");
    PairLasts(1e-9, .83f);
    Ways(80);
    Check(Ways(6).find('B') == std::string::npos && Counted().reliefs == 1, "one when they stay late on a full card, once");
    Check(MostShare(1, .8f) == .8f, "which does not grow into the room that both wait for");
    const Line quick{{{.2f, -.5f, 0}, {.25f, -.3f, -.42f}}};
    Arms(GetTickCount64(), {&quick, 1}, false, 9);
    Check(Ways(6).substr(4) == "BB" && std::string_view(Counted().why) == "a quick hand in view", "and what he does asks for both as it did");
    Hear(&one_field), rests(-.8f), Ways(6), Hear(&relieves), PairLasts(1000, .5f);
    Check(Ways(6).substr(2) == "BBBB", "switched off and on it begins anew");
    PairLasts(0), Hear(&one_field), Ways(6);
    const Line legs{{{0, -.45f, -.1f}, {0, -.3f, -1.2f}}};
    Hear(&by_arm);
    for (int i = 0; i < 8; ++i) Sleep(30), Arms(GetTickCount64(), {&legs, 1}, false, 0, 1);
    Check(Counted().arms < -.05f && Ways(6).substr(4).find('B') == std::string::npos, "his legs on the ground ask for nothing");
    Hear(&one_field);
    // Over his shoulder he sees the frame on his back.
    const auto ahead = body.head;
    body.body = {{}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    Choose(Looking(0), {{{-2, 2, -1.6f, 1.6f}, {-2, 2, -1.6f, 1.6f}}}, true);
    body.head = core::Pose{core::FromAxes({0, 1, 0}, {0, 0, 1}, {1, 0, 0}), eyes};  // to the left
    body.glove_knuckles[1] = core::Vec3{.27f, .1f, .85f}, TellArms(GetTickCount64(), body);
    Check(Counted().arms < -.05f, "the frame on his back is in view of eyes that look aside");
    body.head = ahead, body.glove_knuckles[1] = core::Vec3{.2f, .4f, 1.5f};

    // The lifted hand goes 20 cm in a tenth of a second, then 2, then his body turns under a hand that stays before him. `jump`: it turns that far in
    // one update, and as in the game the arms still stand on the body of the update before, while `body` is the new one.
    body.limbs[0].reset();
    const auto swing = [&](float step, float turn = 0, float jump = 0) {
        const auto turned = [&](int i) { return turn * static_cast<float>(i) / 10 + (i >= 7 ? jump : 0); };
        Sleep(250);  // what came before is too old to count
        const auto began = GetTickCount64();
        std::string out;
        for (int i = 0; i <= 10; ++i) {
            const float x = .1f + step * static_cast<float>(i) / 10, a = turned(i), c = std::cos(a), s = std::sin(a), b = jump != 0 ? turned(i + 1) : a;
            body.body.right = {std::cos(b), std::sin(b), 0}, body.body.forward = {-std::sin(b), std::cos(b), 0};  // so in the model the hand and the arm go the other way round
            const auto placed = [&](core::Vec3 at) { return core::Vec3{at.x * c + at.y * s, at.y * c - at.x * s, at.z}; };
            body.head->position = placed(eyes);
            body.room = core::Pose{core::FromAxes(placed({1, 0, 0}), {0, 0, 1}, placed({0, -1, 0})), placed(eyes)};
            body.limbs[1]->to = placed({x, .2f, 1.4f}), body.glove_knuckles[1] = placed({x, .3f, 1.45f});
            TellArms(began + static_cast<std::uint64_t>(i) * 10, body);
        }
        for (int i = 0; i < 5; ++i) out += Ways(1);
        return out;
    };
    Rest(), Ways(4);
    Check(swing(.02f).find('B') == std::string::npos, "one eye while the hands go slowly");
    Check(swing(0, .8f).find('B') == std::string::npos, "and while he turns with a hand held out");
    Check(swing(0, 0, .14f).find('B') == std::string::npos, "and while he turns by 8 degrees in one update, as in his log of 26 December 2026");
    live::Host by_body{};
    by_body.value = [](const char* name, double) -> const std::atomic<double>* {
        return !std::strcmp(name, "own.room") || Before(name) ? &none : Compare(name);
    };
    Hear(&by_body);
    Check(swing(0, 0, .14f) == "BBBBB", "for which both eyes were drawn until R41, though the hand rests");
    Hear(&one_field);
    Sleep(350), Ways(8);
    const auto since = GetTickCount64();
    for (int i = 0; i <= 20; ++i) {  // no pause at the change, as in a trial
        if (i == 10) Hear(&by_body);
        TellArms(since + static_cast<std::uint64_t>(i) * 10, body);
    }
    Check(Ways(5).find('B') == std::string::npos, "a hand at rest does not count as quick when the axes are changed by hand");
    Hear(&one_field);
    // The elbow goes 6 cm in a tenth of a second and the hand rests: 70 cm before it that is 1.2 m/s, at its fingertips .2.
    const auto bends = [&] {
        Sleep(350), Ways(8);
        const auto began = GetTickCount64();
        for (int i = 0; i <= 10; ++i) {
            body.limbs[1]->to = {.1f + .006f * static_cast<float>(i), .2f, 1.4f}, body.glove_knuckles[1] = core::Vec3{.1f, .3f, 1.45f};
            TellArms(began + static_cast<std::uint64_t>(i) * 10, body);
        }
        return Ways(5);
    };
    body.body = {{}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, body.room = core::Pose{core::FromAxes({1, 0, 0}, {0, 0, 1}, {0, -1, 0}), eyes}, body.head->position = eyes;
    Check(bends().find('B') == std::string::npos, "one eye while an empty hand rests under an elbow that moves");
    body.elsewhere = 2;
    Check(bends() == "BBBBB", "both where the same hand is closed on something");
    body.elsewhere = 0;
    live::Host by_gun{};
    by_gun.value = [](const char* name, double) -> const std::atomic<double>* {
        return !std::strcmp(name, "own.empty") || Before(name) ? &none : Compare(name);
    };
    Hear(&by_gun);
    Check(bends() == "BBBBB", "and for the empty one too, as until R41");
    Hear(&one_field);
    Sleep(350), Ways(8);
    const auto before_hand = Counted();
    Check(swing(.2f) == "BBBBB", "both while a hand goes fast in the picture");
    Check(For(before_hand, "a quick hand in view") == 5 && Counted().both - before_hand.both == 5, "counted for the hand");
    Check(std::string_view(Counted().why) == "a quick hand in view" && Counted().his, "and it says so");
    static std::atomic<double> never = 9;
    host.value = [](const char* name, double) -> const std::atomic<double>* {
        return !std::strcmp(name, "own.quick") ? &never : Before(name) ? &none : Compare(name);
    };
    Hear(&host);
    Sleep(350), Ways(8);  // the hand of before, told up to 100 ms ahead, is forgotten, and the pairs that it still asked for are over
    Check(swing(.2f).find('B') == std::string::npos, "one eye for the same hand where a trial says that it is not quick");
    Hear(&one_field);
    Check(swing(.2f) == "BBBBB", "and both again after the trial");
    Sleep(350);
    TellArms(GetTickCount64(), body);
    Check(Ways(6).substr(4) != "BB", "and one again soon after");
    // The other arm rests in view, and this hand goes 20 cm aside in a tenth of a second: at his hip, or with its knuckles `high`.
    const auto beside = [&](float high) {
        body.limbs[0] = core::LimbNow{{-.18f, 0, 1.45f}, {-.2f, .2f, 1.4f}, {-1, 0, 0}}, body.glove_knuckles[0] = core::Vec3{-.2f, .4f, 1.5f};
        body.limbs[1]->from = {.18f, 0, high - .3f};
        Sleep(350), Ways(8);
        const auto began = GetTickCount64();
        for (int i = 0; i <= 10; ++i) {
            const float x = .1f + .02f * static_cast<float>(i);
            body.limbs[1]->to = {x, .4f, high - .3f}, body.glove_knuckles[1] = core::Vec3{x, .4f, high};
            TellArms(began + static_cast<std::uint64_t>(i) * 10, body);
        }
        return Ways(5);
    };
    static std::atomic<double> itself = 1;
    live::Host by_each{};
    by_each.value = [](const char* name, double start) -> const std::atomic<double>* {  // the game answers with the start value that it was asked with
        return !std::strcmp(name, "own.each") ? (itself = start, &itself) : Before(name) ? &none : Compare(name);
    };
    Hear(&by_each);
    Check(beside(.4f) == "BBBBB", "as it starts, both for a quick hand out of view while the other arm is in it");
    itself = 1;
    Check(beside(.4f).find('B') == std::string::npos, "with own.each 1 one eye for a quick hand out of view, though the other arm is in it");
    Check(Counted().arms < 0, "(which it is)");
    Check(beside(1.155f) == "BBBBB", "both while its fingertips are 11 cm beside the picture and its knuckles 17");
    body.elsewhere = 2;
    Check(beside(.4f) == "BBBBB", "and where it is closed on something, that may reach into it");
    body.elsewhere = 0;
    Hear(&one_field);
    Sleep(350);  // and that is forgotten

    // The row of shifts of an eye in turn: inside the pixel, spread over it, and its own.
    Rest();
    Ways(4);
    float low = 1, high = -1;
    for (int i = 0; i < 32; ++i) {
        Ways(1);
        const auto shift = ShiftOf({.25f, -.125f});
        Check(std::abs(shift[0]) <= .5f && std::abs(shift[1]) <= .5f, "the shift stays inside the pixel");
        low = std::min(low, shift[0]), high = std::max(high, shift[0]);
    }
    Check(low < -.3f && high > .3f, "and goes over all of it");

    Number(77);
    Drew(1234);
    const auto turn = TurnOf(77);
    Check(turn && turn->way != Way::Both && turn->spans[1][1] == 1.2f && !TurnOf(78), "a frame is found by its number");
    Check(Single(1234) && !Single(1235), "and its picture by the number of the draw");
    Check(Single(0), "a picture that came too late to be placed counts as the last one: half of it is empty");
    Choose(Looking(27), kSame, false), Drew(1236);
    Check(!Single(0) && !Single(1236) && Single(1234), "which has both eyes now");
    decima::dlss::Constants constants{};
    const auto put = [&](std::array<float, 2> shift) { std::copy_n(reinterpret_cast<const unsigned char*>(shift.data()), 8, reinterpret_cast<unsigned char*>(constants.bytes.data()) + 0x140); };
    put({.25f, .125f});  // the game tells DLSS the second one the other way round
    Check(Tell(constants, *turn), "the game's own number is where it belongs");
    std::array<float, 2> told{};
    std::copy_n(reinterpret_cast<const unsigned char*>(constants.bytes.data()) + 0x140, 8, reinterpret_cast<unsigned char*>(told.data()));
    Check(told[0] == turn->shift[0] && told[1] == -turn->shift[1], "DLSS is told the shift that was drawn, each axis the game's way round");
    put({.4f, .125f});
    Check(!Tell(constants, *turn), "a number that is not the game's is left alone");

    // The headset's own field, and the common one that its last heads were sent with. Then the headset stops for a moment.
    const ds2::EyeLens plain{kFields, .06f}, common{kSame, .06f};
    const auto drawn = [](std::uint64_t serial, const ds2::EyeLens& lens, std::uint64_t says) {
        const auto got = ds2::LensOfPair(serial);
        return got && !std::memcmp(&got->fields, &lens.fields, sizeof lens.fields) && ds2::PairLens() == says;
    };
    ds2::SetEyeLens(plain);
    ds2::RecordEyeLens(35, plain);
    ds2::RecordEyeLens(36, common);
    Check(drawn(35, plain, 35), "a pair has the lens of its head and says so");
    Check(drawn(0, common, 36) && drawn(99, common, 36), "one whose head came too late keeps the last lens and says which: the field must not jump");
    struct { std::uint64_t serial; } sent[]{{0}, {35}, {36}};
    std::span heads(sent);
    Check(ds2::DrawnThrough(heads, ds2::PairLens()) == &sent[2] && !ds2::DrawnThrough(heads, 34), "and is shown with the field of that one");
    ds2::SetEyeLens({});
    ds2::SetEyeLens(plain);
    Check(drawn(0, plain, 0), "but not one of the session before");
    return 0;
}
