#include "decima/fsr_pair.h"
#include "decima/fsr_api.h"

#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using decima::fsr::Frame;
using decima::fsr::Pair;
using decima::sky::VectorScale;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "fsr pair: %s\n", why);
    std::exit(1);
}

Frame Sample(unsigned serial) {
    Frame frame{};
    frame.generation = 7;
    frame.draw = 2000 + serial;
    frame.drawn = {1840, 1040};
    frame.shown = {2304, 1296};
    frame.jitter_pixels = {-.125f, .375f};
    frame.motion_pixels = {-920.f, 520.f};
    frame.inverted_depth = frame.jittered_vectors = frame.render_resolution_vectors = true;
    frame.camera.serial = serial;
    for (int i = 0; i < 2; ++i) {
        auto& eye = frame.camera.eyes[i];
        eye.viewport = {0, 0, (i + 1) * 920, 1040};
        eye.camera.frustum.axis_forward = {0, 1, 0};
        eye.camera.frustum.axis_up = {0, 0, 1};
        auto& p = eye.camera.camera_to_projected;
        p[0] = i ? .5f : 1.f;
        p[4] = i ? .5f : 0.f;
        p[7] = p[10] = 1;
        p[13] = -.1f;
    }
    return frame;
}

void LocalTiles() {
    Pair pair;
    auto frame = Sample(41);
    auto first = pair.Begin(frame);
    Check(first && first->reset && !first->guides, "start independent histories");
    const auto& a = first->left;
    const auto& b = first->right;
    Check(!a.tile.drawn_left && !a.tile.shown_left && a.tile.drawn.width == 920 && b.tile.drawn_left == 920 &&
          a.tile.shown.width == 1152 && b.tile.shown_left == 1152 && b.tile.shown.width == 1152, "equal eye extents, no seam");
    Check(a.motion_pixels == VectorScale{-460, 520} && b.motion_pixels == VectorScale{-920, 520}, "each record in pixels");
    Check(a.jitter_pixels == frame.jitter_pixels && b.jitter_pixels == frame.jitter_pixels, "same subpixel jitter");
    Check(pair.Complete(frame.draw, true, true), "both dispatched");

    const auto second = pair.Begin(Sample(42));
    Check(second && !second->reset && second->guides && second->guides->serial == 42, "depth and motion for this pair");
    const auto& rows = second->guides->rows;
    Check(rows[2] == 0 && rows[14] == 0 && std::abs(rows[3] * a.motion_pixels[0] - 1) < .00001f &&
          std::abs(rows[15] * b.motion_pixels[0] - 1) < .00001f && rows[7] == rows[19], "both vector spaces round trip");
    Check(!pair.Complete(2042, true, false), "right eye refused, do not publish the left one");
    Check(pair.Begin(Sample(43))->reset && pair.Complete(2043, true, true), "both histories recover together");
    Check(!pair.Begin(Sample(43)), "duplicate frame rejected");
}

