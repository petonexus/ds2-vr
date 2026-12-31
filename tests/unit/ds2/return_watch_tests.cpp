// The way back from a flat screen when the game's pictures stop, and the reason the status gives for the screen.
#include "ds2/return_watch.h"
#include "ds2/stereo_watch.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "core/sure_press.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "return watch: %s\n", why);
    std::exit(1);
}

using ds2::AwayWatch;
using ds2::ReturnWatch;
using ds2::ScreenReason;

void StereoProblems() {
    ds2::StereoWatch watch;
    using View = ds2::StereoWatch::View;
    using enum View;
    const auto follow = [&](unsigned now, View view, std::string_view reason = {}, unsigned sample = 0, bool stalled = false) {
        return watch.Follow(now, view, now / 20, reason, sample, stalled);
    };
    for (unsigned ms = 100; ms < 5000; ms += 50)
        Check(follow(ms, Inactive, "dynamic", ms).empty(), "menus, panels, fades and loading never diagnose a refusal");
    for (unsigned ms = 5000; ms < 8750; ms += 50)
        Check(follow(ms, Flat, "dynamic", ms).empty(), "a brief wait does not flag stereo");
    Check(follow(8750, Inactive).empty(), "a panel breaks the wait");
    for (unsigned ms = 9000; ms < 13000; ms += 50)
        Check(follow(ms, Flat, "dynamic", ms).empty(), "a fresh interval after the panel");
    Check(follow(13000, Flat, "dynamic", 13000) == "stereo issue start dynamic 4000", "confirmed refusal at first start");
    Check(follow(13050, Flat, "dynamic", 13050).empty() && follow(13100, Inactive).empty(), "one event per incident");
    Check(follow(14500, Stereo) == "stereo recovered" && follow(14550, Stereo).empty(), "only an actual return counts");
    for (unsigned ms = 15000; ms < 25000; ms += 50)
        Check(follow(ms, Flat, "dynamic", 3).empty(), "one stale sample never proves dynamic resolution");
    Check(follow(25000, Flat, "dynamic", 3) == "stereo issue return waiting 10000", "report an unknown return cause honestly");
    Check(follow(25050, Flat, "profile", 4).empty() &&
          follow(25100, Flat, "profile", 5) == "stereo issue return profile 10100", "better evidence replaces a generic wait");
    Check(follow(25200, Stereo) == "stereo recovered", "later recovery reported");
    Check(watch.Follow(25300, Flat, 10, {}, 0, false).empty() &&
          watch.Follow(27300, Flat, 10, {}, 0, true) == "stereo issue return stalled 2000", "a confirmed picture stop");
    watch = {};
    Check(follow(28000, Stereo).empty(), "a different session never inherits an issue");
    for (unsigned ms = 28100; ms <= 34200; ms += 50)
        Check(follow(ms, Flat, ms % 100 ? "sample" : "profile", ms).empty(), "changing evidence never blames a setting");
    Check(follow(34250, Flat, "untrusted", 1).empty(), "unknown text is not exported");
    watch = {};
    for (unsigned ms = 35000; ms < 39000; ms += 50) {
        const bool pending = ms % 100 != 0;
        Check(follow(ms, Flat, pending ? "" : "pico_scale", pending ? 0 : ms).empty(), "allow slow samples");
    }
    Check(follow(39000, Flat, "pico_scale", 39000) == "stereo issue start pico_scale 4000",
          "an intermediate pending sample should not hide two independent refusals");
    Check(follow(39100, Stereo) == "stereo recovered", "recovered after the scale changed");
    Check(follow(39200, Flat, "sample", 41).empty() && follow(43200, Flat, "sample", 42).empty(),
          "distant refusals do not identify a stable cause");
    Check(follow(43250, Flat, "sample", 43) == "stereo issue return sample 4050", "new matching refusals can identify a cause");
    Check(follow(43300, Flat, "dynamic", 44).empty() &&
          follow(43350, Flat, "dynamic", 45) == "stereo issue return dynamic 4150",
          "a later verified profile refusal supersedes an unstable sample");
    Check(follow(43400, Flat, "sample", 46).empty() && follow(43450, Flat, "sample", 47).empty(),
          "a weaker explanation cannot displace the verified cause");
    watch = {};
    for (unsigned ms = 45000; ms < 49000; ms += 50)
        Check(follow(ms, Flat, "dynamic", 7).empty(), "no evidence from duplicate replies");
    Check(follow(49000, Flat, "dynamic", 8).empty(), "re-reading an old sample must not refresh its age");
    Check(follow(49050, Flat, "dynamic", 9) == "stereo issue start dynamic 4050", "two genuinely fresh samples");
    watch.Pause();
    Check(follow(80000, Flat, "dynamic", 10).empty() && follow(80050, Stereo) == "stereo recovered",
          "reconnecting the headset clears the timer but keeps the pending recovery");
    watch = {};
    Check(follow(81000, Flat, "input_scale", 8).empty() && follow(85000, Flat, "input_scale", 8).empty() &&
          follow(85050, Flat, "input_scale", 9).empty(), "an old input size is not a diagnosis");
    Check(follow(85100, Flat, "input_scale", 10) == "stereo issue start input_scale 4100" &&
          follow(85150, Stereo) == "stereo recovered", "confirm a repeated refusal and report its recovery");
}

