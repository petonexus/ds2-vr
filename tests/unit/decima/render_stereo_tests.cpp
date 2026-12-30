#include "decima/render_stereo_detail.h"

#include <windows.h>

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {
using namespace decima;
using namespace decima::detail;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "stereo renderer: %s\n", why);
    std::exit(1);
}

constexpr RenderSettings kBaseline{8, false, 0.5f, {0, 3}};
constexpr RenderSettings kOverride{0, false, 1.0f, {0, 1}};
// What the player gets by standard, for a game at 3440 x 1440: 2064 x 864.
const float kStandard = SnapEyeScale(kStandardEyeScale, 3440, 1440);
const RenderSettings kWithDlss{8, false, kStandard, {0, 1}};

struct Fixture {
    struct Data {
        alignas(16) std::array<std::byte, 0xA00> renderer;
        std::array<std::uint8_t, 4> modes{0, 3, 17, 23};
        explicit Data(const void* table) {
            renderer.fill(std::byte{0x42});
            Put(0, table);
            Put(0x20, static_cast<const void*>(&renderer[0x10]));
            Put(0xA8, static_cast<const void*>(&renderer[0x18]));
            Put(0x90, kBaseline.antialiasing);
            Put(0x5D4, kBaseline.scale);
            renderer[0x9C8] = std::byte{};
        }
        void Put(std::size_t offset, const auto& value) { std::memcpy(renderer.data() + offset, &value, sizeof value); }
    };
    int destructor = 0;
    const void* table[1]{&destructor};
    Data first{table}, second{table};
    const void* current = first.renderer.data();
    const void* modes = first.modes.data();
    std::uint32_t count = 2;
    static inline bool asked = false;  // for DLSS
    StereoRenderer probe{{&current, &modes, &count, table, &destructor, []() noexcept { return asked; }}};

    auto Read() const { return ReadRenderSettings(current, modes); }
    bool Frame(bool request, std::uint64_t at = 100, std::uint64_t thread = 11, float scale = kStandard) {
        return probe.Frame(current, request, at, thread, scale);
    }
};

void Lifecycle() {
    Fixture f;
    const auto original = f.first.renderer;
    const auto modes = f.first.modes;
    Check(!f.Frame(false) && !f.probe.Busy() && f.Read() == kBaseline, "an idle callback leaves defaults intact");
    Check(f.Frame(true) && f.probe.Busy() && f.Read() == kOverride, "the fixture writes the exact supervised render profile");
    Check(f.first.modes[2] == modes[2] && f.first.modes[3] == modes[3] && f.first.renderer[0x9C8] == original[0x9C8],
          "neighboring bytes and dynamic resolution are untouched");
    Check(f.Frame(true, 599) && !f.Frame(true, 1099) && f.probe.Restoration() == RenderLeaseState::Restored &&
          !f.probe.Busy() && f.first.renderer == original && f.first.modes == modes,
          "half a second without a frame returns every byte to baseline");
    Check(!f.Frame(true, 1105) && f.Read() == kBaseline, "holding true cannot rearm");
    Check(!f.Frame(false, 1106) && f.Frame(true, 1107) && !f.Frame(false, 1108) && f.Read() == kBaseline,
          "an explicit new edge acquires again and a false request restores within the callback");

    Check(f.Frame(true, 2000), "start a continuous run");
    std::uint64_t at = 2000;
    while ((at += 400) < 3'600'000) Check(f.Frame(true, at), "each frame renews the run, for hours");
    Check(!f.Frame(true, at + 100) && f.first.renderer == original && f.first.modes == modes,
          "and half a second without one still ends it");
}

