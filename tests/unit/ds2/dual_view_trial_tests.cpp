#include "ds2/dual_view_trial.h"
#include "ds2/view_report.h"
#include "core/eye_size.h"

#include <cstdio>
#include <cstdlib>

namespace {
using ds2::DualViewFrame;
using ds2::DualViewTrial;

constexpr DualViewFrame kFlat{7, 12, 1, {0, 0, 1720, 720}};
constexpr DualViewFrame kFull{7, 12, 1, {0, 0, 3440, 1440}};
constexpr decima::RenderSettings kFlatProfile{8, false, 0.5f, {0, 3}};
constexpr decima::RenderSettings kStereoProfile{0, false, 1.0f, {0, 1}};

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", why);
    std::exit(1);
}

DualViewFrame Warm(DualViewTrial& trial, DualViewFrame frame = kFlat) {
    trial.Observe(frame);
    trial.Observe(frame);
    Check(trial.warm() == 1, "duplicate source calls do not count as separate warmup frames");
    for (std::uint32_t n = 1; n < DualViewTrial::kWarmFrames; ++n) {
        ++frame.sequence;
        trial.Observe(frame);
    }
    return frame;
}

void SettlingProjection() {
    using ds2::views::Route;
    Route start{kFull, 1000, {}, {}, false};
    auto second = start;
    second.seen_ms += 22;
    ++second.frame.sequence;
    second.ObservePrevious(start);
    Check(second.changing(), "a single matching frame cannot finish a changing lens");
    auto last = second;
    last.seen_ms += 23;
    ++last.frame.sequence;
    last.ObservePrevious(second);
    Check(!last.changing(), "three matching observations are a stable projection");
    for (int mode = 0; mode < 8; ++mode) {
        auto broken = last;
        if (mode == 0) ++broken.frame.thread;
        if (mode == 1) ++broken.frame.renderer;
        if (mode == 2) --broken.frame.sequence;
        if (mode == 3) broken.frame.viewport[2] += 8;
        if (mode == 4) broken.frustum.near_plane += .001f;
        if (mode == 5) broken.projection[9] += .001f;
        if (mode == 6) broken.seen_ms += 150;
        if (mode == 7) broken.seen_ms = 0;
        broken.ObservePrevious(second);
        Check(broken.changing(), "viewport, camera, projection, clock or sequence change restarts confirmation");
    }
    auto moved = last;
    moved.frustum.right += .001f;
    Check(!last.Left(start, true) && moved.Left(start, true), "with our head in the picture another lens is another camera");
    Check(!moved.Left(start, false), "a picture built before the head was taken says nothing about the lens");
}

void ColdRun() {
    DualViewTrial trial;
    auto head = kFlat;
    head.head = ds2::ViewHead::Tracked;
    auto frame = Warm(trial, head);
    Check(!trial.Cold(), "no request yet");
    Check(trial.Start(head, kFlatProfile, false, 200, 1500, DualViewTrial::kWarmFrames,
                      decima::kStandardEyeScale, true).empty() && trial.Cold(), "a headset run waiting for a renderer");
    auto stopped = trial, submitted = trial;
    stopped.Cancel("menu");
    submitted.Submitted();
    Check(!stopped.Cold() && !submitted.Cold(), "a stopped run and a submitted view cannot be retried");
    ++frame.sequence;
    Check(trial.Check(frame, 205) && !trial.Confirm(frame, kStereoProfile, false, 205) && !trial.Cold(),
          "acquisition wins a race with the retry even before the first submission");
    trial.Cancel("stopped");
    Check(trial.TakeRelease(210) && !trial.Cold(), "never interrupt a profile restore");
}