void FirstPairRetry() {
    using Step = core::StereoStartup::Step;
    core::StereoStartup log;
    for (auto step : {Step::Tracked, Step::Sampling, Step::Requested, Step::Acquired, Step::Submitted, Step::Retry}) {
        const auto event = log.Once(step);
        Check(!event.empty() && core::StereoStartup::Event(event) == event && log.Once(step).empty(),
              "one closed-vocabulary event per observed startup step");
        Check(core::StereoStartup::Event(std::string(event) + " private").empty(), "never export arbitrary startup text");
    }
    using ds2::FirstPairWatch;
    FirstPairWatch watch;
    for (unsigned t = 0; t < 10000; t += 50)
        Check(!watch.Retry("37", 1 + t / 50, t), "let a slow start finish normally");
    Check(!watch.Retry("37", 200, 10000), "a repeated picture cannot trigger the retry");
    Check(watch.Retry("37", 201, 10050), "one attempt after ten seconds of the same idle request");
    watch.Pause();
    for (unsigned t = 10100; t <= 22000; t += 50)
        Check(!watch.Retry("38", t, t), "reopening the display does not rearm the retry");
    for (const auto invalid : {"", "0", "01", "3x", "7 1", "-9", "18446744073709551616"}) {
        watch = {};
        for (unsigned t = 1; t < 12000; t += 100)
            Check(!watch.Retry(invalid, t, t), "only the renderer's positive run ID is eligible");
    }
    for (unsigned interruption = 0; interruption < 6; ++interruption) {
        watch = {};
        for (unsigned t = 1000; t < 11000; t += 100)
            Check(!watch.Retry("1", t, t), "initial interval");
        if (interruption == 0) watch.Pause();
        if (interruption == 1) Check(!watch.Retry("", 10950, 10950), "panel or focus loss");
        if (interruption == 2) Check(!watch.Retry("2", 10950, 10950), "a new request");
        if (interruption == 3) Check(!watch.Retry("1", 1, 10950), "picture counter reset");
        if (interruption == 4) Check(!watch.Retry("1", 10950, 9000), "time went backwards");
        const unsigned next = interruption == 5 ? 11900 : 11000;
        Check(!watch.Retry("1", next, next), "a discontinuity or a long gap starts the wait over");
    }
    watch = {};
    for (unsigned t = 100; t < 15000; t += 100)
        Check(!watch.Retry("1", (std::min)(t, 8000u), t), "frozen native frames belong to ReturnWatch");
    Check(!watch.Retry("1", 15000, 15000), "the first frame after a freeze does not trigger a retry");
}