void Boundaries() {
    const auto resets = [](Frame next) {
        Pair pair;
        Check(pair.Begin(Sample(10)) && pair.Complete(2010, true, true), "seed");
        const auto job = pair.Begin(next);
        Check(job && job->reset && !job->guides, "restart without an unrelated guide");
    };
    resets(Sample(12));
    auto frame = Sample(11);
    frame.reset = true;
    resets(frame);
    frame = Sample(11);
    ++frame.generation;
    resets(frame);
    frame = Sample(11);
    frame.shown.width += 16;
    resets(frame);

    Pair pair;
    Check(pair.Begin(Sample(1)) && !pair.Begin(Sample(2)), "no nested dispatch");
    Check(!pair.Complete(2001, true, true), "forget a crossed submission");
    Check(pair.Begin(Sample(2)) && !pair.Complete(2003, true, true), "no guide for another draw");
    const auto refused = [&](auto change) {
        auto bad = Sample(3);
        change(bad);
        Check(!pair.Begin(bad), "unknown input must remain on the game's original path");
    };
    refused([](Frame& f) { f.draw = 0; });
    refused([](Frame& f) { f.generation = 0; });
    refused([](Frame& f) { f.camera.eyes[1].viewport[2] /= 2; });
    refused([](Frame& f) { f.camera.eyes[0].camera.camera_to_projected[13] = 0; });
    refused([](Frame& f) { f.drawn.width -= 8; });
    refused([](Frame& f) {
        // Both camera records must meet the minimum width that the next guide reads.
        f.drawn.width = 64;
        f.camera.eyes[0].viewport[2] = 32;
        f.camera.eyes[1].viewport[2] = 64;
        f.motion_pixels[0] = -32;
    });
    refused([](Frame& f) { f.shown.height = 0; });
    refused([](Frame& f) { f.jitter_pixels[1] = std::numeric_limits<float>::quiet_NaN(); });
    refused([](Frame& f) { f.motion_pixels[0] = 920; });
    refused([](Frame& f) { f.inverted_depth = false; });
    refused([](Frame& f) { f.jittered_vectors = false; });
    refused([](Frame& f) { f.render_resolution_vectors = false; });
}

struct Driver {
    inline static unsigned one = 0, two = 0, creates = 0, destroys = 0;
    inline static bool fail = false;
    static std::uint32_t Make(void** handle, const decima::fsr::CreateInfo* settings, const void* allocator) {
        Check(allocator && settings->type == 0x10000 && settings->backend->type == 2 &&
              settings->shown.width == 1152 && settings->maximum.width == 920, "create with local sizes");
        if (fail) return 9;
        *handle = creates++ ? &two : &one;
        return 0;
    }
    static std::uint32_t Run(void** handle, const decima::fsr::SubmitInfo* info) {
        Check(info->type == 0x10001, "upscaling only");
        ++*static_cast<unsigned*>(*handle);
        return *handle == &one ? 0u : 17u;
    }
    static std::uint32_t Drop(void** handle, const void* allocator) {
        Check(allocator && *handle, "no double destroy");
        *handle = nullptr;
        ++destroys;
        return 0;
    }
};

void Lifetime() {
    using namespace decima::fsr;
    decima::dlss::Arguments bytes{};
    const auto sample = Sample(5);
    std::memcpy(bytes.bytes.data(), &sample.drawn, sizeof(sample.drawn));
    std::memcpy(bytes.bytes.data() + 0x10, sample.jitter_pixels.data(), sizeof(sample.jitter_pixels));
    bytes.bytes[0x39] = bytes.bytes[0x3A] = std::byte{1};
    auto input = Decode(bytes);
    Check(input.drawn == sample.drawn && input.jitter == sample.jitter_pixels, "decode the common arguments");
    const auto eyes = Pair{}.Begin(sample);
    Check(eyes.has_value(), "local geometry");
    const Backend backend{2, nullptr, &bytes};
    const auto settings = Settings(input, eyes->left, backend);
    Check(settings && settings->flags == 13, "creation flags from the native arguments");
    input.flags[7] = 1;
    Check(!Settings(input, eyes->right, backend), "no display-sized vectors");

    Contexts pair;
    const Api api{Driver::Make, Driver::Drop, Driver::Run};
    const SubmitInfo job{};
    Check(!pair.Open(1, api, &bytes, *settings) && !pair.ready(), "no isolated second context");
    Check(pair.Open(0, api, &bytes, *settings) && !pair.ready(), "first context only");
    Driver::fail = true;
    Check(!pair.Open(1, api, &bytes, *settings) && pair.Submit(0, job) != 0 && Driver::one == 0, "second context refused");
    Check(pair.Close() && Driver::destroys == 1, "release a partial pair");
    Driver::fail = false;
    Driver::creates = 0;
    Check(pair.Open(0, api, &bytes, *settings) && pair.Open(1, api, &bytes, *settings) && pair.ready(), "separate histories");
    Check(pair.Submit(0, job) == 0 && pair.Submit(1, job) == 17 && Driver::one == 1 && Driver::two == 1, "independent dispatch results");
    Check(pair.Close() && pair.Close() && Driver::destroys == 3 && !pair.ready(), "destroy once per live context");
}