void PulseAndRestore() {
    DualViewTrial trial;
    Check(!trial.Start(kFlat, kFlatProfile, false, 100, 1500).empty(), "a successful sample alone cannot arm a cold route");
    auto frame = Warm(trial);
    Check(!trial.Start({}, kFlatProfile, false, 200, 1500).empty(), "a warm route still needs a successful local sample");
    auto foreign = kFlat;
    ++foreign.thread;
    Check(!trial.Start(foreign, kFlatProfile, false, 200, 1500).empty(), "a sample from a different thread cannot arm the route");
    Check(trial.Start(kFlat, kFlatProfile, false, 200, 1500).empty(), "a matching sample and 60 native frames arm the explicit pulse");
    Check(!trial.Cold(), "an explicit pulse is outside the first-pair watch");
    ++frame.sequence;
    Check(trial.Check(frame, 205) && !trial.Confirm(frame, kStereoProfile, false, 205), "keep the native frame at half size");
    frame.viewport = {0, 0, 3440, 1440};
    ++frame.sequence;
    Check(trial.Check(frame, 220) && !trial.Confirm(frame, kStereoProfile, true, 220), "first full frame is still native");
    ++frame.sequence;
    Check(trial.Check(frame, 230) && !trial.Confirm(frame, kStereoProfile, true, 230), "second full frame is still native");
    ++frame.sequence;
    Check(trial.Check(frame, 240) && trial.Confirm(frame, kStereoProfile, true, 240), "third full frame may publish the pair");
    trial.Submitted();
    Check(trial.submitted() == 1, "count the pair submitted to the native consumer");
    Check(!trial.Check(frame, 241) && trial.TakeRelease(241) && !trial.TakeRelease(242),
          "a repeated producer sequence ends the pulse and requests one release");
    trial.ConfirmRestore(frame, kFlatProfile);
    Check(!trial.restored(), "restoration waits for the original viewport");
    frame.viewport = kFlat.viewport;
    trial.ConfirmRestore(frame, kStereoProfile);
    Check(!trial.restored(), "restoration also waits for the original renderer profile");
    trial.ConfirmRestore(frame, kFlatProfile);
    Check(trial.restored() && !trial.releasing(), "confirm restore on the original route");
}

void Abort() {
    for (const int failure : {0, 1, 2, 3, 4, 5, 6}) {
        DualViewTrial trial;
        auto frame = Warm(trial);
        Check(trial.Start(kFlat, kFlatProfile, false, 200, 1500).empty(), "arm a fixture for the failure cases");
        ++frame.sequence;
        Check(trial.Check(frame, 210) && !trial.Confirm(frame, kStereoProfile, false, 210), "enter the leased transition");
        ++frame.sequence;
        if (failure == 0) {
            Check(!trial.Check(frame, 1700), "refuse frames at the expiry boundary");
        } else if (failure == 1) {
            ++frame.thread;
            Check(!trial.Check(frame, 220), "reject a different thread");
        } else if (failure == 2) {
            frame.viewport = {0, 0, 3200, 1200};
            Check(!trial.Check(frame, 220), "reject an unrecognized resolution");
        } else if (failure == 3) {
            frame.viewport = {0, 0, 3440, 1440};
            Check(trial.Check(frame, 220) && !trial.Confirm(frame, {}, true, 220), "host refusal fails closed");
        } else if (failure == 4) {
            frame.viewport = {0, 0, 3440, 1440};
            Check(trial.Check(frame, 220) && !trial.Confirm(frame, kStereoProfile, false, 220),
                  "reject a full resolution projection carrying temporal jitter");
        } else if (failure == 5) {
            Check(trial.Check(frame, 460) && !trial.Confirm(frame, kStereoProfile, false, 460),
                  "reject a half-size viewport that never reaches full scale");
        } else {
            trial.Cancel("menu opened or observation was stopped");
        }
        Check(!trial.requested() && trial.TakeRelease(500) && !trial.TakeRelease(501),
              "every disruption cancels without an automatic restart and releases once");
        Check(trial.WaitingForRestore(999) && !trial.WaitingForRestore(1000) && !trial.restored(),
              "without an original frame, restoration remains unconfirmed after the bounded observation");
    }
}