void MovingRoomScreen() {
    ds2::RoomReturn watch;
    using Step = ds2::RoomReturn::Step;
    using Attempt = ds2::RoomReturn::Attempt;
    constexpr auto delay = ds2::RoomReturn::kWaitMs;
    const auto check = [&](bool room, bool refused, unsigned pictures, unsigned pairs, unsigned now, Step expected) {
        Check(watch.Follow(room, refused ? Attempt::Refused : Attempt::Idle, pictures, pairs, now) == expected, "unexpected room recovery step");
    };
    check(false, true, 5, 9, 100, Step::Wait);
    check(false, true, 200, 9, 112000, Step::Wait);  // still in the terminal
    check(true, true, 205, 9, 113000, Step::Wait);
    check(true, true, 205, 9, 115000, Step::Wait);  // stopped pictures belong to ReturnWatch
    check(true, true, 240, 10, 116000, Step::Wait);  // a new pair resets the clock
    check(true, true, 280, 10, 116000 + delay - 1, Step::Wait);
    check(true, true, 300, 10, 116000 + delay, Step::Sample);
    check(true, false, 340, 10, 119000, Step::Wait);  // restoring or panel up
    check(true, true, 400, 10, 121000, Step::Wait);
    check(true, true, 440, 10, 121000 + delay, Step::Release);
    check(true, false, 450, 10, 124000, Step::Wait);
    check(true, true, 480, 10, 125000, Step::Wait);
    check(true, true, 580, 10, 140000, Step::Wait);  // no repeated camera resets
    check(false, false, 600, 10, 141000, Step::Wait);
    check(true, true, 610, 10, 142000, Step::Wait);
    check(true, true, 650, 10, 142000 + delay, Step::Sample);

    watch = {};
    const auto poll = [&](Attempt attempt, unsigned now, unsigned pairs = 10) {
        return watch.Follow(true, attempt, now / 20, pairs, now);
    };
    for (unsigned now = 1000; now < 2000; now += 100) {
        Check(poll(Attempt::Refused, now) == Step::Wait && poll(Attempt::Sampling, now + 50) == Step::Wait,
              "a pending replacement can carry the timer but cannot trigger recovery");
    }
    Check(poll(Attempt::Sampling, 2050) == Step::Wait && poll(Attempt::Refused, 2100) == Step::Sample,
          "the next actual refusal triggers the first step");
    Check(poll(Attempt::Refused, 2200) == Step::Wait && poll(Attempt::Sampling, 2250) == Step::Wait &&
          poll(Attempt::Refused, 3500) == Step::Wait, "a sample past its deadline breaks the interval");
    Check(poll(Attempt::Sampling, 3900, 11) == Step::Wait && poll(Attempt::Refused, 4000, 11) == Step::Wait &&
          poll(Attempt::Refused, 4500, 11) == Step::Wait, "a new pair during sampling cancels the interval");
    Check(poll(Attempt::Sampling, 4700, 11) == Step::Wait && poll(Attempt::Idle, 4800, 11) == Step::Wait &&
          poll(Attempt::Refused, 5000, 11) == Step::Wait, "the panel or a restore clears a pending interval");
    Check(poll(Attempt::Refused, 5500, 11) == Step::Wait && poll(Attempt::Sampling, 5800, 11) == Step::Wait &&
          poll(Attempt::Refused, 6000, 11) == Step::Release, "a second sustained failure permits one camera release");
    Check(poll(Attempt::Sampling, 6100, 11) == Step::Wait && poll(Attempt::Refused, 7500, 11) == Step::Wait,
          "resampling cannot grant a second camera release");
}

// Steps of 50 ms from `now` until the watch reports a stop. Zero when it does not within `limit`.
std::uint64_t StopsAt(ReturnWatch& watch, std::uint64_t now, std::uint64_t limit, std::uint64_t pictures) {
    for (const auto end = now + limit; now <= end; now += 50) if (watch.Stopped(true, true, pictures, now)) return now;
    return 0;
}