void PlayerCard() {
    using namespace decima::fsr;
    const Support card{.vendor = 0x1002, .adapter = 42, .hardware = true, .game = true, .functions = true, .marker = true, .room = true};
    Selection ready;
    ready.PlayerGraphicsReady(true);
    Check(!ready.ProtectedPlayer(), "a protected profile alone has no presenting adapter");
    Check(ready.Begin(card) && ready.Matches(42) && !ready.Matches(43), "only the presenting AMD adapter");
    Check(ready.ProtectedPlayer(), "a verified, protected Radeon may request native input");
    ready.PlayerGraphicsReady(false);
    Check(!ready.ProtectedPlayer(), "losing graphics protection also blocks Radeon changes");
    ready.PlayerGraphicsReady(true);
    Check(ready.Begin(card), "ordinary headset restart on the original adapter");
    ready.Paired(70);
    Check(ready.PairReady(70) && !ready.PairReady(0) && !ready.PairReady(71), "publish only the successful stereo draw");
    ready.Paired(86);
    Check(!ready.PairReady(70) && ready.PairReady(86), "reusing a place cannot name an older draw");
    Check(!ready.Refuse("first") && !ready.Refuse("second") && !ready.Begin(card) && !ready.Matches(42) &&
          std::strcmp(ready.Failure(), "first") == 0, "a failed session cannot reopen or lose the first reason");
    Selection nvidia;
    nvidia.PlayerGraphicsReady(false);
    Check(nvidia.Begin({0x10DE, 7, true}) && nvidia.route() == Route::Player && !nvidia.Matches(7) && !nvidia.Failure(),
          "NVIDIA takes the ordinary path even without FSR");
    Check(nvidia.PairReady(0), "normal presentation does not need FSR witnesses");
    Check(!nvidia.ProtectedPlayer() && !nvidia.MayBorrowGraphics(), "native changes need the Player's desktop settings guard");
    nvidia.PlayerGraphicsReady(true);
    Check(nvidia.ProtectedPlayer(), "the protected GeForce session may request native input");
    Support other_headset{.vendor = 0x10DE, .adapter = 7, .hardware = true, .headset = 7 + (1ULL << 32)};
    Check(!nvidia.Begin(other_headset) && !nvidia.Failure() && !nvidia.ProtectedPlayer() && !nvidia.MayBorrowGraphics(),
          "a headset on a different card must not trigger a GeForce resize, even after a good opening");
    other_headset.headset = 7;
    Check(nvidia.Begin(other_headset) && nvidia.ProtectedPlayer(), "retry when OpenXR returns to the presenting card");
    nvidia.PlayerGraphicsReady(false);
    Check(!nvidia.ProtectedPlayer() && !nvidia.MayBorrowGraphics(), "loss of the guard closes the path again");
    Check(nvidia.CheckPresent(8) && !nvidia.Failure(), "the FSR adapter check leaves other routes alone");
    Selection headset, present;
    headset.PlayerGraphicsReady(true);
    present.PlayerGraphicsReady(true);
    auto attached = card;
    attached.headset = card.adapter;
    Check(present.Begin(attached) && present.CheckPresent(card.adapter) && !present.Failure(),
          "another queue on the selected card does not stop the session");
    attached.headset = card.adapter + (1ULL << 32);
    const bool refused_headset = !headset.Begin(attached) && headset.Failure() && !headset.Begin(card);
    const bool refused_present = !present.CheckPresent(attached.headset) && present.Failure() && !present.Begin(card);
    Check(refused_headset && refused_present, "both a different OpenXR card and a changed Present card must stop retries");
    Check(core::FsrStop{}.Once(headset.Failure()) == "fsr stopped adapter" &&
          core::FsrStop{}.Once(present.Failure()) == "fsr stopped card_lost" && !present.ProtectedPlayer(),
          "distinguish a different headset adapter from losing the presenting card");
    Selection missed;
    missed.PlayerGraphicsReady(true);
    Check(missed.Begin(card), "begin missing-camera example");
    for (int i = 0; i < 60; ++i) Check(!missed.PairReady(15), "no unverified pair");
    Check(missed.Failure() && !missed.Begin(card), "stop VR on a persistent loss of the draw identity");
    Selection unprotected;
    unprotected.PlayerGraphicsReady(false);
    Check(!unprotected.Begin(card), "desktop settings must be private");
    const auto refused = [&](auto change) {
        Selection test;
        test.PlayerGraphicsReady(true);
        auto bad = card;
        change(bad);
        Check(!test.Begin(bad) && test.Failure() && !test.ProtectedPlayer() && !test.Begin(card), "unconfirmed card or missing capability remains flat");
    };
    refused([](Support& s) { s.vendor = 0; });
    refused([](Support& s) { s.adapter = 0; });
    refused([](Support& s) { s.hardware = false; });
    refused([](Support& s) { s.game = false; });
    refused([](Support& s) { s.functions = false; });
    refused([](Support& s) { s.marker = false; });
    refused([](Support& s) { s.room = false; });
    Selection other;
    other.PlayerGraphicsReady(true);
    auto changed = card;
    changed.adapter = 43;
    Check(other.Begin(card) && !other.Begin(changed), "a changed presenting adapter cannot inherit the original route");
    Check(core::FsrStop{}.Once(other.Failure()) == "fsr stopped card_lost", "report a different Radeon on reopening");
    Selection missing, wrong_vendor, geForce;
    missing.PlayerGraphicsReady(true);
    wrong_vendor.PlayerGraphicsReady(true);
    geForce.PlayerGraphicsReady(true);
    Check(missing.Begin(card) && !missing.Begin({}) && core::FsrStop{}.Once(missing.Failure()) == "fsr stopped card_lost",
          "report a missing Radeon on reopening");
    Check(wrong_vendor.Begin(card) && !wrong_vendor.Begin({0x10DE, card.adapter, true}) &&
          core::FsrStop{}.Once(wrong_vendor.Failure()) == "fsr stopped card_lost",
          "a matching identifier cannot certify a new vendor");
    Check(geForce.Begin({0x10DE, 7, true}) && !geForce.Begin({}) && geForce.Failure() &&
          core::FsrStop{}.Once(geForce.Failure()).empty(), "do not report an FSR error for a lost GeForce");
}