void StartDiagnostics() {
    DualViewTrial trial;
    std::string_view block = "stale";
    auto start = [&](DualViewFrame frame, std::optional<decima::RenderSettings> profile) {
        return trial.Start(frame, profile, false, 200, 1500, DualViewTrial::kWarmFrames, decima::kStandardEyeScale, true, &block);
    };
    auto pico = decima::kNativePico;
    pico.dynamic_resolution = true;
    auto head = kFull;
    head.head = ds2::ViewHead::Tracked;
    Check(!start(head, pico).empty() && block.empty(), "waiting for warmup cannot diagnose a stale renderer profile");
    head = Warm(trial, head);
    auto moved = head;
    ++moved.thread;
    Check(start(moved, pico) == "the sampled route changed" && block == "sample", "a different route needs a new sample");
    Check(start(head, pico) == "no valid sample for the original renderer profile" && block == "dynamic" && !trial.requested(),
          "dynamic resolution alone blocks native PICO and preserves the resampling signal");
    Check(!start(head, {}).empty() && block == "sample", "an unreadable profile does not inherit a previous diagnosis");
    pico.modes[1] = 1;
    Check(!start(head, pico).empty() && block == "profile", "dynamic resolution is not the only blocker with incompatible view modes");
    pico.modes[1] = 3;
    pico.scale = 0.75f;
    Check(!start(head, pico).empty() && block == "profile", "turning off dynamic resolution would not fix a scaled PICO profile");
    pico.dynamic_resolution = false;
    Check(!start(head, pico).empty() && block == "pico_scale", "scaled PICO needs native scale if the rest of the profile fits");
    pico.modes[1] = 1;
    Check(!start(head, pico).empty() && block == "profile", "other incompatible view modes rule out an isolated scale diagnosis");
    auto reduced = decima::RenderSettings{8, false, 2.f / 3, {0, 3}};
    for (float scale : {1.f / 3, .58f, 2.f / 3, .8f}) {
        reduced.scale = scale;
        Check(start(head, reduced) == "no valid sample for the original renderer profile" && block == "input_scale" &&
              !trial.requested(), "an unsupported reduced input is distinct from the requested per-eye scale");
    }
    reduced.dynamic_resolution = true;
    Check(!start(head, reduced).empty() && block == "profile", "a second blocker prevents an isolated scale diagnosis");
    reduced.dynamic_resolution = false;
    reduced.modes[1] = 1;
    Check(!start(head, reduced).empty() && block == "profile", "do not diagnose a stereo profile as a desktop input");
    reduced.modes[1] = 3;
    for (float scale : {-1.f, 0.f, 1.f, 1.2f}) {
        reduced.scale = scale;
        Check(!start(head, reduced).empty() && block == "profile", "only a reduced picture identifies a reduced input");
    }
    Check(!start(head, decima::RenderSettings{0, false, 1.0f, {0, 3}}).empty() && block == "viewport",
          "the jitter check is separate from renderer profile validation");
    Check(start(head, decima::kNativePico).empty() && block.empty() && trial.requested(),
          "native PICO with dynamic resolution off starts stereo without a stale refusal");

    DualViewTrial narrow;
    Warm(narrow);
    const decima::RenderSettings quality{5, false, 0.666852653f, {0, 3}};
    Check(narrow.Start(kFlat, quality, false, 200, 1500, DualViewTrial::kWarmFrames,
                       decima::kStandardEyeScale, false, &block) == "no valid sample for the original renderer profile" &&
          block == "pico_scale" && !narrow.requested(), "a reduced PICO viewport diagnoses scale before any native viewport check");
    Check(narrow.Start(kFlat, decima::kNativePico, true, 200, 1500, DualViewTrial::kWarmFrames,
                       decima::kStandardEyeScale, false, &block) == "full-scale stereo needs the whole picture of the game" &&
          block == "viewport", "even native PICO needs a full-width viewport");
}