// How long first person stays away after a stop at `at`, with a new picture every 10 ms from `flow` on.
std::uint64_t Rest(ReturnWatch& watch, std::uint64_t at, std::uint64_t flow, std::uint64_t pictures) {
    for (std::uint64_t t = 0; t < 60'000; t += 50)
        if (!watch.Resting(true, pictures + (t > flow ? (t - flow) / 10 : 0), at + t)) return t;
    return 60'000;
}

void ComeBackAsSoonAsThePicturesDo() {
    ReturnWatch watch;
    const auto at = StopsAt(watch, 1000, 14'000, 11'756);  // the frozen count of the ship, held for 14 s
    Check(at == 1000 + ReturnWatch::kStoppedMs, "pictures that stopped are not reported after two seconds");
    Check(watch.Resting(true, 11'756, at) && watch.Resting(true, 11'757, at + 50), "first person comes back with no pictures");
    Check(Rest(watch, at, 0, 11'757) <= 150, "first person waits with the pictures flowing");
    ReturnWatch late;
    Check(Rest(late, StopsAt(late, 1000, 3000, 5), 20'000, 5) - 20'000 <= 150, "first person does not wait for the pictures, or waits after them");
}

// The game changed its picture's size meanwhile, so the count began again.
void CountAnewWhenTheSessionReopens() {
    ReturnWatch watch;
    const auto at = StopsAt(watch, 1000, 3000, 11'756);
    Check(watch.Resting(true, 0, at + 50) && watch.Resting(true, 7, at + 100), "a new count passes for new pictures");
    Check(!watch.Resting(true, 8, at + 150), "a new count never ends the wait");
}

void PictureArrivingAtTheDeadline() {
    ReturnWatch watch;
    constexpr std::uint64_t first = 1000, due = first + ReturnWatch::kStoppedMs;
    Check(!watch.Stopped(true, true, 50, first) && !watch.Stopped(true, true, 50, due - 1), "wait for the full stop interval");
    Check(!watch.Stopped(true, true, 51, due) && watch.Still(due) == 0 && !watch.Resting(true, 51, due),
          "a picture arriving exactly on the deadline keeps first person and clears the old pause");
    const auto reason = [&](std::uint64_t now) {
        return ScreenReason({.head = true, .still_ms = watch.Still(now), .drawing = "whole pairs, none handed over"});
    };
    Check(reason(due + 499) == "waiting for the first whole pair" &&
              reason(due + 500) == "no picture from the game for 500 ms, renderer: whole pairs, none handed over",
          "the report times the new gap and identifies a renderer still producing pairs");
    Check(!watch.Stopped(true, true, 51, due + ReturnWatch::kStoppedMs - 1) &&
              watch.Stopped(true, true, 51, due + ReturnWatch::kStoppedMs),
          "only a full pause after the new picture releases first person");
}

void ReopenDuringTheSecondWait() {
    ReturnWatch watch;
    const auto first = StopsAt(watch, 1000, 3000, 100);
    constexpr auto flowing = 100 + ReturnWatch::kFlowing;
    Check(first && !watch.Resting(true, flowing, first + 100), "the first attempt resumes with enough pictures");
    const auto second = StopsAt(watch, first + 100, 3000, flowing);
    const auto due = second + ReturnWatch::kRestMs;
    Check(second && watch.Resting(true, flowing + ReturnWatch::kFlowing, due - 2),
          "new pictures alone cannot shorten the wait after another failed attempt");
    Check(watch.Resting(true, 0, due - 1) && watch.Resting(true, ReturnWatch::kFlowing - 1, due + 100),
          "after a restart even an elapsed wait cannot count pictures from the previous session");
    Check(!watch.Resting(true, ReturnWatch::kFlowing, due + 110), "the last required new picture allows the retry immediately");
}

// The same return stops again and again. Each try freezes the screen for two seconds, so the tries spread, up to six seconds.
void WaitALittleWhenTheReturnItselfStopsThem() {
    ReturnWatch watch;
    std::uint64_t now = 1000, pictures = 5;
    for (int stop = 0; stop < 6; ++stop) {
        now = StopsAt(watch, now, 3000, pictures);
        Check(now != 0, "a later stop is missed");
        const auto rest = Rest(watch, now, 0, pictures);
        Check(stop == 0 ? rest <= 150 : stop == 1 ? rest == ReturnWatch::kRestMs : rest == ReturnWatch::kLongestRestMs,
              "the tries do not spread as they should");
        now += rest;
        pictures += rest / 10;
    }
    watch.Stopped(true, false, pictures, now + 50);  // both eyes
    now = StopsAt(watch, now + 100, 3000, pictures);
    Check(now && Rest(watch, now, 0, pictures) <= 150, "a stop after both eyes pays for the ones before");
}

void LeaveANormalReturnAlone() {
    ReturnWatch watch;
    std::uint64_t pictures = 100;
    for (std::uint64_t now = 1000; now < 20'000; now += 50)  // slow pictures, as while a scene loads
        Check(!watch.Stopped(true, true, now % 1000 ? pictures : ++pictures, now), "a slow screen counts as stopped");
    ReturnWatch menu;
    for (std::uint64_t now = 1000; now < 20'000; now += 50) {
        Check(!menu.Stopped(false, true, 7, now), "a still menu or scene counts as stopped");
        Check(!menu.Resting(false, 7, now), "a menu makes first person wait");
    }
    ReturnWatch eyes;
    for (std::uint64_t now = 1000; now < 20'000; now += 50)
        Check(!eyes.Stopped(true, false, 7, now), "a pause with both eyes up lets first person go");
}

void StartAgainAfterAMenuOrTheEyes() {
    ReturnWatch watch;
    auto at = StopsAt(watch, 1000, 3000, 5);
    Check(!watch.Resting(false, 5, at + 50) && !watch.Resting(true, 5, at + 100), "the rest outlives the next menu");
    at = StopsAt(watch, 10'000, 3000, 5);
    watch.Stopped(true, false, 6, at + 50);
    Check(!watch.Resting(true, 6, at + 100), "the rest outlives both eyes");
}

void NameTheFirstReason() {
    Check(ScreenReason({.screen = false, .game = "menu"}).empty(), "both eyes have a reason for a screen");
    Check(ScreenReason({.game = "menu", .pair = "x"}) == "menu", "the game's own reason does not come first");
    Check(ScreenReason({.head = false}).find("head") != std::string::npos, "a camera without the head is not named");
    Check(ScreenReason({.head = true, .pair = "x"}) == "no pair: x", "a refused pair is not named");
    Check(ScreenReason({.head = true, .still_ms = 1500, .drawing = "pairs"}) ==
          "no picture from the game for 1500 ms, renderer: pairs", "stopped pictures are not named");
}

void AskAgainWhenNoMenuComes() {
    for (const std::uint64_t frame : {11u, 16u, 25u, 33u, 100u}) {  // from 90 to 10 pictures a second
        for (const std::uint64_t answer : {0u, 40u, 750u}) {
            AwayWatch tap;
            tap.Begin(100, 1000);
            std::uint64_t back = 0;
            for (std::uint64_t now = 1000; now < 5000 && !back; now += 50) {
                if (now - 1000 >= answer) tap.Answer(false);
                if (tap.NoMenu(true, 100 + (now - 1000) / frame, now)) back = now - 1000;
            }
            Check(back >= AwayWatch::kNoMenuMs && back <= AwayWatch::kNoMenuMs + 50, "a tap that opened nothing costs the wait for a menu");
            Check(!tap.NoMenu(true, 1000, 9000), "one tap asks for first person twice");
        }
    }
    AwayWatch taken, silent, menu, stopped;
    for (auto* watch : {&taken, &silent, &menu, &stopped}) watch->Begin(100, 1000);
    taken.Answer(true);  // a terminal can open long after the game took its camera
    menu.Answer(false);
    stopped.Answer(false);
    for (std::uint64_t now = 1000; now < 9000; now += 50) {
        Check(!taken.NoMenu(true, 100 + now, now), "a camera that the game took is asked for before its menu had time to open");
        Check(!silent.NoMenu(true, 100 + now, now), "a camera that did not answer passes for one given back");
        Check(!menu.NoMenu(now < 1100, 100 + now, now), "first person is asked for over a menu, or because of one that closed");
        Check(!stopped.NoMenu(true, 107, now), "a game that draws nothing passes for one with no menu");
    }
}

// How long the game took from giving first person back to its menu, in the headset (run S007). Asked for again before
// that, first person came back for the last moment of the opening and both eyes flashed up.
void LetTheGameOpenItsMenu() {
    static_assert(AwayWatch::kNoMenuMs > core::SurePress::kOpeningMs, "the second press comes before first person does");
    for (const std::uint64_t opens : {70u, 734u, 866u, 1328u, 1376u, 1438u, 1521u}) {
        AwayWatch menu;
        menu.Begin(100, 1000);
        menu.Answer(false);
        for (std::uint64_t now = 1000; now < 6000; now += 11)
            Check(!menu.NoMenu(now < 1000 + opens, 100 + now, now), "first person comes back into a menu that is opening");
    }
    // The first press is lost, and the second opens the menu as slowly as any.
    AwayWatch lost;
    lost.Begin(100, 1000);
    lost.Answer(false);
    const std::uint64_t second = 1000 + core::SurePress::kOpeningMs;
    for (std::uint64_t now = 1000; now < 6000; now += 11) {
        const auto pressed = now < second ? std::min<std::uint64_t>(now, 1250) : std::min(now, second + core::SurePress::kHoldMs);
        Check(!lost.NoMenu(now < second + 1521, 100 + now, now, pressed), "first person comes back into the menu of the second press");
    }
}

// First person as it came and went after the return of run S038, in ms from the scene's end, with the page over it all.
void SayOnceThatAPageStays() {
    using Say = ds2::PageWatch::Say;
    constexpr std::uint64_t kAway[][2] = {{17'100, 19'700}, {26'900, 29'300}, {30'700, 33'200}, {33'400, 35'800}, {55'800, 58'400}};
    const auto first = [&](std::uint64_t t) {
        return std::none_of(std::begin(kAway), std::end(kAway), [t](const auto& away) { return t >= away[0] && t < away[1]; });
    };
    ds2::PageWatch watch, play;
    int stays = 0, gone = 0, looks = 0;
    for (std::uint64_t t = 0; t < 90'000; t += 11) {
        const auto say = watch.Look(first(t), 1000 + t, [&] { return ++looks, t < 71'000; });
        if (say == Say::Stays) ++stays, Check(t >= 3000 && t < 3100, "a page that stays is not named after three seconds");
        if (say == Say::Gone) ++gone, Check(t >= 71'000 && t < 74'100, "the end of the page is not named");
        Check(play.Look(first(t), 1000 + t, [t] { return t < 500; }) == Say::Nothing, "the pictures of a menu that is closing count as a page that stays");
    }
    Check(stays == 1 && gone == 1, "the same page is named again and again");
    Check(looks < 40, "the menus are read in every frame");
}

}  // namespace

int main() {
    StereoProblems();
    FirstPairRetry();
    MovingRoomScreen();
    SayOnceThatAPageStays();
    AskAgainWhenNoMenuComes();
    LetTheGameOpenItsMenu();
    ComeBackAsSoonAsThePicturesDo();
    CountAnewWhenTheSessionReopens();
    PictureArrivingAtTheDeadline();
    ReopenDuringTheSecondWait();
    WaitALittleWhenTheReturnItselfStopsThem();
    LeaveANormalReturnAlone();
    StartAgainAfterAMenuOrTheEyes();
    NameTheFirstReason();
}
