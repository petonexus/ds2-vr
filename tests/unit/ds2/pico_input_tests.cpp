// CPU-only. The game copies pending graphics into its active options. The
// renderer and swapchain are independent and can still have the previous size.
#include "ds2/pico_input.h"
#include "ds2/dual_view_trial.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "decima/display_size.h"

namespace {
using namespace decima::dlss;
using namespace ds2;
constexpr int kApp = 0xA1BB550, kCard = 0xA1BB630, kActive = 0x808, kQueued = 0x910;
constexpr int kAA = 0x8C, kMethod = 0xC4, kQuality = 0xC8, kDynamic = 0x50, kGeneration = 0x100;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "PICO input: %s\n", why);
    std::exit(1);
}

void Put(void* p, int at, const auto& value) {
    std::memcpy(static_cast<std::byte*>(p) + at, &value, sizeof value);
}

struct Game {
    std::byte* base;
    std::array<std::byte, 0x1000> app{};
    std::array<std::byte, 0xB0> card{};
    PicoTarget target{app.data(), this, {3584, 2016}};
    PicoInputs inputs;

    explicit Game(std::byte* image) : base(image) {
        Put(base, kApp, app.data());
        Put(base, kCard, card.data());
        Put(app.data(), 0, base + 0x3223D30);
        for (const auto at : {kActive, kQueued}) {
            Put(app.data(), at + kAA, 3);
            Put(app.data(), at + kMethod, 1);
            Put(app.data(), at + kQuality, 3);
        }
        card[0x0A] = std::byte{1};
    }

    std::uint64_t Begin() {
        app[decima::kPendingChangeAt] = std::byte{1};
        return inputs.Begin(base, target);
    }

    void Complete(std::uint64_t id) {
        std::memcpy(app.data() + kActive, app.data() + kQueued, kQueued - kActive);
        app[decima::kPendingChangeAt] = std::byte{};
        inputs.Applied(base, id, target);
    }

    std::optional<PicoInput> Sample(std::uint64_t now) { return inputs.Sample(base, target, now); }

    PicoInput Reduced() {
        const auto id = Begin();
        Check(id && !Sample(1), "no loan during the native apply");
        Complete(id);
        Check(!Sample(10) && !Sample(259), "let a transient settle without changing any graphics options");
        const auto source = Sample(260);
        Check(source && source->profile == kPicoAa, "a later sample can use a confirmed fixed 3/0");
        return *source;
    }
};

void NativeRequest(std::byte* image) {
    for (int method : {0, 1, 2, 3, 4}) for (int dynamic : {0, 60}) for (int generation : {0, 1}) {
        Game g(image);
        for (const auto at : {kActive, kQueued}) {
            Put(g.app.data(), at + kAA, method + 2);
            Put(g.app.data(), at + kMethod, method);
            Put(g.app.data(), at + kDynamic, dynamic);
            Put(g.app.data(), at + kGeneration, generation);
        }
        auto expected = g.app;
        expected[decima::kPendingChangeAt] = std::byte{1};
        Put(expected.data(), kQueued + kAA, 3);
        for (int field : {kMethod, kDynamic, kGeneration}) Put(expected.data(), kQueued + field, 0);
        const auto id = g.Begin();
        Check(g.app == expected, "normalize only the pending graphics request, leaving the active profile for comparison");
        const std::array<int, 4> full{0, 0, 3584, 2016};
        Check(!g.inputs.Fits(image, g.target, full, 1), "pending options cannot confirm native targets");
        g.Complete(id);
        Check(g.inputs.Fits(image, g.target, full, 1) && !g.inputs.Fits(image, g.target, full, .5f) &&
              !g.inputs.Fits(image, g.target, {0, 0, 2392, 1344}, 1), "the game must deliver the full requested size");
        const bool reduced = method == 1 && !dynamic && !generation;
        Check(!g.Sample(1) && g.Sample(300).has_value() == reduced, "only fixed PICO Quality can authorize a reduced pair");
        auto loan = SwapOptions(image, kDlss, kPicoAa);
        Check(loan && Asked(image) && RestoreOptions(image, loan) && g.inputs.Fits(image, g.target, full, 1),
              "the per-eye upscaler can borrow the native profile and give it back after a menu");
        g.app[decima::kPendingChangeAt] = std::byte{1};
        g.inputs.ReturnInput(image, g.target.app);
        Check(std::memcmp(g.app.data() + kQueued, expected.data() + kActive, kQueued - kActive) == 0,
              "give the last requested settings back to the game on leaving VR");
    }
}