void ScaledPico() {
    constexpr decima::RenderSettings pico{5, false, 0.666852653f, {0, 3}};
    constexpr auto drawn = [](int pixels) { return decima::DrawnLength(pixels, 0.666852653f); };
    DualViewTrial trial;
    auto head = kFull;
    head.head = ds2::ViewHead::Tracked;
    head.viewport = {0, 0, drawn(3584), drawn(2016)};
    head = Warm(trial, head);
    std::string_view block;
    const auto start = [&](bool headset) {
        return trial.Start(head, pico, false, 200, 1500, DualViewTrial::kWarmFrames, .8f, headset, &block);
    };
    Check(!start(true).empty() && block == "pico_scale", "never infer full size from a scaled single view");
    head.pico_output = {3584, 2000};
    Check(!start(true).empty() && block == "pico_scale", "both dimensions must match the PICO sample");
    head.pico_output = {3584, 2016};
    Check(!start(false).empty(), "a scene or diagnostic pulse cannot opt into automatic PICO recovery");
    Check(start(true).empty() && block.empty() && trial.original_profile() == pico, "verified PICO Quality starts a headset run");
    const auto scale = decima::SnapEyeScale(.6f, 3584, 2016);
    const decima::RenderSettings eyes{8, false, scale, {0, 1}};
    auto frame = head;
    ++frame.sequence;
    Check(trial.eye_scale() == scale && trial.Check(frame, 210, .8f) && !trial.Confirm(frame, eyes, false, 210),
          "wait for the native target to produce the requested eye scale");
    frame.viewport = {0, 0, decima::DrawnLength(3584, scale), decima::DrawnLength(2016, scale)};
    Check(frame.viewport == std::array{0, 0, 2144, 1208}, "stay inside the 2392 by 1352 PICO input");
    for (int i = 0; i < 3; ++i) {
        ++frame.sequence;
        Check(trial.Check(frame, 220 + i, .8f) && trial.Confirm(frame, eyes, false, 220 + i) == (i == 2),
              "settle two matching frames before drawing eyes from the verified full picture");
    }
    ++frame.sequence;
    Check(trial.Check(frame, 230, 1.0f) && trial.eye_scale() == scale && !trial.rescaled(),
          "a later request for full size cannot exceed the PICO limit");
    trial.Cancel("menu");
    Check(trial.TakeRelease(240), "release before returning to a menu");
    trial.ConfirmRestore(frame, pico);
    Check(!trial.restored(), "an eye viewport cannot prove restoration");
    trial.ConfirmRestore(head, pico);
    Check(trial.restored(), "restore the actual reduced viewport and PICO profile");
}

void PicoBuffers() {
    for (unsigned n = core::kLeastBlocks; n <= core::kMostBlocks; ++n) {
        const int width = 256 * n, height = 144 * n;
        const auto quality = static_cast<float>(static_cast<int>(width * .667f)) / width;
        const decima::RenderSettings pico{5, false, quality, {0, 3}};
        for (int percent = 50; percent <= 100; percent += 5) {
            const auto wanted = static_cast<float>(percent) / 100;
            DualViewTrial trial;
            auto frame = kFull;
            frame.head = ds2::ViewHead::Tracked;
            frame.viewport = {0, 0, decima::DrawnLength(width, quality), decima::DrawnLength(height, quality)};
            frame.pico_output = {width, height};
            frame = Warm(trial, frame);
            Check(trial.Start(frame, pico, false, 200, 1500, DualViewTrial::kWarmFrames, wanted, true).empty(),
                  "PICO Quality at a supported headset output");
            const auto scale = trial.eye_scale();
            const auto across = decima::DrawnLength(width, scale);
            Check(scale == decima::SnapEyeScale(wanted < .6f ? wanted : .6f, width, height) &&
                  across % 16 == 0 && across <= frame.viewport[2] && decima::DrawnLength(height, scale) <= frame.viewport[3],
                  "both aligned eyes fit in the original PICO buffers, preserving lower preferences");
        }
    }
}

void NativePico() {
    const decima::RenderSettings original{5, false, 1.0f, {0, 3}};
    DualViewTrial trial;
    auto frame = Warm(trial, kFull);
    Check(trial.Start(kFull, original, false, 200, 1500).empty() && trial.stereo_profile() == kStereoProfile,
          "the verified PICO profile can begin a transition at native resolution");
    ++frame.sequence;
    Check(trial.Check(frame, 210) && !trial.Confirm(frame, kStereoProfile, false, 210) && trial.requested(),
          "the last jittered native frame passes through");
    for (int i = 0; i < 3; ++i) {
        ++frame.sequence;
        Check(trial.Check(frame, 230 + i) && trial.Confirm(frame, kStereoProfile, true, 230 + i) == (i == 2),
              "require two full steady frames after switching away from PICO");
    }
    ++frame.sequence;
    Check(trial.Check(frame, 240) && !trial.Confirm(frame, kStereoProfile, false, 240) && trial.TakeRelease(240),
          "renewed jitter immediately ends a PICO trial");
    trial.ConfirmRestore(frame, original);
    Check(trial.restored(), "confirm the PICO baseline");

    DualViewTrial stuck;
    Warm(stuck, kFull);
    Check(stuck.Start(kFull, original, false, 100, 1500).empty() && !stuck.Confirm(frame, kStereoProfile, false, 110) &&
          !stuck.Confirm(frame, kStereoProfile, false, 360) && stuck.TakeRelease(360),
          "persistent PICO jitter also releases the renderer");
}