void NativeProfile() {
    Fixture pico;
    pico.first.Put(0x90, std::int32_t{5});
    Check(!pico.Frame(true), "scaled PICO without the per-eye upscaler stays untouched");
    pico.Frame(false);
    pico.first.Put(0x5D4, 1.0f);
    const auto before = pico.first.renderer;
    Check(pico.Frame(true, 110) && pico.Read() == kOverride, "turn off native PICO for the stereo burst");
    Check(!pico.Frame(false, 120) && pico.first.renderer == before &&
          pico.probe.Restoration() == RenderLeaseState::Restored, "restore PICO with the exact original profile");
    for (const std::int32_t aa : {0, 1}) {
        Fixture f;
        f.first.Put(0x90, aa);
        f.first.Put(0x5D4, 1.0f);
        const auto original = f.first.renderer;
        Check(f.Frame(true) && f.Read() == RenderSettings{aa, false, 1.0f, {0, 1}} && f.first.renderer == original,
              "the native full-scale profile changes the secondary mode only");
        Check(!f.Frame(false, 105) && f.Read() == RenderSettings{aa, false, 1.0f, {0, 3}} && f.first.renderer == original &&
              f.probe.Restoration() == RenderLeaseState::Restored, "restore the native secondary mode without changing AA or scale");
        Check(f.Frame(true, 110), "another explicit request starts from the restored native profile");
        f.first.Put(0x90, std::int32_t{1 - aa});
        Check(!f.Frame(true, 115) && f.Read() == RenderSettings{1 - aa, false, 1.0f, {0, 3}} &&
              f.probe.Restoration() == RenderLeaseState::OwnershipLost, "preserve a native AA change while releasing the secondary mode");
    }
}

void SmallerWithDlss() {
    Fixture f;
    Fixture::asked = true;
    {
        Fixture pico;
        pico.first.Put(0x90, std::int32_t{5});
        pico.first.Put(0x5D4, 0.666852653f);
        const auto before = pico.first.renderer;
        const auto modes = pico.first.modes;
        Check(!pico.Frame(true, 80, 11, .8f) && pico.first.renderer == before,
              "the requested 80 percent would overrun the game's PICO Quality buffers");
        pico.Frame(false, 90);
        Check(pico.Frame(true) && pico.Read() == kWithDlss, "PICO Quality hands the pair to the per-eye upscaler");
        Check(pico.Frame(true, 105, 11, .8f) && pico.Read() == kWithDlss, "a later resize cannot overrun PICO either");
        Check(!pico.Frame(false, 110) && pico.first.renderer == before && pico.first.modes == modes &&
              pico.probe.Restoration() == RenderLeaseState::Restored, "restore the exact PICO scale and mode on leaving stereo");
        pico.first.renderer[0x9C8] = std::byte{1};
        Check(!pico.Frame(true, 120), "dynamic resolution remains ineligible even with the per-eye upscaler");
    }
    const auto original = f.first.renderer;
    Check(f.Frame(true) && f.Read() == kWithDlss, "a pair for DLSS is drawn smaller");
    Fixture::asked = false;
    Check(f.Frame(true, 105) && f.Read() == kWithDlss, "until its run ends, whatever is asked meanwhile");
    Fixture::asked = true;
    Check(!f.Frame(false, 110) && f.first.renderer == original && f.probe.Restoration() == RenderLeaseState::Restored,
          "the game's own upscaling comes back exactly");
    for (const std::int32_t aa : {0, 1, 5}) {
        Fixture native;
        native.first.Put(0x90, aa);
        native.first.Put(0x5D4, 1.0f);
        const auto before = native.first.renderer;
        Check(native.Frame(true) && native.Read() == kWithDlss, "so does a game at full size");
        Check(!native.Frame(false, 110) && native.first.renderer == before &&
              native.probe.Restoration() == RenderLeaseState::Restored, "which then returns to its own antialiasing");
    }
    Fixture::asked = false;
    Fixture plain;
    Check(plain.Frame(true) && plain.Read() == kOverride, "a mod that does not ask gets its pair at full size");
    Check(decima::DrawnLength(3440, kStandard) == 2064 && decima::DrawnLength(1440, kStandard) == 864 &&
          decima::DrawnLength(1440, 0.6f) == 872 && decima::DrawnLength(1440, 1.f) == 1440 && decima::DrawnLength(1720, 0.5f) == 864,
          "each side goes up to a multiple of eight, as in the game");
}