void UserEdit(std::byte* image) {
    Game g(image);
    Put(g.app.data(), kQueued + kDynamic, 60);
    g.Complete(g.Begin());
    g.app[decima::kPendingChangeAt] = std::byte{1};
    Put(g.app.data(), kQueued + kDynamic, 90);
    const auto later = g.app;
    g.inputs.ReturnInput(image, g.target.app);
    Check(g.app == later, "a newer menu choice takes priority over VR restoration");
    for (int quality : {0, 4, 5}) {
        Game unknown(image);
        Put(unknown.app.data(), kQueued + kQuality, quality);
        unknown.app[decima::kPendingChangeAt] = std::byte{1};
        const auto original = unknown.app;
        Check(!unknown.Begin() && unknown.app == original, "unrecognized PICO quality cannot authorize an edit");
    }
    Game native(image);
    for (int at : {kActive, kQueued}) Put(native.app.data(), at + kMethod, 0);
    native.app[decima::kPendingChangeAt] = std::byte{1};
    const auto compatible = native.app;
    Check(!native.Begin() && compatible == native.app, "preserve compatible PICO antialiasing with no upscaling");
}

void Origin(std::byte* image) {
    Game g(image);
    const auto legacy = g.Sample(0);
    Check(legacy && legacy->profile == kPico, "ordinary fixed 3/1 needs no delay");
    auto other = g.app;
    Put(image, kApp, other.data());
    auto swapped = g.target;
    swapped.app = other.data();
    Check(!g.inputs.Borrow(image, *legacy, swapped, 1) && other == g.app, "same settings in a different app are not the sample");
    Put(image, kApp, g.app.data());
    Put(g.app.data(), kActive + kMethod, 0);
    Put(g.app.data(), kQueued + kMethod, 0);
    Check(!g.Sample(1) && !g.Sample(1000), "an unrelated 3/0 never authorizes reduced targets");
    Put(g.app.data(), kQueued + kMethod, 1);
    g.Complete(g.Begin());
    Check(!g.Sample(1001) && !g.Sample(2000), "the apply must have started with an active 3/1");

    Game abandoned(image);
    const auto pending = abandoned.Begin();
    abandoned.inputs.Forget();
    abandoned.Complete(pending);
    Check(!abandoned.Sample(1) && !abandoned.Sample(501), "a late apply cannot reopen a canceled session");

    Game changed(image);
    const auto previous = changed.Reduced();
    Put(changed.app.data(), kActive + kMethod, 1);
    const auto current = changed.Sample(300);
    Check(current && current->profile == kPico, "3/1 now has its own source");
    Put(changed.app.data(), kActive + kMethod, 0);
    Check(!changed.Sample(301) && !changed.Sample(601), "observed 3/0 to 3/1 to 3/0 invalidates the original apply");
    Put(changed.app.data(), kActive + kMethod, 1);
    Put(changed.app.data(), kQueued + kMethod, 1);
    const auto fresh = changed.Reduced();
    changed.inputs.Forget(&previous);
    Check(fresh != previous && !changed.inputs.Borrow(image, previous, changed.target, 602) && changed.Sample(603) == fresh,
          "only the latest generation may lend or cancel");
}

void Recheck(std::byte* image) {
    for (const int field : {kAA, kMethod, kQuality, kDynamic, kGeneration}) {
        for (const int at : {kActive, kQueued}) {
            Game g(image);
            const auto source = g.Reduced();
            g.app[at + field] ^= std::byte{1};
            const auto before = g.app;
            Check(!g.inputs.Borrow(image, source, g.target, 261) && g.app == before, "profile drift vetoes the write");
            g.app[at + field] ^= std::byte{1};
            Check(!g.Sample(262) && !g.Sample(700), "restoring the same values does not restore authorization");
        }
    }
    for (int mode = 0; mode < 8; ++mode) {
        Game g(image);
        const auto source = g.Reduced();
        auto target = g.target;
        if (mode == 0) target.app = nullptr;
        if (mode == 1) target.chain = &source;
        if (mode == 2) target.output[0] -= 16;
        if (mode == 3) target.output[1] -= 16;
        if (mode == 4) g.app[decima::kPendingChangeAt] = std::byte{1};
        if (mode == 5) g.card[0x0A] = std::byte{};
        if (mode == 6) decima::fsr::selection.PlayerGraphicsReady(false);
        if (mode == 7) g.inputs.Forget(&source);
        const auto before = g.app;
        Check(!g.inputs.Borrow(image, source, target, 261) && g.app == before, "changed owner, size or guard cannot borrow");
        g.app[decima::kPendingChangeAt] = std::byte{};
        g.card[0x0A] = std::byte{1};
        decima::fsr::selection.PlayerGraphicsReady(true);
        Check(!g.Sample(262) && !g.Sample(700), "a refused source needs another native apply");
    }
}