void NativeFullScale() {
    for (const std::int32_t aa : {0, 1}) {
        const decima::RenderSettings original{aa, false, 1.0f, {0, 3}};
        const decima::RenderSettings stereo{aa, false, 1.0f, {0, 1}};
        DualViewTrial half;
        Warm(half);
        Check(!half.Start(kFlat, original, true, 200, 1500).empty(), "full scale requires a native 3440x1440 sample");

        DualViewTrial trial;
        auto frame = Warm(trial, kFull);
        Check(!trial.Start(kFull, original, false, 200, 1500).empty(), "a jittered dry sample cannot arm full-scale stereo");
        Check(!trial.Start(kFull, {}, true, 200, 1500).empty(), "a full viewport cannot substitute for the captured profile");
        Check(trial.Start(kFull, original, true, 200, 1500).empty() && trial.native_scale() &&
              trial.original_profile() == original && trial.stereo_profile() == stereo, "arm the exact native profile");
        for (int i = 0; i < 3; ++i) {
            ++frame.sequence;
            Check(trial.Check(frame, 220 + i) && trial.Confirm(frame, stereo, true, 220 + i) == (i == 2),
                  "settle two unjittered native-size frames and submit without doubling again");
        }
        ++frame.sequence;
        Check(trial.Check(frame, 230) && !trial.Confirm(frame, stereo, false, 230) && trial.TakeRelease(230),
              "jitter reappearing at native size cancels the active pulse");
        trial.ConfirmRestore(frame, kFlatProfile);
        Check(!trial.restored(), "the historical half-scale profile is not the native baseline");
        trial.ConfirmRestore(frame, original);
        Check(trial.restored(), "confirm the native profile at the original full viewport");
    }
}

// The host draws the pair smaller and leaves the rest to DLSS, which wants the jitter that a plain pair refuses.
void Smaller() {
    const decima::RenderSettings dlss{8, false, decima::SnapEyeScale(decima::kStandardEyeScale, 3440, 1440), {0, 1}};
    for (const auto& original : {decima::kNativePico, decima::RenderSettings{0, false, 1.0f, {0, 3}}}) {
        DualViewTrial trial;
        auto frame = Warm(trial, kFull);
        Check(trial.Start(kFull, original, true, 200, 1500).empty() && !trial.dlss(), "nothing is known of DLSS before the host answers");
        ++frame.sequence;
        Check(trial.Check(frame, 210) && !trial.Confirm(frame, dlss, true, 210) && trial.requested() && trial.dlss(),
              "the host chose DLSS, and this frame still has the old size");
        frame.viewport = {0, 0, 2064, 864};
        for (int i = 0; i < 3; ++i) {
            ++frame.sequence;
            Check(trial.Check(frame, 220 + i) && trial.Confirm(frame, dlss, false, 220 + i) == (i == 2),
                  "settle at the smaller size, with jitter");
        }
        ++frame.sequence;
        Check(trial.Check(frame, 230) && !trial.Confirm(frame, kStereoProfile, true, 230) && trial.TakeRelease(230),
              "the host cannot change its mind during a run");
        frame.viewport = kFull.viewport;
        trial.ConfirmRestore(frame, original);
        Check(trial.restored(), "the original profile comes back at the full size");
    }

    DualViewTrial half;
    auto frame = Warm(half);
    Check(half.Start(kFlat, kFlatProfile, false, 200, 1500).empty() && (++frame.sequence, half.Check(frame, 210)) &&
          !half.Confirm(frame, dlss, false, 210) && half.requested(), "from a game that already draws at half size");
    frame.viewport = {0, 0, 2064, 864};
    ++frame.sequence;
    Check(half.Check(frame, 220) && !half.Confirm(frame, dlss, false, 220) && half.settled() == 1, "the size of a pair is the same");
    frame.viewport = kFull.viewport;
    ++frame.sequence;
    Check(!half.Check(frame, 230), "any other size ends the run");
}