// The player chooses the size, and the request that starts a pair carries it.
void ChosenScale() {
    Fixture::asked = true;
    for (const float wanted : {0.5f, 0.77f, 0.8f, 1.0f}) {
        Fixture f;
        const float scale = SnapEyeScale(wanted, 3440, 1440);
        const auto original = f.first.renderer;
        Check(f.Frame(true, 100, 11, scale) && f.Read() == RenderSettings{8, false, scale, {0, 1}},
              "the host draws the pair at the size that was asked");
        for (const float next : {SnapEyeScale(0.9f, 3440, 1440), 1.0f, scale})
            Check(f.Frame(true, 105, 11, next) && f.Read() == RenderSettings{8, false, next, {0, 1}}, "another size holds from the next frame on");
        Check(f.Frame(true, 107, 11, 0.2f) && f.Read() == RenderSettings{8, false, scale, {0, 1}}, "one that DLSS cannot take changes nothing");
        Check(!f.Frame(false, 110, 11, kStandard) && f.first.renderer == original &&
              f.probe.Restoration() == RenderLeaseState::Restored, "the game's own upscaling comes back whatever the size was");
    }
    Fixture same;  // a game at the scale of the pair: the scale is not written
    same.first.Put(0x5D4, 0.5f);
    Check(same.Frame(true, 100, 11, 0.5f) && same.Read() == RenderSettings{8, false, 0.5f, {0, 1}}, "half is the game's own size");
    Check(!same.Frame(false, 105, 11, 0.5f) && same.Read() == kBaseline, "and it is left as it was");
    for (const float refused : {0.49f, 1.01f, std::numeric_limits<float>::quiet_NaN(), 0.f}) {
        Fixture f;
        Check(!f.Frame(true, 100, 11, refused) && f.Read() == kBaseline && !f.Frame(false), "a size DLSS cannot take is not drawn");
    }
    Fixture::asked = false;
    Fixture plain;
    Check(plain.Frame(true, 100, 11, 0.2f) && plain.Read() == kOverride, "a pair without DLSS has no use for the size");
}

void ConcurrencyAndIdentity() {
    Fixture f;
    Check(f.Frame(true), "fixture entered an active lease");
    f.first.Put(0x90, std::int32_t{7});
    Check(!f.Frame(true, 110) && f.probe.Restoration() == RenderLeaseState::OwnershipLost &&
          f.Read() == RenderSettings{7, false, 0.5f, {0, 3}}, "preserve a superseding AA writer and restore the other fields");

    Fixture laid_out;
    Check(laid_out.Frame(true), "fixture entered an active lease");
    laid_out.first.modes[1] = 3;
    Check(laid_out.Frame(true, 110) && laid_out.Read() == kOverride && !laid_out.Frame(false, 120) && laid_out.Read() == kBaseline,
          "views that the game lays out again cost the pair no frame");

    Fixture mismatched_thread;
    Check(mismatched_thread.Frame(true), "fixture entered an active lease on one thread");
    Check(!mismatched_thread.Frame(false, 105, 12) && !mismatched_thread.probe.Busy() &&
          mismatched_thread.probe.Restoration() == RenderLeaseState::TargetLost && mismatched_thread.Read() == kOverride,
          "an unexpected callback thread performs no cleanup writes and reports uncertainty");
    Check(!mismatched_thread.Frame(false, 106) && mismatched_thread.Read() == kOverride,
          "returning to the old thread does not reestablish identity");

    Fixture modes_replaced;
    Check(modes_replaced.Frame(true), "fixture acquired the original mode table");
    modes_replaced.modes = modes_replaced.second.modes.data();
    Check(!modes_replaced.Frame(false, 110) && modes_replaced.probe.Restoration() == RenderLeaseState::TargetLost &&
          modes_replaced.Read() == RenderSettings{0, false, 1.f, {0, 3}} && modes_replaced.first.modes[1] == 1,
          "a replacement mode table is not written and the former table is not followed");

    Fixture renderer_replaced;
    Check(renderer_replaced.Frame(true), "fixture acquired the original renderer");
    renderer_replaced.current = renderer_replaced.second.renderer.data();
    renderer_replaced.modes = renderer_replaced.second.modes.data();
    Check(!renderer_replaced.Frame(true, 110) && renderer_replaced.probe.Restoration() == RenderLeaseState::TargetLost &&
          renderer_replaced.Read() == kBaseline, "the replacement cannot inherit the lease");

    Fixture context_replaced;
    Check(context_replaced.Frame(true), "fixture acquired the ready render context");
    context_replaced.first.Put(0xA8, static_cast<const void*>(context_replaced.first.renderer.data()));
    Check(!context_replaced.Frame(false, 110) && context_replaced.probe.Restoration() == RenderLeaseState::TargetLost &&
          context_replaced.Read() == kOverride, "the same renderer pointer with a new context cannot be restored");
}

