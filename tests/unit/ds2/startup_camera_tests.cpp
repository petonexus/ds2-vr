// The renderer and the headset can stall independently during the first profile change.
#include "core/json.h"
#include "ds2/return_watch.h"
#include "ds2/startup_camera.h"
#include "../xr/body_fixture.h"

namespace {

using namespace ds2;
using views::Route;

constexpr std::uint64_t kService = 42, kSwap = 1000;
enum Case { Fresh, Menu, OpenMenu, CloseMenu, Paused, Lens, Renderer, Thread, Stale, NoRestore,
            WrongSize, Late, Race, OtherCamera, Submitted, LostTracking, Recenter, LostFocus, BeforeConsumer,
            MissingTag, DifferentLease, MidResize, NoService, Blank, AnotherProducer, NoRoute, Held, LateResize,
            MissedPoll, InterruptedAdvance, NoPacket, Neutral, OldSerial, EarlierPacket, FuturePacket, ForeignPacket, LatePacket };

// Exercise the normal resumption requirements after the new camera has its own pose.
void Resume(DualViewTrial& trial, DualViewFrame frame, std::uint64_t now) {
    frame.head = ViewHead::Tracked;
    for (unsigned i = 0; i < DualViewTrial::kResumeFrames; ++i) {
        ++frame.sequence;
        trial.Observe(frame);
        now += 20;
    }
    Check(trial.Start(frame, decima::kNativePico, true, now, 2000, DualViewTrial::kResumeFrames, .8f, true).empty(),
          "normal warmup after the restored profile");
    const auto stereo = decima::StereoRenderSettings(decima::kNativePico, true, trial.eye_scale());
    for (unsigned i = 0; i < 4; ++i) {
        if (i) frame.viewport = {0, 0, 2864, 1616};
        ++frame.sequence;
        now += 20;
        Check(trial.Check(frame, now, .8f), "native view followed the requested size");
        Check(trial.Confirm(frame, stereo, true, now) == (i == 3), "both settling frames still run");
    }
    trial.Submitted();
    Check(trial.submitted() == 1, "only the recovered trial counts a pair");
}

// No D3D device or runtime. The clock, camera owner and producer are fixtures.
unsigned Start(unsigned gap, Case event = Fresh, unsigned render_ms = 20, unsigned offset_ms = 0, bool xr_stalled = false) {
    Game game;
    game.first_person = true;
    HeadPulse head;
    MainViewWatch watch;
    StartupCamera startup;
    DualViewTrial trial;
    Route first{{7, 12, 1, {0, 0, 3584, 2016}, ViewHead::Tracked}, kSwap, {}, {}, true};
    Route route = first;
    std::uint64_t now = kSwap;
    bool menu = event == Menu;
    unsigned retries = 0;
    const auto verified = DualViewTrial::kWarmFrames + 1;
    const auto camera = [&] {
        if (menu || event == NoService || !head.RetryCamera(head.id(), now)) return LensCheck::Lost;
        if (startup.Owns(head.id())) return startup.Check(first, route, verified, trial, now);
        if (now - route.seen_ms > HeadPulse::kFreshnessMs) return LensCheck::Lost;
        return CheckLens(first.frame, route.frame, verified);
    };
    xr::BodyFeed feed([&](const std::string& command) -> std::string {
        const bool retry = command.starts_with("head retry ");
        if (retry || command.starts_with("head begin ")) {
            if (now - route.seen_ms > HeadPulse::kFreshnessMs) return R"({"ok": false})";
            auto args = std::string_view(command).substr(11);
            if (retry) {
                ++retries;
                const auto split = args.find(' ');
                Check(ParseHeadId(args.substr(0, split)) == head.id(), "recheck the old owner by id");
                if (event == Race) ++route.frame.renderer;
                if (camera() != LensCheck::Ready) return R"({"ok": false})";
                startup.Renewed(head.id(), now);
                args.remove_prefix(split + 1);
            }
            const auto duration = ParseHeadDuration(args);
            Check(duration && !head.Requested(), "begin with a new camera lease");
            head.Begin(*duration, now);
            return "{\"ok\": true, \"id\": " + std::to_string(head.id()) + "}";
        }
        const bool sample = command.starts_with("head sample ");
        if (sample || command == "head") {
            if (sample) {
                const auto packet = ParseHeadPacket(command.substr(12));
                Check(packet.has_value(), "valid pose packet");
                const auto reply = head.Submit(*packet, now);
                Check(reply != HeadReply::Stale, "fresh headset packet");
                if (reply == HeadReply::Accepted) return R"({"ok": true})";
                auto expired = *packet;
                if (event == Neutral) expired.pose.reset();
                if (event == OldSerial) expired.serial = Frame(kSwap).view_serial;
                if (event == EarlierPacket) expired.tick = now - 1;
                if (event == FuturePacket) expired.tick = now + 1;
                if (event == ForeignPacket) ++expired.id;
                if (event != NoPacket) startup.Expired(expired, now);
            }
            const auto state = camera();
            core::Json reply;
            reply.Add("ok", !sample).Add("id", head.id() + (!sample && event == DifferentLease)).Add("expired", sample);
            if (startup.Owns(head.id()) && state != LensCheck::Lost && (sample || event != MissingTag)) reply.Add("startup_camera", true);
            if (state == LensCheck::Pending) reply.Add("camera_pending", true);
            if (state == LensCheck::Ready) reply.Add("same_camera", true);
            return reply.Text();
        }
        return game.Reply(command);
    });
    xr::ControllerFrame controls;
    controls.focused = true;
    std::string why;
    Check(feed.Begin(now, 7000, why, true) && feed.Send(Frame(now), controls), "initial head");
    head.Context(kService, now);
    for (unsigned i = 1; i <= DualViewTrial::kWarmFrames; ++i) {
        route.frame.sequence = i;
        trial.Observe(route.frame);
    }
    Check(trial.Start(route.frame, decima::kNativePico, true, now, 2000, DualViewTrial::kWarmFrames, .8f, true).empty(),
          "initial stereo run");
    route.frame.sequence = verified;
    const auto stereo = decima::StereoRenderSettings(decima::kNativePico, true, trial.eye_scale());
    Check(trial.Check(route.frame, now, .8f) && !trial.Confirm(route.frame, stereo, true, now) &&
          trial.leased() && trial.dlss() && !trial.submitted(), "the renderer has borrowed the profile, no pair yet");
    const auto id = head.id();
    if (event == Submitted) trial.Submitted();
    now += gap;
    head.Context(kService, now);
    if (xr_stalled) {
        Check(head.SampleExpired(now) && !head.TrackedInContext(now), "the last XR packet also expired during the render stall");
    } else {
        Check(feed.Send(Frame(now - 10), controls) && head.TrackedInContext(now), "both sources of tracking are still current");
    }
    MainViewSample sample{event != Blank, now - route.seen_ms, true, event == AnotherProducer ? 1 : 0, trial.submitted()};
    if (event == NoRoute) sample.route_age_ms.reset();
    if (watch.Accept(sample)) return 0;
    sample.startup = startup.Reject(head, sample, trial, now, !menu && event != OtherCamera);
    if (event == Fresh && gap == 906) {
        Check(sample.Describe().find(xr_stalled ? "startup=waiting for fresh XR" : "startup=current XR") != std::string::npos,
              "the log distinguishes a stalled headset from a stalled renderer alone");
        if (xr_stalled) Check(camera() == LensCheck::Lost, "no retry until a fresh XR packet arrives");
    }
    Check(!head.Requested() && !head.Serial(now) && !head.Delta(now), "never reuse the expired pose");
    game.requests.clear();
    AwayWatch away;
    unsigned pictures = 0;
    const auto start = now;
    for (unsigned ms = 0; ms <= 2600; ms += 10) {
        now = start + ms;
        const auto delay = event == BeforeConsumer ? 20u : event == Late ? 120u : offset_ms;
        if (ms >= delay && (ms - delay) % render_ms == 0 && event != Paused) {
            const auto before = route;
            if (event != Stale) ++route.frame.sequence;
            route.frame.head = ViewHead::None;
            route.seen_ms = now;
            if (event == Renderer) route.frame.renderer = 9;
            if (event == Thread) route.frame.thread = 14;
            if (event == Lens) route.frustum.right = 2;
            if (event == WrongSize || (event == MidResize && !ms) || (event == LateResize && ms > 100) ||
                (event == InterruptedAdvance && ms == 80))
                route.frame.viewport = {0, 0, 2864, 1616};
            else route.frame.viewport = first.frame.viewport;
            route.ObservePrevious(before);
            startup.Observe(&route, trial, now);
            ++pictures;
            if (ms == delay) {
                Check(!trial.Check(route.frame, now, .8f) && trial.TakeRelease(now), "the rejected pair must release normally");
            } else if (event != NoRestore && trial.WaitingForRestore(now)) {
                trial.ConfirmRestore(route.frame, decima::kNativePico);
                startup.Observe(&route, trial, now);
            }
        }
        if (ms == 20 && (event == OpenMenu || event == CloseMenu)) menu = true;
        if (ms == 200 && event == CloseMenu) {
            menu = false;
            feed.Return(now);
        }
        feed.OnMenu(menu ? core::MenuStick::List : core::MenuStick::Analog);
        if (ms % 50 == 0 && away.NoMenu(!menu, pictures, now)) feed.Return(now);
        if (ms) head.Context(kService, now);
        auto frame = Frame(now);
        if (event == LostTracking && ms == 20) frame.view_flags = 0;
        if (event == Recenter && ms >= 20) ++frame.view_epoch;
        controls.focused = !(event == LostFocus && ms == 20);
        feed.Hold(event == Held && ms == 20);
        if ((event == MissedPoll && ms == 100) || (event == InterruptedAdvance && ms == 110)) continue;
        if (event == LatePacket && ms < 110) continue;
        const bool tracked = feed.Send(frame, controls);
        if (ms == (event == LatePacket ? 110u : 0u)) {
            away.Begin(pictures, now);
            away.Answer(false);
        }
        if (ms < 200 && event != Fresh && event != BeforeConsumer && event != MidResize &&
            event != MissedPoll && event != InterruptedAdvance) {
            if (head.Requested()) std::fprintf(stderr, "unexpected camera lease in case %d at %u ms\n", int(event), ms);
            Check(!head.Requested(), "no fast lease on a broken camera or interrupted return");
        }
        if (tracked && head.id() != id) {
            if (ms < 200) {
                Check(trial.restored() && retries == 1 && head.TrackedInContext(now), "use a fresh pose on a rechecked lease");
                Check(startup.Take() == ms - 10 && !startup.Take() && !startup.Owns(id), "report the new lease once before its first pose");
                Check(std::find(game.requests.begin(), game.requests.end(), "viewpoint on") == game.requests.end(),
                      "a verified camera needs no first-person command");
                Resume(trial, route.frame, now);
            } else Check(!startup.Take(), "a normal return is not reported as a fast retry");
            return ms;
        }
        if (ms == 200 && (event == Stale || event == Lens || event == LostFocus ||
                          event == WrongSize || event == Thread || event == Renderer || event == NoRestore)) return 9999;
    }
    return 9999;
}

}  // namespace