// The player chooses how large each eye is drawn, and a pair keeps what it began with.
// The game draws on at the size before, whatever it is told.
void ASizeThatNeverComes() {
    const decima::RenderSettings original{0, false, 1.0f, {0, 3}};
    const auto profile = [](float wanted) { return decima::RenderSettings{8, false, decima::SnapEyeScale(wanted, 3440, 1440), {0, 1}}; };
    DualViewTrial stuck;
    auto frame = Warm(stuck, kFull);
    Check(stuck.Start(kFull, original, true, 300, 5000, DualViewTrial::kWarmFrames, 0.8f).empty(), "a game that does not follow");
    ++frame.sequence;
    Check(stuck.Check(frame, 310, 0.9f) && !stuck.Confirm(frame, profile(0.8f), true, 310), "a size that is wanted while the first one is on its way waits");
    frame.viewport = {0, 0, 2752, 1152};
    for (int i = 0; i < 3; ++i) {
        ++frame.sequence;
        const bool ready = stuck.Check(frame, 320 + i, 0.8f) && stuck.Confirm(frame, profile(0.8f), false, 320 + i);
        Check(ready == (i == 2), "it settles at the first size");
    }
    for (const std::uint64_t now : {330u, 400u, 500u, 579u}) {
        ++frame.sequence;
        Check(stuck.Check(frame, now, 0.9f) && stuck.Confirm(frame, profile(0.9f), false, now), "the pairs go on at the size before");
    }
    ++frame.sequence;
    Check(!stuck.Check(frame, 580, 0.9f) && stuck.state() == "the viewport did not follow the eye scale" && stuck.TakeRelease(581), "but not for ever");
}

void ChosenScale() {
    const decima::RenderSettings original{0, false, 1.0f, {0, 3}};
    const auto snapped = [](float wanted) { return decima::SnapEyeScale(wanted, 3440, 1440); };
    const auto profile = [&](float wanted) { return decima::RenderSettings{8, false, snapped(wanted), {0, 1}}; };

    DualViewTrial trial;
    auto frame = Warm(trial, kFull);
    Check(trial.Start(kFull, original, true, 200, 1500, DualViewTrial::kWarmFrames, 0.8f).empty() && trial.eye_scale() == snapped(0.8f),
          "the pair begins at the size that was wanted");
    ++frame.sequence;
    Check(trial.Check(frame, 210, 0.5f) && !trial.Confirm(frame, profile(0.6f), true, 210) && !trial.requested(),
          "a host that draws another size than the pair asked for is not believed");
    Check(trial.TakeRelease(211), "and the renderer is given back");

    DualViewTrial chosen;
    frame = Warm(chosen, kFull);
    Check(chosen.Start(kFull, original, true, 300, 1500, DualViewTrial::kWarmFrames, 0.8f).empty(), "again");
    ++frame.sequence;
    Check(chosen.Check(frame, 310, 0.8f) && !chosen.Confirm(frame, profile(0.8f), true, 310) && chosen.dlss(),
          "the host confirmed the size, and this frame still has the old viewport");
    frame.viewport = {0, 0, 2752, 1152};
    for (int i = 0; i < 3; ++i) {
        ++frame.sequence;
        Check(chosen.Check(frame, 320 + i, 0.8f) && chosen.Confirm(frame, profile(0.8f), false, 320 + i) == (i == 2),
              "settle at the size that was chosen");
    }
    ++frame.sequence;
    Check(chosen.Check(frame, 330, 0.801f) && chosen.eye_scale() == snapped(0.8f),
          "a change that comes to the same whole blocks is no change");
    const std::array<std::int32_t, 4> before = frame.viewport, after{0, 0, decima::DrawnLength(3440, snapped(0.9f)), decima::DrawnLength(1440, snapped(0.9f))};
    ++frame.sequence;
    Check(chosen.Check(frame, 331, 0.9f) && chosen.eye_scale() == snapped(0.9f) && chosen.Confirm(frame, profile(0.9f), false, 331),
          "another size goes to the host with this frame, which still has the one before");
    ++frame.sequence;
    Check(chosen.Check(frame, 332, 1.0f) && chosen.eye_scale() == snapped(0.9f) && chosen.Confirm(frame, profile(0.9f), false, 332),
          "one size after the other: the next waits until this one is there");
    frame.viewport = after;
    ++frame.sequence;
    Check(chosen.Check(frame, 333, 0.9f) && chosen.Confirm(frame, profile(0.9f), false, 333) && chosen.rescaled() == 1, "and the pairs went on all the time");
    frame.viewport = before;
    ++frame.sequence;
    Check(!chosen.Check(frame, 334, 0.9f) && chosen.state() == "the viewport changed unexpectedly", "the size before is over then");
    Check(chosen.TakeRelease(335) && !chosen.TakeRelease(336), "a pair that ends is given back once");
    frame.viewport = {0, 0, 3440, 1440};
    chosen.ConfirmRestore(frame, original);
    Check(chosen.restored(), "and the game is restored");
    for (std::uint32_t n = 0; n < DualViewTrial::kResumeFrames; ++n) {
        ++frame.sequence;
        chosen.Observe(frame);
    }
    Check(chosen.Start(kFull, original, true, 400, 1000, DualViewTrial::kResumeFrames, 0.9f).empty() && chosen.eye_scale() == snapped(0.9f),
          "the next pair begins at the new size");

    DualViewTrial plain;
    frame = Warm(plain, kFull);
    Check(plain.Start(kFull, original, true, 500, 1500, DualViewTrial::kWarmFrames, 0.8f).empty(), "a pair that is not in DLSS");
    ++frame.sequence;
    Check(plain.Check(frame, 510, 0.9f) && plain.requested() && !plain.dlss(), "has no use for the size, and goes on");

    DualViewTrial half;
    frame = Warm(half);
    Check(half.Start(kFlat, kFlatProfile, false, 600, 1500, DualViewTrial::kWarmFrames, 0.77f).empty() &&
          half.eye_scale() == snapped(0.77f) && half.eye_scale() != decima::SnapEyeScale(0.77f, 1720, 720),
          "the size is of the whole picture, not of the half that the game draws now");
}