void ProtectedModeTable() {
    Fixture f;
    constexpr std::size_t page_size = 4096;
    auto* page = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, page_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    Check(page != nullptr, "allocate a fixture data page");
    page[0] = 0;
    page[1] = 3;
    f.modes = page;
    const auto protect = [page](DWORD permissions) {
        DWORD previous = 0;
        Check(VirtualProtect(page, page_size, permissions, &previous) != 0, "change the fixture page permissions");
    };

    protect(PAGE_READONLY);
    Check(!f.Frame(true) && !f.probe.Busy() && f.probe.Restoration() == RenderLeaseState::Restored &&
          f.Read() == kBaseline, "a refused mode write rolls back the already acquired renderer fields");
    protect(PAGE_READWRITE);
    Check(!f.Frame(false) && f.Frame(true, 110) && f.Read() == kOverride, "acquire from a writable private mode table");
    protect(PAGE_READONLY);
    Check(!f.Frame(false, 120) && f.probe.Busy() && f.probe.Restoration() == RenderLeaseState::RestorePending &&
          f.Read() == RenderSettings{8, false, 0.5f, {0, 1}}, "preserve pending mode cleanup while restoring writable fields");
    protect(PAGE_READWRITE);
    Check(!f.Frame(false, 130) && !f.probe.Busy() && f.probe.Restoration() == RenderLeaseState::Restored &&
          f.Read() == kBaseline, "retry pending cleanup through the native compare and readback");
    Check(VirtualFree(page, 0, MEM_RELEASE) != 0, "release the fixture data page");
}

void Refuse() {
    Fixture f;
    Check(!f.probe.Frame(f.second.renderer.data(), true, 100, 11, kStandard) && f.Read() == kBaseline,
          "RCX must match the renderer slot");
    Check(!f.Frame(false), "release the failed request");
    f.count = 1;
    Check(!f.Frame(true) && f.Read() == kBaseline, "mode table must have two entries");
    f.count = 2;
    Check(!f.Frame(false), "release the failed preflight");
    f.first.Put(0, static_cast<const void*>(f.second.renderer.data()));
    Check(!f.Frame(true) && f.Read() == kBaseline, "the renderer vtable must match");
    f.first.Put(0, static_cast<const void*>(f.table));
    f.first.Put(0xA8, static_cast<const void*>(nullptr));
    Check(!f.Frame(false) && !f.Frame(true) && f.Read() == kBaseline, "refuse an unready renderer");
    Check(!StereoFrame(f.first.renderer.data(), true, kStandard) && !RendererBusy(), "a stand-in process cannot use the native entry point");
}

}  // namespace

int main() {
    Lifecycle();
    NativeProfile();
    SmallerWithDlss();
    ChosenScale();
    ConcurrencyAndIdentity();
    ProtectedModeTable();
    Refuse();
}
