#include "decima/render_stereo_detail.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <bit>

#include "decima/dlss.h"
#include "decima/render_settings_layout.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr Address kSourceCall = 0x6ADD6D, kSourceReturn = 0x6ADD79;
constexpr Address kRenderSystemTable = 0x3440098, kRenderSystemDestructor = 0x25CEF10;
constexpr std::size_t kResources = 0x20, kRenderContext = 0xA8;
constexpr std::uint64_t kLeaseMs = 24 * 3600 * 1000, kFrameGapMs = 500;  // the gap is what ends a forgotten pair

bool ReadMemory(Address address, auto& value) noexcept {
    SIZE_T read = 0;
    return address && sizeof value <= UINTPTR_MAX - address &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), &value, sizeof value, &read) &&
           read == sizeof value;
}

bool ReadPointer(const void* slot, auto& value) noexcept { return ReadMemory(reinterpret_cast<Address>(slot), value); }

bool WritableData(Address address, std::size_t size) noexcept {
    MEMORY_BASIC_INFORMATION region{};
    if (!address || address % size || !VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof region) ||
        region.State != MEM_COMMIT || region.Type != MEM_PRIVATE || region.Protect != PAGE_READWRITE) return false;
    const auto offset = address - reinterpret_cast<Address>(region.BaseAddress);
    return size <= region.RegionSize && offset <= region.RegionSize - size;
}

struct Cell {
    Address address;
    std::uint32_t expected, replacement;
    std::size_t width;
};

std::optional<Cell> SelectCell(const RenderSettingsSnapshot& before, RenderSetting field,
                               const RenderSettings& next) noexcept {
    auto expected = before.settings;
    const auto renderer = reinterpret_cast<Address>(before.target.renderer);
    switch (field) {
    case RenderSetting::Antialiasing: {
        const auto known = [](std::int32_t mode) { return mode == 0 || mode == 1 || mode == 5 || mode == 8; };
        const auto old = expected.antialiasing;
        const auto aa = next.antialiasing;
        if (old == aa || !known(old) || !known(aa)) return {};
        expected.antialiasing = aa;
        if (expected != next) return {};
        return Cell{renderer + detail::kAntialiasing, static_cast<std::uint32_t>(old),
                    static_cast<std::uint32_t>(next.antialiasing), 4};
    }
    case RenderSetting::Scale: {
        const auto known = [](float scale) { return scale >= 0.5f && scale <= 1.f; };
        const auto old = expected.scale;
        if (old == next.scale || !known(old) || !known(next.scale)) return {};
        expected.scale = next.scale;
        if (expected != next) return {};
        return Cell{renderer + detail::kScale, std::bit_cast<std::uint32_t>(old), std::bit_cast<std::uint32_t>(next.scale), 4};
    }
    case RenderSetting::SecondViewMode: {
        const auto old = expected.modes[1];
        if (old != 1 && old != 3) return {};
        expected.modes[1] = old == 1 ? 3 : 1;
        if (expected != next) return {};
        return Cell{reinterpret_cast<Address>(before.target.modes) + 1, old, next.modes[1], 1};
    }
    }
    return {};
}