void Requests() {
    const auto plain = ds2::ParsePairRequest(""), timed = ds2::ParsePairRequest("60000"), wide = ds2::ParsePairRequest("60000 1.1");
    Check(plain && plain->duration_ms == 1500 && plain->half_width == 0, "a short look needs no arguments");
    Check(timed && timed->duration_ms == 60000 && timed->half_width == 0, "keep the game's lens with a length alone");
    Check(wide && wide->duration_ms == 60000 && wide->half_width == 1.1f, "a headset's lens follows the length");
    for (const auto text : {"x", "60000 ", "60000x", "60000 nan", "60000 0.29", "60000 1.61", "60000 1 1", " 1"})
        Check(!ds2::ParsePairRequest(text), "refuse anything else");
}

void ReturnToHeadset() {
    const decima::RenderSettings original{0, false, 1.0f, {0, 3}};
    DualViewTrial trial;
    auto frame = Warm(trial, kFull);
    const auto resume = [&](std::uint64_t now) {
        return trial.Start(kFull, original, true, now, 2000, DualViewTrial::kResumeFrames, decima::kStandardEyeScale, true);
    };
    Check(!resume(200).empty(), "the screen stays up while the headset has no head in the game's camera");
    ++frame.sequence;
    frame.head = ds2::ViewHead::Fading;
    trial.Observe(frame);
    Check(!resume(220).empty(), "a pose returning to neutral cannot start the eyes");
    ++frame.sequence;
    frame.head = ds2::ViewHead::Tracked;
    trial.Observe(frame);
    Check(resume(240).empty(), "one tracked single view is enough after warmup, before the first pair");
    for (int i = 1; i <= 3; ++i) {
        ++frame.sequence;
        const auto at = 240 + 20 * i;
        Check(trial.Check(frame, at) && trial.Confirm(frame, kStereoProfile, true, at) == (i == 3), "eyes settle");
    }
    trial.Submitted();
    frame.head = ds2::ViewHead::Fading;
    ++frame.sequence;
    Check(trial.Check(frame, 320), "a brief loss keeps the pair while the camera keeps the last head");
    frame.head = ds2::ViewHead::None;
    ++frame.sequence;
    Check(!trial.Check(frame, 340) && !trial.requested() && trial.TakeRelease(340),
          "losing the head lease cannot leave stereo running from a different camera");
    Check(trial.ended().count == 1 && trial.ended().why == "the camera no longer takes the headset's head",
          "the end of a pair says why, after the pair has been given back");
    trial.ConfirmRestore(frame, original);
    for (std::uint32_t i = 0; i < DualViewTrial::kResumeFrames; ++i) {
        ++frame.sequence;
        trial.Observe(frame);
    }
    Check(trial.restored() && !resume(1000).empty(), "a restored viewport alone cannot resume the headset run");
    // The old single view remains available through the screen. A new tracked head must also match its optics.
    auto returned = trial;
    frame.head = ds2::ViewHead::Tracked;
    ++frame.sequence;
    returned.Observe(frame);
    decima::ViewFrustum lens{{1, 2, 3}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, .1f, 1000, .08f, -.08f, -.1f, .1f, 0};
    const std::array<float, 16> projection{1, 0, 0, 0, 0, 1.25f, 0, 0, 0, 0, 0, -1, 0, 0, .1f, 0};
    const auto try_again = [&](const auto& now, const auto& projected) {
        return ds2::SamePairProjection(lens, projection, now, projected) &&
               returned.Start(kFull, original, true, 1000, 2000, DualViewTrial::kResumeFrames, decima::kStandardEyeScale, true).empty();
    };
    auto current = lens;
    current.left -= .001f;
    Check(!try_again(current, projection) && !returned.requested(), "a changed lens cannot resume the sampled pair");
    auto shifted = projection;
    shifted[8] = .01f;
    Check(!try_again(lens, shifted) && !returned.requested(), "a changed projection cannot resume the sampled pair");
    current = lens;
    current.position[0] += 3;
    current.axis_right = {0, 1, 0};
    current.axis_forward = {-1, 0, 0};
    Check(try_again(current, projection), "a new tracked position and rotation can resume with the same optics");
    frame.head = ds2::ViewHead::None;
    Check(trial.Start(kFull, original, true, 1000, 1000, DualViewTrial::kResumeFrames).empty(),
          "an independent manual pair trial still needs no headset");
    ++frame.sequence;
    Check(trial.Check(frame, 1020), "a manual trial also remains active without a head");
}