int main() {
    const auto continuous = Start(906), stalled = Start(906, Fresh, 20, 0, true);
    std::printf("906 ms renderer gap: live XR %u ms, stalled XR %u ms\n", continuous, stalled);
    Check(continuous == 50 && stalled == 50, "require a new tracked sample when both clocks stalled");
    for (const auto event : {NoPacket, Neutral, OldSerial, EarlierPacket, FuturePacket, ForeignPacket, OpenMenu,
                             NoRestore, LostFocus, LostTracking, Held, Recenter, Race, OtherCamera, NoService, Submitted,
                             Thread, Renderer, WrongSize, Lens, LatePacket, MissingTag, DifferentLease})
        Check(Start(906, event, 20, 0, true) >= 2000, "a blocked or unverified XR return must not bypass the menu guard");
    Check(Start(1001, Fresh, 20, 0, true) == 2300, "stalling both threads never extends the first camera window");
    Check(!Start(500), "the renderer observation is current at 500 ms");
    Check(Start(517, Menu) == 9999 && Start(517, OpenMenu) == 9999, "a menu keeps its camera");
    Check(Start(517, CloseMenu) == 500, "a genuine return keeps the full 300 ms blend after the menu closes");
    for (const auto event : {Paused, Stale, Lens, NoRestore, WrongSize, Thread, Renderer, LostFocus})
        Check(Start(517, event) == 9999, "no speculative recovery");
    for (const auto event : {Late, Race, OtherCamera, Submitted, LostTracking, Recenter, DifferentLease, Held,
                             NoService, Blank, AnotherProducer, NoRoute, MissingTag})
        Check(Start(517, event) == 2300, "ordinary recovery retains its full delay");
    Check(Start(1001) == 2300, "a long absence is not just a slow first resize");
    Check(Start(517, BeforeConsumer) == 70, "an early XR sample can wait for the same new camera");
    Check(Start(622, MidResize) == 70, "require the restored viewport and stable subsequent views");
    // At 25 fps the second stable advance can arrive just outside the initial 100 ms.
    Check(Start(517, Fresh, 40, 40) == 130, "allow the last confirmation of a restored first camera");
    Check(Start(622, Fresh, 40, 60) == 150, "the first advance can be at the 100 ms boundary");
    Check(Start(517, Fresh, 40, 80) == 2300, "no extra time without progress in the first 100 ms");
    Check(Start(517, Race, 40, 40) == 2300, "a different owner during final confirmation must wait");
    Check(Start(517, LateResize, 40, 40) == 2300, "a new resize interrupts the last confirmation");
    Check(Start(517, NoRestore, 40, 40) == 9999, "only a fully restored profile earns the final check");
    // The renderer and the headset do not sample the clock at the same instants.
    const auto missed = Start(517, MissedPoll, 40, 60);
    const auto broken = Start(517, InterruptedAdvance, 20, 40);
    std::printf("headset missed 100 ms: %u ms, interrupted advance: %u ms\n", missed, broken);
    Check(missed == 150, "restoration at 100 ms should count even when the next headset poll comes at 110 ms");
    Check(broken == 2300, "a resize breaks the previous stable run before the last confirmation");
    bool quick = true;
    for (const auto gap : {501u, 517u, 622u}) {
        const auto elapsed = Start(gap);
        std::printf("renderer gap %u ms, tracked again after %u ms\n", gap, elapsed);
        quick &= elapsed && elapsed < 100;
    }
    Check(quick, "a verified warmup interruption must not pay the full menu and blend interval");
}
