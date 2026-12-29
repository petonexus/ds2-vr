#include "decima/run_rate.h"

#include <windows.h>

#include <algorithm>
#include <utility>
#include <cmath>

#include "decima/memory.h"

namespace decima {
namespace {

volatile float& At(void* parameters, std::size_t offset) {
    return *reinterpret_cast<volatile float*>(reinterpret_cast<std::uintptr_t>(parameters) + offset);
}

constexpr float kFastest = 3;  // no rate of the game comes near it

// As 0xE04BD0 makes the speed for the mover out of the pace he has: from the slowest he goes, a part of the way up. The part is that
// of the stick, and at most what the state allows: a tenth with the breath held.
struct Stride {
    float slowest, least, part;
    explicit Stride(void* parameters)
        : slowest(At(parameters, 0x578)), least(At(parameters, 0x574)), part(std::min(+At(parameters, 0x470), +At(parameters, 0x38C))) {}
    float Speed(float rate) const { return slowest + (std::max(6 * rate, least) - slowest) * part; }
};

bool Owns(const void* player, const void* parameters) {
    std::uintptr_t own = 0;
    return parameters && player && ReadMemory(reinterpret_cast<std::uintptr_t>(player) + 0x56C8, own) && own == reinterpret_cast<std::uintptr_t>(parameters);
}

}  // namespace

bool OrdinaryStick(const StickWish& input, StickWish& output) noexcept {
    // 0xFB5609: the game's first brake is on the vector before the stick dead zone, independent of the pace slots.
    const float length = std::sqrt(input[0] * input[0] + input[1] * input[1] + input[2] * input[2]);
    if (!(length > .2f && length <= 1.001f)) return false;
    for (int i = 0; i < 3; ++i)
        if (!(std::abs(output[i] - input[i] * (.2f / length)) < .00001f)) return false;
    std::copy_n(input.begin(), 3, output.begin());
    return true;
}

bool CrouchedWish(const void* request, const void* player, StickWish& output) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(request);
    std::uintptr_t parameters{}, life{};
    unsigned char flags{};
    unsigned stance{}, block{};
    StickWish input{};
    if (!at || !player || !ReadMemory(at + 0x38, parameters) || !Owns(player, reinterpret_cast<const void*>(parameters)) ||
        !ReadMemory(at + 0x248, block) || block || !ReadMemory(parameters + 0x37C, stance) || stance != 1 ||
        !ReadMemory(at + 0x40, life) || !life || !ReadMemory(life + 0x198, flags) || (flags & 0x14) != 4 ||
        !ReadMemory(parameters + 0x12B0, input)) return false;
    return OrdinaryStick(input, output);
}

bool HasBreathLimitCall(const void* entry) noexcept {
    const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    constexpr std::array<std::uint8_t, 10> expected{0xBA, 6, 0, 0, 0, 0xE8, 0xCA, 0x3F, 0xD6, 0xFF};
    std::array<std::uint8_t, expected.size()> call{};
    return module && reinterpret_cast<std::uintptr_t>(entry) == module + 0xE42F70 &&
           ReadMemory(module + 0x10DEF86, call.data(), 5) && ReadMemory(module + 0x10DEFA1, call.data() + 5, 5) && call == expected;
}

bool IsBreathLimitCaller(std::uintptr_t module, std::span<void* const> stack) noexcept {
    if (!module) return false;
    for (const void* frame : stack) {
        const auto at = reinterpret_cast<std::uintptr_t>(frame);
        if (at >= module + 0x1000 && at < module + 0x2C15E33) return at == module + 0x10DEFA6;
    }
    return false;
}

float BreathLimit(void* parameters, const void* player, int slot, float part, std::uintptr_t module, std::span<void* const> stack) noexcept {
    // Slot 6 is the breath request when reached from the stop-breath state. Leave the game's minimum across slots, timers and easing alone.
    return slot == 6 && part == .1f && Owns(player, parameters) && IsBreathLimitCaller(module, stack) ? 1.f : part;
}

float BreathLimit(void* parameters, const void* player, int slot, float part) noexcept {
    if (slot != 6 || part != .1f || !player) return part;
    const auto module = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    void* stack[24]{};
    const auto depth = CaptureStackBackTrace(0, static_cast<DWORD>(std::size(stack)), stack, nullptr);
    return BreathLimit(parameters, player, slot, part, module, {stack, depth});
}

RunRate::Speeds RunRate::Read(void* parameters, const void* player) noexcept {
    if (!Owns(player, parameters)) return {};
    return {Stride(parameters).Speed(At(parameters, kNowRate)), At(parameters, 0x57C)};
}

void RunRate::Restore(void* parameters) noexcept {
    if (std::exchange(owner_, nullptr) != parameters || !parameters) return;
    for (std::size_t i = 0; i < kRates.size(); ++i)
        if (At(parameters, kRates[i]) == raised_[i]) At(parameters, kRates[i]) = own_[i];  // or the game has another one since
}

bool RunRate::Raise(void* parameters, const void* player, float factor) noexcept {
    constexpr std::size_t kLevel = 0x34C;
    constexpr int kRun = 3;
    const auto own = reinterpret_cast<std::uintptr_t>(parameters);
    int level = 0;
    if (!(factor > 1 && factor < kMost) || !Owns(player, parameters) || !ReadMemory(own + kLevel, level) || level != kRun) return false;
    for (std::size_t i = 0; i < kRates.size(); ++i) {
        own_[i] = At(parameters, kRates[i]);
        if (!(own_[i] > .05f && own_[i] < kFastest)) return false;
        raised_[i] = own_[i] * factor;
    }
    for (std::size_t i = 0; i < kRates.size(); ++i) At(parameters, kRates[i]) = raised_[i];
    owner_ = parameters;
    return true;
}

}  // namespace decima