void Continuous() {
    const decima::RenderSettings original{0, false, 1.0f, {0, 3}};
    DualViewTrial trial;
    auto frame = Warm(trial, kFull);
    Check(!trial.Start(kFull, original, true, 200, 0).empty() && !trial.Start(kFull, original, true, 200, 120'001).empty(),
          "a run needs a length of up to two minutes");
    Check(trial.Start(kFull, original, true, 200, 120'000).empty(), "start the longest run");
    for (std::uint64_t at = 220; at < 120'200; at += 20) {
        ++frame.sequence;
        Check(trial.Check(frame, at) && trial.Confirm(frame, kStereoProfile, true, at) == (at >= 260),
              "keep submitting pairs until the requested end");
    }
    ++frame.sequence;
    Check(!trial.Check(frame, 120'200) && trial.TakeRelease(120'200), "the run ends on time and releases the renderer");
    trial.ConfirmRestore(frame, original);
    Check(trial.restored(), "confirm the native profile before resuming");
    for (std::uint32_t n = 0; n < DualViewTrial::kResumeFrames; ++n) {
        Check(!trial.Start(kFull, original, true, 120'300, 1000, DualViewTrial::kResumeFrames).empty(), "a resumed run needs a short warmup");
        ++frame.sequence;
        trial.Observe(frame);
    }
    Check(!trial.Start(kFull, original, true, 120'300, 1000).empty() &&
          trial.Start(kFull, original, true, 120'300, 1000, DualViewTrial::kResumeFrames).empty(),
          "resuming waits for thirty frames, a first run for sixty");
}

void ChangedLens() {
    using ds2::CheckLens;
    using ds2::LensCheck;
    auto current = kFull;
    current.sequence = 12;
    Check(CheckLens(kFull, current, 12) == LensCheck::Pending, "the previous camera is not the new consumer yet");
    ++current.sequence;
    Check(CheckLens(kFull, current, 12) == LensCheck::Ready, "one more validated single view from the same producer");
    Check(CheckLens(kFull, current, 14) == LensCheck::Lost && CheckLens(kFull, current, 0) == LensCheck::Lost,
          "no lens return from a backwards sequence or an unconfirmed camera");
    auto other = current;
    ++other.thread;
    Check(CheckLens(kFull, other, 12) == LensCheck::Lost, "another thread cannot offer a camera");
    other = current;
    ++other.renderer;
    Check(CheckLens(kFull, other, 12) == LensCheck::Lost, "even the same thread can be running another renderer");
}
}  // namespace

int main() {
    ColdRun();
    SettlingProjection();
    ChangedLens();
    PulseAndRestore();
    Requests();
    Continuous();
    ReturnToHeadset();
    Abort();
    NativeFullScale();
    StartDiagnostics();
    ScaledPico();
    PicoBuffers();
    NativePico();
    Smaller();
    ChosenScale();
    ASizeThatNeverComes();
}
