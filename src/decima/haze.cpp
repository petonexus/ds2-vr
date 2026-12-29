#include "decima/haze.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <utility>

#include "decima/cull_history.h"
#include "decima/memory.h"

namespace decima::haze {
namespace {

constexpr std::size_t kStamp = 0x74;           // of the state: the frame its history is of
constexpr std::size_t kViewIndex = 0x89C;      // of a view's context: 0 for the first eye, 1 for the second
constexpr std::size_t kDevice = 0x623FBC8;     // of the executable: the render device
constexpr std::size_t kFrameCount = 0x84A868;  // of the device: the frame the blend compares with
constexpr std::size_t kContextFrame = 0, kWeatherDelta = 0x14, kWeatherParameters = 0x8D8;
constexpr std::size_t kWeatherPhase = 0xA0;    // four adjacent vectors of animation phase in the fog state
static_assert(sizeof(WeatherView) == cull::kContextStride);

bool Write(void* to, std::size_t offset, const void* from, std::size_t size) noexcept {
    __try {
        if (!to) return false;
        std::memcpy(static_cast<std::byte*>(to) + offset, from, size);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

}  // namespace

std::optional<WeatherStep> WeatherStepOf(const void* renderer, const void* context, const void* state,
                                         const std::uint32_t* frame) noexcept {
    using namespace cull;
    const auto root = reinterpret_cast<std::uintptr_t>(renderer), view = reinterpret_cast<std::uintptr_t>(context);
    if (!root || !frame || !state || view <= root || view - root < kContextsInRenderer) return {};
    const auto offset = view - root - kContextsInRenderer;
    const auto eye = offset / kViewStride, local = offset % kViewStride;
    if (eye > 1 || local % kContextStride || local / kContextStride >= kContextsOfAView) return {};
    WeatherStep step{renderer, context, state, nullptr, 0, 0, local / kContextStride, -1, 0};
    if (!ReadMemory(reinterpret_cast<std::uintptr_t>(frame), step.frame) ||
        !ReadMemory(view + kContextFrame, step.context_frame) || !ReadMemory(view + kViewIndex, step.eye) ||
        !ReadMemory(view + kWeatherDelta, step.delta) || !ReadMemory(view + kWeatherParameters, step.weather) ||
        step.eye != static_cast<std::int32_t>(eye) || !step.weather || !std::isfinite(step.delta) || !(step.delta > 0)) return {};
    return step;
}

std::optional<WeatherPhase> WeatherPhaseOf(const void* state) noexcept {
    WeatherPhase phase;
    if (!state || !ReadMemory(reinterpret_cast<std::uintptr_t>(state) + kWeatherPhase, phase) ||
        !std::ranges::all_of(phase, [](float value) { return std::isfinite(value); })) return {};
    return phase;
}

bool SameWeatherFrame(const WeatherStep& first, const WeatherStep& second) noexcept {
    return first.eye == 0 && second.eye == 1 && first.renderer == second.renderer && first.state == second.state &&
           first.weather == second.weather && first.frame == second.frame && first.context_frame == second.context_frame &&
           first.slot == second.slot && first.delta == second.delta;
}

bool CopyWithoutWeatherAdvance(const WeatherStep& step, WeatherView& copy) noexcept {
    if (step.eye != 1 || !ReadMemory(reinterpret_cast<std::uintptr_t>(step.context), copy.bytes)) return false;
    const auto same = [&](std::size_t offset, const auto& field) {
        return std::memcmp(copy.bytes.data() + offset, &field, sizeof field) == 0;
    };
    if (!same(kContextFrame, step.context_frame) || !same(kViewIndex, step.eye) || !same(kWeatherParameters, step.weather) ||
        !same(kWeatherDelta, step.delta)) return false;
    constexpr float zero = 0;
    std::memcpy(copy.bytes.data() + kWeatherDelta, &zero, sizeof zero);
    return true;
}

void WeatherPair::Advanced(const WeatherStep& step, WeatherPhase before, WeatherPhase after, unsigned epoch) noexcept {
    first_.reset();
    if (step.eye == 0 && before != after && std::ranges::all_of(after, [](float x) { return x >= 0 && x < 1; }))
        first_ = First{step, after, epoch};
}

bool WeatherPair::Share(const WeatherStep& step, const WeatherPhase& before, unsigned epoch,
                        const std::uint32_t* frame, WeatherView& copy) noexcept {
    const auto first = std::exchange(first_, std::nullopt);
    std::uint32_t now = 0;
    return first && first->epoch == epoch && SameWeatherFrame(first->step, step) && first->phase == before &&
           CopyWithoutWeatherAdvance(step, copy) && WeatherPhaseOf(step.state) == before &&
           ReadMemory(reinterpret_cast<std::uintptr_t>(frame), now) && now == step.frame;
}

std::optional<std::uint32_t> StaleStamp(std::uint32_t stamp, std::uint32_t frame) noexcept {
    if (stamp != frame - 1) return std::nullopt;
    return frame - 2;
}

const std::uint32_t* FrameCounter(const void* game) noexcept {
    std::uintptr_t device = 0;
    if (!game || !ReadMemory(reinterpret_cast<std::uintptr_t>(game) + kDevice, device) || !device) return nullptr;
    return reinterpret_cast<const std::uint32_t*>(device + kFrameCount);
}

bool ForgetOtherEye(void* state, const void* context, const std::uint32_t* frame) noexcept {
    std::int32_t index = -1;
    std::uint32_t now = 0, stamp = 0;
    if (!state || !context || !frame || !ReadMemory(reinterpret_cast<std::uintptr_t>(context) + kViewIndex, index) || index != 0 ||
        !ReadMemory(reinterpret_cast<std::uintptr_t>(frame), now) ||
        !ReadMemory(reinterpret_cast<std::uintptr_t>(state) + kStamp, stamp)) return false;
    const auto stale = StaleStamp(stamp, now);
    return stale && Write(state, kStamp, &*stale, sizeof *stale);
}

}  // namespace decima::haze
