#include "ds2/head_pulse.h"
#include "ds2/pair_intervals.h"
#include "ds2/rest_head.h"

#include <cmath>
#include <cstdio>

int main() {
    using ds2::HeadReply;
    int failures = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            std::fprintf(stderr, "head timing: %s\n", what);
            ++failures;
        }
    };

    // A caller reads its clock, then another thread updates the camera before the caller gets the lock.
    ds2::HeadPulse head;
    head.Begin(1000, 1000);
    const core::Pose lean{{}, {0.25f, 0, 0}};
    check(head.Submit({1, 1016, lean, 0, 1}, 1016) == HeadReply::Accepted, "sample accepted");
    const auto pose = head.Delta(1000);
    check(pose && pose->position.x == 0.25f, "the newly accepted pose has age zero");
    check(head.Serial(1000) == 1, "the serial still names that pose");
    check(head.Submit({1, 1017, lean, 0, 2}, 1016) == HeadReply::Stale, "future packets are still refused");
    check(head.Submit({1, 1015, lean, 0, 2}, 1016) == HeadReply::Stale, "a packet cannot move the clock back");
    check(head.Submit({1, 1016, lean, 0, 2}, 1166) == HeadReply::Stale, "150 ms old is still stale");
    check(head.Serial(1165) == 1 && !head.Serial(1166) && head.Delta(1515)->position.x == 0.25f && !head.Delta(1616),
          "a head that is not followed by another keeps its pose without its name for half a second, then fades");
    check(!head.SampleExpired(1000) && !head.SampleExpired(1165) && head.SampleExpired(1166),
          "only a sample past its deadline explains a stale pose");

    check(head.Submit({1, 1300, lean, 0, 3}, 1300) == HeadReply::Accepted, "tracking resumed");
    check(head.Submit({1, 1316, {}, 0, 4}, 1316) == HeadReply::Accepted, "neutral accepted");
    check(!head.SampleExpired(1499), "explicit tracking loss is different from a late sample");
    const auto start = head.Delta(1415), halfway = head.Delta(1466);
    check(start && start->position.x == 0.25f && !head.Serial(1415), "a return starts at full strength with no serial");
    check(halfway && halfway->position.x == 0.125f && !head.Delta(1516), "return still ends after 100 ms");

    head.Context(7, 1450);
    check(head.Ready(1434), "a newer context does not cancel the lease");
    check(head.Ready(1950) && !head.Ready(1951) && !head.Requested(), "context expiry stays at the original limit");

    head.Begin(1000, 2000);
    head.Context(9, 2010);
    check(head.Submit({2, 2010, lean, 0, 5}, 2010) == HeadReply::Accepted, "camera accepted a tracked stream");
    head.LostView("the lens changed");
    check(!head.Requested() && head.Submit({2, 2020, lean, 0, 6}, 2020) == HeadReply::Expired,
          "a different lens still expires the original lease");
    check(head.RetryCamera(2, 2020) == 9 && !head.RetryCamera(1, 2020) && !head.RetryCamera(2, 2511),
          "only the owner of the interrupted stream can check its recent camera");
    head.Cancel("stopped");
    check(!head.RetryCamera(2, 2020), "an explicit stop leaves no camera to retry");
    head.Begin(1000, 2600);
    head.Context(10, 2600);
    head.Context(0, 2620);
    check(!head.RetryCamera(3, 2621), "losing first person is not a changed lens");
    head.Start({lean, 1000}, 2700);
    head.Context(10, 2700);
    head.LostView("the lens changed");
    check(!head.RetryCamera(4, 2701), "manual head pulses never ask for a new lease");

    ds2::HeadPulse lost;
    lost.Begin(1000, 4000);
    lost.Context(9, 4000);
    lost.LostView("the lens changed");
    lost.Begin(1000, 4020);
    lost.Context(9, 4020);
    check(lost.reason() == "armed" && lost.ended().why == "the lens changed" && lost.ended().count == 1,
          "what ended the lease outlives the state that moves on from it");

    ds2::HeadPulse headset;
    headset.Begin(5000, 3000);
    headset.Context(10, 3000);
    check(headset.Submit({1, 3000, lean, 0, 1}, 3000) == HeadReply::Accepted && headset.Serial(3000) == 1 &&
              !headset.Fading(3000), "a single tracked camera can start the headset before stereo");
    check(headset.TrackedInContext(3000) && !headset.TrackedInContext(3150) && headset.Requested(),
          "the board check reads fresh tracking without expiring the pose lease");
    for (std::uint64_t t = 3010; t <= 3210; t += 10) {
        check(headset.Submit({1, t, {}, 0, t}, t) == HeadReply::Accepted && !headset.Serial(t),
              "neutral input retains the lease but has no tracked serial");
        check(!headset.TrackedInContext(t), "an explicit tracking interruption cannot authorize a camera write");
        if (t == 3100) check(headset.Fading(3109) && headset.Delta(3109)->position.x == lean.position.x, "the first 99 ms keep the head");
        if (t == 3110 || t == 3210) check(!headset.Fading(t) && headset.Delta(t).has_value() == (t == 3110),
                                         "neutral packets cannot extend the stereo grace period beyond 100 ms");
    }
    check(headset.Submit({1, 3220, core::Pose{}, 0, 3220}, 3220) == HeadReply::Accepted &&
              headset.Serial(3220) == 3220 && !headset.Fading(3220), "tracking the same head at rest resumes the camera");
    check(headset.Submit({1, 3230, {}, 0, 3230}, 3230) == HeadReply::Accepted && headset.Fading(3329) &&
              !headset.Fading(3330), "losing a stationary pose still allows one short grace period");
    check(headset.Submit({1, 3340, lean, 0, 3340}, 3340) == HeadReply::Accepted && headset.Serial(3489) == 3340 &&
              headset.Fading(3490) && headset.Fading(3839) && !headset.Fading(3840),
          "a missing stream loses its name at 150 ms and the camera at 500");
    check(headset.Submit({1, 3850, {}, 0, 3850}, 3850) == HeadReply::Accepted && !headset.Fading(3850),
          "a late neutral packet cannot restart a finished fade");
    headset.Cancel("stopped");
    headset.Begin(5000, 3860);
    check(headset.Submit({2, 3870, {}, 0, 3870}, 3870) == HeadReply::Accepted && !headset.Fading(3870),
          "an initial neutral pose cannot begin a fade");
    {
        // Tracking loss reported on the last millisecond of silence cannot buy another grace period.
        ds2::HeadPulse delayed;
        constexpr std::uint64_t began = 5000, limit = began + ds2::HeadPulse::kFreshnessMs;
        delayed.Begin(5000, began);
        delayed.Context(7, began);
        check(delayed.Submit({1, began, lean, 0, 1}, began) == HeadReply::Accepted, "lean before the interruption");
        delayed.Context(7, limit - 1);
        check(delayed.Submit({1, limit - 1, {}, 0, 2}, limit - 1) == HeadReply::Accepted &&
                  delayed.Fading(limit - 1) && !delayed.TrackedInContext(limit - 1), "the last held pose cannot authorize a camera write");
        const auto held = delayed.Delta(limit), easing = delayed.Delta(limit + 1);
        check(!delayed.Fading(limit) && held && held->position.x == lean.position.x &&
                  easing && easing->position.x > 0 && easing->position.x < lean.position.x,
              "the pair ends at the original deadline, before the camera moves towards neutral");
        const core::Pose otherSide{{}, {-.125f, 0, 0}};
        check(delayed.Submit({1, limit + 2, otherSide, 0, 3}, limit + 2) == HeadReply::Accepted, "tracking returns during the fade");
        const auto resumed = delayed.Delta(limit + 2);
        check(resumed && resumed->position.x == otherSide.position.x && delayed.TrackedInContext(limit + 2) &&
                  delayed.Serial(limit + 2) == 3, "the new pose replaces the fading one immediately in the same lease");
    }
    {
        // The opposite interruption: the headset is current but the game has stopped publishing its camera.
        ds2::HeadPulse paused;
        constexpr std::uint64_t began = 6000, limit = began + ds2::HeadPulse::kFreshnessMs;
        paused.Begin(5000, began);
        paused.Context(8, began);
        check(paused.Submit({1, limit, lean, 0, 1}, limit) == HeadReply::Accepted && paused.TrackedInContext(limit),
              "the last valid camera tick accepts a fresh head");
        check(paused.Serial(limit + 1) == 1 && !paused.TrackedInContext(limit + 1) && !paused.Ready(limit + 1),
              "fresh tracking cannot extend the life of a stale game camera");
        paused.Begin(5000, limit + 2);
        paused.Context(8, limit + 2);
        check(paused.Submit({1, limit + 2, lean, 0, 2}, limit + 2) == HeadReply::Expired && !paused.Delta(limit + 2),
              "the returning camera rejects a queued packet from the old lease");
        check(paused.Submit({2, limit + 3, core::Pose{}, 0, 1}, limit + 3) == HeadReply::Accepted &&
                  paused.TrackedInContext(limit + 3) && !paused.Delta(limit + 3), "tracking resumes at rest without the old lean");
    }
    {
        // S069 / 003 truckexit: the headset's thread stood still for 375 ms on the way out of the truck. The game drew
        // on at 14 to 18 frames a second, the frame at 250 ms had no head, and the pair ended for 1.2 s of flat screen.
        ds2::HeadPulse stalled;
        stalled.Begin(5000, 8000);
        stalled.Context(11, 8000);
        check(stalled.Submit({1, 8000, lean, 0, 1}, 8000) == HeadReply::Accepted, "the last head before the stall");
        for (std::uint64_t t = 8060; t <= 8375; t += 60) {
            stalled.Context(11, t);
            const auto kept = stalled.Delta(t);
            check(stalled.Serial(t) || stalled.Fading(t), "a frame drawn during the stall still has a head for the pair");
            check(kept && kept->position.x == lean.position.x, "and it is the one that the headset has, not neutral");
            check(!stalled.TrackedInContext(t) || t < 8150, "which never counts as fresh tracking");
        }
        check(stalled.Submit({1, 8380, lean, 0, 2}, 8380) == HeadReply::Accepted && stalled.Serial(8380) == 2 &&
                  !stalled.Fading(8380) && stalled.ended().count == 0, "the next head goes on in the same lease");
        check(stalled.Submit({1, 8700, {}, 0, 3}, 8700) == HeadReply::Accepted && stalled.Fading(8790) && !stalled.Fading(8800),
              "a headset that comes back without tracking still gets only the short fade");
    }
    {
        // S062 / 002 stilllight: the headset's thread stood still for 501 ms with the head turned 120 degrees. The camera had
        // begun its way back to the front at 400 ms, the pair of 485 ms was accepted, and the player saw the world 119 degrees aside.
        ds2::HeadPulse stopped;
        stopped.Begin(5000, 9000);
        stopped.Context(12, 9000);
        const core::Pose aside{{0, -.8660254f, 0, .5f}, {}};
        check(stopped.Submit({1, 9000, aside, 0, 1}, 9000) == HeadReply::Accepted, "the last head before the stop");
        for (std::uint64_t t = 9010; t < 9500; t += 5) {
            stopped.Context(12, t);
            const auto kept = stopped.Delta(t);
            check(stopped.Serial(t) || stopped.Fading(t), "a pair is drawn as long as its camera has the last head");
            check(kept && kept->orientation.y == aside.orientation.y && kept->orientation.w == aside.orientation.w,
                  "no pair is drawn on the camera's way back to the front");
        }
        stopped.Context(12, 9500);
        check(!stopped.Serial(9500) && !stopped.Fading(9500), "at half a second the pair ends, before the camera leaves the head");
        check(stopped.Submit({1, 9520, {}, 0, 2}, 9520) == HeadReply::Accepted && !stopped.Fading(9520),
              "a headset that wakes without tracking brings no pair back");
        const auto eased = stopped.Delta(9525);
        check(eased && std::abs(eased->orientation.y) < std::abs(aside.orientation.y) && !stopped.Delta(9600),
              "without a pair the camera still eases back to the front, once");
        check(stopped.Submit({1, 9530, aside, 0, 3}, 9530) == HeadReply::Accepted && stopped.Serial(9530) == 3 && stopped.ended().count == 0,
              "and the next head goes on in the same lease");
    }
    {
        // The headset loses the head while its thread goes on: the same way back would be shown as it happens.
        ds2::HeadPulse gone;
        gone.Begin(5000, 9000);
        const core::Pose aside{{0, -.8660254f, 0, .5f}, {0, 0, -.2f}};
        check(gone.Submit({1, 9000, aside, 0, 1}, 9000) == HeadReply::Accepted, "the last head before tracking is lost");
        std::uint64_t pairs_until = 0;
        for (std::uint64_t t = 9010, serial = 2; t <= 9400; t += 10, ++serial) {
            check(gone.Submit({1, t, {}, 0, serial}, t) == HeadReply::Accepted, "the lease goes on without a head");
            const auto now = gone.Delta(t);
            const bool same = now && core::Length(now->position - aside.position) < 1e-6f && std::abs(now->orientation.y - aside.orientation.y) < 1e-6f;
            if (gone.Fading(t)) pairs_until = t;
            check(!gone.Fading(t) || same, "no pair is drawn while the camera leaves the lost head");
            if (t == 9160) check(now && !same, "without a pair the camera eases back to the front");
        }
        check(pairs_until == 9100 && !gone.Delta(9400), "a short loss keeps the pair for 100 ms, and the camera ends at the front");
        check(gone.Submit({1, 9410, aside, 0, 50}, 9410) == HeadReply::Accepted && gone.Serial(9410) == 50 && !gone.Fading(9410) &&
                  gone.Delta(9410)->orientation.y == aside.orientation.y && gone.ended().count == 0,
              "a headset put on again goes on at once in the same lease");
    }
    {
        // A game that rests the figure after 90 still seconds and asks 30 times in each. The headset brings 90 heads a second.
        const int walker = 0, other = 0;
        const auto rests_after = [&](std::uint64_t worn_for, std::uint64_t serial_step) {
            ds2::RestHead watch;
            ds2::RestHeadSeen seen;
            std::uint64_t serial = 0, still = 0;
            for (std::uint64_t now = 1000; now < 301000; now += 11) {
                const bool worn = now - 1000 < worn_for;
                if (watch.Fresh(worn, serial += serial_step)) seen = {&walker, now};
                else if (!worn) seen = {};
                if (now % 3) continue;
                still = seen.Speaks(&walker, now) ? 0 : still + 33;
                if (still >= 90000) return (now - 500) / 1000;  // to the nearest second
            }
            return std::uint64_t{0};
        };
        check(rests_after(300000, 1) == 0, "a player who stands still in a worn headset is never put to rest");
        check(rests_after(0, 1) == 90, "without a worn headset the game rests the figure as ever");
        check(rests_after(100000, 1) == 190, "a headset taken off gives the game its count back from the start");
        check(rests_after(300000, 0) == 90, "a head that is never new says nothing");
        ds2::RestHead watch;
        check(watch.Fresh(true, 7) && !watch.Fresh(true, 7) && watch.Fresh(true, 8), "a repeated frame is not a new head");
        check(!watch.Fresh(false, 9) && watch.Fresh(true, 10), "a headset put on again speaks at once");
        const ds2::RestHeadSeen seen{&walker, 5000};
        check(seen.Speaks(&walker, 5125) && !seen.Speaks(&walker, 5126) && !seen.Speaks(&walker, 4999), "a head speaks for 125 ms");
        check(!seen.Speaks(&other, 5000) && !seen.Speaks(nullptr, 5000) && !ds2::RestHeadSeen{}.Speaks(nullptr, 0),
              "and for the walking player alone");
    }
    {
        ds2::PairIntervals sequence;
        ds2::ProjectionCounts totals;
        const auto show = [&](std::uint64_t id, std::int64_t present, std::int64_t display, bool tracked = true) {
            totals.Submit(sequence, id, present, display, 10000000, tracked);
        };
        show(5, 100000, 11000000);
        show(5, 100000, 22000000);
        show(8, 322222, 33000000);
        check(totals.unique == 2 && totals.reused == 1 && totals.intervals == 1 &&
              !totals.errors && !totals.present_gaps && !totals.projection_gaps,
              "releases of one image never move an interval boundary, and IDs may be interleaved");
        show(9, 768572, 55000000);
        check(totals.present_gaps == 1 && totals.projection_gaps == 0, "a late native handoff can hide behind a regular projection");
        show(10, 990794, 99400000);
        check(totals.present_gaps == 1 && totals.projection_gaps == 1, "a late projection can also follow a regular handoff");
        show(11, 1324094, 132730000);
        check(totals.present_gaps == 1 && totals.projection_gaps == 1, "exactly 33.33 ms still fits");
        show(12, 1657395, 166060001);
        check(totals.present_gaps == 2 && totals.projection_gaps == 2, "one tick beyond 33.33 ms is visible");
        totals.Break(sequence);
        show(15, 3500000, 350000000);
        check(totals.intervals == 5 && totals.present_gaps == 2 && totals.projection_gaps == 2 && totals.flat == 1,
              "a transition interrupts the interval chain");
        show(14, 3600000, 372000000);
        show(15, 3500000, 383000000);
        check(totals.invalid == 1 && totals.reused == 3, "a stale image cannot roll the projected ID back");
        show(16, 3500000, 394000000);
        show(17, 3800000, 394000000);
        show(18, 3900000, 394000000);
        show(19, 0, 416000000, false);
        check(totals.errors == 3 && totals.invalid == 2, "stalled or unavailable clocks and lost tracking are distinct");
        totals.Reset();
        check(!totals.unique && !totals.reused && !totals.intervals && !totals.present_gaps && !totals.projection_gaps &&
              !totals.errors && !totals.invalid && !totals.flat, "new session starts with clean counters");
    }
    {
        ds2::ProjectionCounts timing;
        ds2::PairIntervals last;
        const auto show = [&](std::uint64_t id, std::int64_t present, std::int64_t display) {
            timing.Submit(last, id, present, display, 10000000, true);
        };
        show(1, 2000000, 200000000);
        show(2, 1000000, 100000000);  // the distinct image has a regressed witness
        show(3, 1200000, 120000000);  // increasing relative to the bad sample is still below the last valid witnesses
        show(4, 2200000, 220000000);
        show(5, 2400000, 240000000);
        check(timing.unique == 5 && timing.errors == 2 && timing.intervals == 1 &&
              !timing.present_gaps && !timing.projection_gaps, "a regressed witness cannot seed a false long interval");
        timing.Break(last);
        show(6, 0, 1'000'000'000);
        check(!timing.pulses.returns, "an incomplete witness cannot finish a pause");
        show(7, 3'000'000, 300'000'000);
        check(timing.pulses.returns == 1 && timing.pulses.last_pause == 60'000'000,
              "measure the pause through the next valid witness");
    }
    {
        ds2::ProjectionCounts timing;
        ds2::PairIntervals last;
        constexpr std::int64_t pulse = 11'111'111;
        const auto show = [&](std::uint64_t id, int projected, int sampled) {
            timing.Submit(last, id, 100'000 * projected, pulse * projected, 10'000'000, true,
                          pulse, sampled * pulse);
        };
        show(1, 5, 2);
        show(1, 6, 2);
        show(2, 7, 5);
        show(3, 10, 6);
        show(4, 11, 8);
        check(timing.pulses.spacing[1] == 1 && timing.pulses.spacing[2] == 1 && timing.pulses.spacing[3] == 1,
              "the histogram separates one, two and three display pulses between new images");
        check(timing.projection_gaps == 1 && timing.present_gaps == 0 && timing.reused == 1,
              "three 90 Hz pulses still exceed 33.33 ms even when the camera was on time");
        check(timing.pulses.age[2] == 1 && timing.pulses.age[3] == 2 && timing.pulses.age[4] == 1 &&
              timing.pulses.repeat_age[4] == 1, "age counts only the named source of the submitted image");
        timing.Break(last);
        timing.Break(last);
        show(9, 51, 49);
        check(timing.pulses.returns == 1 && timing.pulses.last_pause == 40 * pulse &&
              timing.pulses.longest_pause == 40 * pulse && timing.intervals == 3,
              "report the transition duration separately from uninterrupted stereo");
        show(10, 53, 0);
        show(11, 55, 56);
        show(12, 57, 41);
        check(timing.pulses.unknown == 2 && timing.pulses.age[7] == 1,
              "a missing or future source is not a young pose, and seven is the overflow bucket");
        timing.Reset();
        check(!timing.pulses.returns && !timing.pulses.longest_pause && !timing.pulses.unknown &&
              !timing.pulses.spacing[2] && !timing.pulses.age[3] && !timing.pulses.repeat_age[4],
              "no timing bins survive a new session");
    }
    return failures ? 1 : 0;
}