void AfterWrite(std::byte* image) {
    for (bool normalized : {false, true}) for (int mode = 0; mode < 12; ++mode) {
        Game g(image);
        const auto initial = g.Sample(0);
        Check(initial.has_value(), "available 3/1");
        const auto source = normalized ? g.Reduced() : *initial;
        auto loan = g.inputs.Borrow(image, source, g.target, 261);
        Check(loan.has_value(), "acquired before an independent edit");
        auto current = g.target;
        auto alternate = g.app;
        if (mode == 0) Put(g.app.data(), kActive + kMethod, 1);
        if (mode == 1) Put(g.app.data(), kActive + kAA, 2);
        if (mode == 2) Put(g.app.data(), kActive + kQuality, 2);
        if (mode == 3) Put(g.app.data(), kActive + kDynamic, 1);
        if (mode == 4) Put(g.app.data(), kActive + kGeneration, 1);
        if (mode == 5) g.app[decima::kPendingChangeAt] = std::byte{1};
        if (mode == 6) Put(image, kApp, alternate.data());
        if (mode == 7) current.chain = &current;
        if (mode == 8) current.output[1] -= 16;
        if (mode == 9) g.card[0x0A] = std::byte{};
        if (mode == 10) decima::fsr::selection.PlayerGraphicsReady(false);
        if (mode == 11) g.inputs.Forget();
        auto expected = g.app;
        const auto other = alternate;
        Check(!g.inputs.Confirm(source, *loan, current), "late change cannot authorize a pair or enable the ceiling");
        decima::fsr::selection.PlayerGraphicsReady(true);
        const bool owned = mode != 0 && mode != 1 && mode != 6;
        if (owned) {
            Put(expected.data(), kActive + kAA, source.profile.antialiasing);
            Put(expected.data(), kActive + kMethod, source.profile.upscaler);
        }
        Check(RestoreOptions(image, loan) == owned && !loan && expected == g.app && other == alternate,
              "return only a fully owned profile, preserve concurrent edits and never write another app");
    }
}

void Return(std::byte* image) {
    Game g(image);
    const auto source = g.Reduced();
    const auto before = g.app;
    auto eyes = g.inputs.Borrow(image, source, g.target, 261);
    auto expected = before;
    Put(expected.data(), kActive + kAA, 4);
    Check(eyes && g.inputs.Confirm(source, *eyes, g.target) && eyes->before == kPicoAa && g.app == expected && Asked(image),
          "only AA changes, method stays off");

    DualViewTrial trial;
    DualViewFrame frame{7, 12, 1, {0, 0, 2392, 1352}, ViewHead::Tracked, g.target.output};
    for (unsigned i = 0; i < DualViewTrial::kWarmFrames; ++i) {
        ++frame.sequence;
        trial.Observe(frame);
    }
    constexpr decima::RenderSettings reduced{5, false, .666852653f, {0, 3}};
    Check(trial.Start(frame, reduced, false, 270, 1500, DualViewTrial::kWarmFrames, .8f, true).empty() &&
          trial.eye_scale() <= .6f && decima::DrawnLength(3584, trial.eye_scale()) == 2144 &&
          decima::DrawnLength(2016, trial.eye_scale()) == 1208, "a reduced fallback never exceeds the small input surfaces");
    trial.Cancel("screen");
    Check(RestoreOptions(image, eyes) && !eyes && g.app == before, "cancel returns the exact 3/0 profile");
    Check(!g.inputs.Borrow(image, source, g.target, 271), "a spent sample cannot borrow again");
    const auto next = g.Sample(272);
    Check(next && next != source, "a fresh resume can use the same confirmed apply");
    eyes = g.inputs.Borrow(image, *next, g.target, 273);
    Check(eyes && RestoreOptions(image, eyes) && g.app == before, "a second loan has its own restoration");
    Put(g.app.data(), kActive + kAA, 2);
    const auto changed = g.app;
    Check(RestoreOptions(image, eyes) && g.app == changed, "a second release cannot overwrite a later edit");
    g.app = before;
    g.inputs.Forget();
    Check(!g.Sample(274) && !g.Sample(700), "native targets or VR exit retire the exception even if the numbers recur");
}

void Radeon(std::byte* image) {
    auto& player = decima::fsr::selection;
    Check(player.Begin({0x1002, 42, true, true, true, true, true, 42}), "verified Radeon route");
    Game g(image);
    g.card[0x0A] = std::byte{};
    g.card[0x0B] = std::byte{1};
    Check(!g.Sample(0), "Radeon refuses reduced 3/1");
    g.Complete(g.Begin());
    Check(!g.Sample(1) && !g.Sample(501), "the native apply never enables a reduced Radeon pair");
}
}  // namespace

int main() {
    auto* image = static_cast<std::byte*>(VirtualAlloc(nullptr, 0xA200000, MEM_RESERVE, PAGE_NOACCESS));
    Check(image && VirtualAlloc(image + 0xA1BB000, 0x1000, MEM_COMMIT, PAGE_READWRITE), "private app slots");
    auto& player = decima::fsr::selection;
    player.PlayerGraphicsReady(true);
    Check(player.Begin({0x10DE, 42, true, true, true, true, true, 42}), "verified GeForce route");
    NativeRequest(image);
    UserEdit(image);
    Origin(image);
    Recheck(image);
    AfterWrite(image);
    Return(image);
    Radeon(image);
    VirtualFree(image, 0, MEM_RELEASE);
}