void NativeInputs() {
    using namespace decima::fsr;
    const auto sample = Sample(85);
    decima::dlss::Constants original{};
    const auto scale = decima::sky::kLeftScale;
    std::memcpy(original.bytes.data() + 0x140, sample.jitter_pixels.data(), sizeof(sample.jitter_pixels));
    std::memcpy(original.bytes.data() + 0x148, scale.data(), sizeof(scale));
    Inputs input{};
    input.drawn = sample.shown;
    input.jitter = sample.jitter_pixels;
    input.flags[1] = input.flags[2] = 1;
    input.motion = scale;
    const auto read = [&] {
        return LocalFrame(input, original, sample.drawn, sample.shown, sample.camera, sample.draw, sample.generation, false);
    };
    const auto frame = read();
    Check(frame && frame->drawn == sample.drawn && frame->motion_pixels == sample.motion_pixels && !frame->reset,
          "camera extent and untouched atlas scale");
    input.flags[0] = 1;
    Check(read() && read()->reset, "the game reset both histories");
    input.flags[3] = 1;
    Check(!read(), "reject an unobserved native depth convention before either eye runs");
    input.flags[3] = 0;
    input.motion = decima::sky::kRightScale;
    Check(!read(), "the right eye's correction must not be applied twice");
    input.motion = scale;
    input.jitter[0] = .2f;
    Check(!read(), "jitter is for a different camera");
}
}  // namespace

int main() {
    LocalTiles();
    Boundaries();
    Lifetime();
    PlayerCard();
    NativeInputs();
}