// A native allocator can retire a page after VirtualQuery. Keep the fault boundary around the single interlocked
// instruction. A fault on that instruction completes no store. A successful CAS is journaled even if readback fails.
bool CompareStore(Cell cell, bool& wrote) noexcept {
    __try {
        if (cell.width == 1) {
            wrote = _InterlockedCompareExchange8(reinterpret_cast<volatile char*>(cell.address),
                        static_cast<char>(cell.replacement), static_cast<char>(cell.expected)) == static_cast<char>(cell.expected);
        } else {
            wrote = _InterlockedCompareExchange(reinterpret_cast<volatile long*>(cell.address),
                        std::bit_cast<long>(cell.replacement), std::bit_cast<long>(cell.expected)) == std::bit_cast<long>(cell.expected);
        }
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

Address GameBase() noexcept { return reinterpret_cast<Address>(GetModuleHandleW(nullptr)); }

bool InsideSourceSetConsumer(Address base) noexcept {
    constexpr std::array<std::uint8_t, 12> expected{0x48, 0x8B, 0x0D, 0x4C, 0x89, 0x88, 0x06, 0xE8, 0xD7, 0x53, 0xF2, 0x01};
    std::array<std::uint8_t, expected.size()> actual{};
    if (!base || !ReadMemory(base + kSourceCall, actual) || actual != expected) return false;
    void* stack[24]{};
    const auto count = CaptureStackBackTrace(0, static_cast<DWORD>(std::size(stack)), stack, nullptr);
    return std::find(stack, stack + count, reinterpret_cast<void*>(base + kSourceReturn)) != stack + count;
}

std::uint64_t ThreadToken() noexcept {
    static std::atomic<std::uint64_t> next = 0;
    thread_local const auto token = ++next;
    return token;
}

detail::StereoRenderer& Renderer() {
    const auto base = GameBase();
    static detail::StereoRenderer controller({reinterpret_cast<const void* const*>(base + detail::kRendererSlot),
        reinterpret_cast<const void* const*>(base + detail::kModesSlot),
        reinterpret_cast<const std::uint32_t*>(base + detail::kModeCount),
        reinterpret_cast<const void*>(base + kRenderSystemTable), reinterpret_cast<const void*>(base + kRenderSystemDestructor),
        []() noexcept { return dlss::Asked(reinterpret_cast<const void*>(GameBase())); }});
    return controller;
}

}  // namespace

namespace detail {

StereoRenderer::StereoRenderer(RendererSites sites) : sites_(sites), lease_({this, &Read, &Exchange}) {}

std::optional<StereoRenderer::Identity> StereoRenderer::Identify(const void* renderer) const noexcept {
    const auto address = reinterpret_cast<Address>(renderer);
    const void *current = nullptr, *modes = nullptr, *table = nullptr, *destructor = nullptr;
    std::uint32_t count = 0;
    if (!address || address > UINTPTR_MAX - kDynamicResolution || !sites_.vtable || !sites_.destructor ||
        !ReadPointer(sites_.renderer, current) || current != renderer || !ReadPointer(sites_.modes, modes) || !modes ||
        !ReadPointer(sites_.count, count) || count != 2 || !ReadMemory(address, table) || table != sites_.vtable ||
        !ReadPointer(table, destructor) || destructor != sites_.destructor) return {};
    Identity result{renderer, modes, nullptr, nullptr};
    if (!ReadMemory(address + kResources, result.resources) || !result.resources ||
        !ReadMemory(address + kRenderContext, result.context) || !result.context ||
        !ReadPointer(sites_.renderer, current) || current != renderer || !ReadPointer(sites_.modes, modes) || modes != result.modes) return {};
    return result;
}

bool StereoRenderer::SameTarget() noexcept {
    if (!identity_ || target_invalidated_) return false;
    if (Identify(identity_->renderer) != identity_) target_invalidated_ = true;
    return !target_invalidated_;
}

std::optional<RenderSettingsSnapshot> StereoRenderer::Read(void* context) noexcept {
    auto& self = *static_cast<StereoRenderer*>(context);
    if (!self.SameTarget()) return {};
    const auto id = *self.identity_;
    const auto settings = ReadRenderSettings(id.renderer, id.modes);
    if (!settings || !self.SameTarget()) return {};
    return RenderSettingsSnapshot{{id.renderer, id.modes, self.lifetime_}, *settings};
}

RenderExchange StereoRenderer::Exchange(void* context, const RenderSettingsSnapshot& expected, RenderSetting field,
                                        const RenderSettings& next) noexcept {
    auto& self = *static_cast<StereoRenderer*>(context);
    const auto actual = Read(context);
    if (!actual) return {false, self.target_invalidated_ ? RenderExchangeState::TargetChanged : RenderExchangeState::Unavailable};
    if (actual->target != expected.target) return {false, RenderExchangeState::TargetChanged};
    if (*actual != expected) return {false, RenderExchangeState::Changed};
    const auto cell = SelectCell(expected, field, next);
    if (!cell) return {false, RenderExchangeState::Unavailable};
    if (!self.SameTarget()) return {false, RenderExchangeState::TargetChanged};
    if (!WritableData(cell->address, cell->width)) return {false, RenderExchangeState::Unavailable};
    bool wrote = false;
    if (!CompareStore(*cell, wrote)) return {false, RenderExchangeState::Unavailable};
    const auto after = Read(context);
    if (self.target_invalidated_ || (after && after->target != expected.target)) return {wrote, RenderExchangeState::TargetChanged};
    if (!after) return {wrote, RenderExchangeState::Unavailable};
    return {wrote, wrote && after->settings == next ? RenderExchangeState::Verified : RenderExchangeState::Changed};
}

void StereoRenderer::Publish() {
    const auto state = lease_.State();
    status_ = state;
    if (state != RenderLeaseState::Active && state != RenderLeaseState::RestorePending) {
        identity_.reset();
        owner_ = 0;
    }
}

bool StereoRenderer::Frame(const void* renderer, bool request, std::uint64_t now, std::uint64_t thread, float scale) {
    const auto owner = owner_.load();
    if (owner && owner != thread) target_invalidated_ = true;
    const std::unique_lock lock(frame_, std::try_to_lock);
    if (!lock || !thread) return false;
    const bool fresh = request && !request_seen_;
    request_seen_ = request;

    if (owner_) {
        if (owner_ != thread || !identity_ || renderer != identity_->renderer || target_invalidated_) lease_.AbandonTarget();
        else if (request && now >= last_ && now - last_ < kFrameGapMs) {
            if (lease_.Tick(now, true) == RenderLeaseState::Active) lease_.Rescale(scale);
        }
        else lease_.Release();
    } else if (fresh && status_ != RenderLeaseState::TargetLost && now <= UINT64_MAX - kLeaseMs) {
        identity_ = Identify(renderer);
        if (!identity_) return false;
        target_invalidated_ = false;
        ++lifetime_;
        owner_ = thread;
        if (const auto approved = Read(this)) lease_.Begin(*approved, now, now + kLeaseMs, true, sites_.dlss && sites_.dlss(), scale);
    }
    last_ = now;
    if (owner_ && target_invalidated_) lease_.AbandonTarget();
    Publish();
    return request && !target_invalidated_ && status_ == RenderLeaseState::Active;
}

bool StereoRenderer::Busy() const noexcept { return owner_ != 0; }
bool StereoRenderer::NeedsFrame() const noexcept { return Busy() || request_seen_; }
RenderLeaseState StereoRenderer::Restoration() const noexcept { return status_; }

}  // namespace detail

bool StereoFrame(void* renderer, bool request_pair, float eye_scale) {
    const auto error = GetLastError();
    auto& controller = Renderer();
    bool accepted = false;
    if ((request_pair || controller.NeedsFrame()) && InsideSourceSetConsumer(GameBase())) {
        const auto now = GetTickCount64();
        const auto thread = ThreadToken();
        if (controller.Frame(renderer, request_pair, now, thread, eye_scale)) {
            // A delayed callback rechecks the original deadline before handing a pair to the renderer.
            const auto finished = GetTickCount64();
            accepted = finished == now || controller.Frame(renderer, request_pair, finished, thread, eye_scale);
        }
    }
    SetLastError(error);
    return accepted;
}

bool RendererBusy() noexcept { return Renderer().Busy(); }
RenderLeaseState RendererRestoration() noexcept { return Renderer().Restoration(); }

}  // namespace decima
