#include "decima/display_size.h"

#include <windows.h>

#include <cstring>

namespace decima {
namespace {

constexpr std::int32_t kLargest = 16384, kSmallest = 256;

// Each of these is a few lines of reading or writing that may fault, and nothing else: a fault needs no destructors.
bool ReadBytes(const void* from, void* to, std::size_t size) noexcept {
    __try {
        std::memcpy(to, from, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WriteBytes(void* to, const void* from, std::size_t size) noexcept {
    __try {
        std::memcpy(to, from, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The four ints of a monitor's rectangle, by the settings' monitor number.
std::int32_t* RectOf(void* const* monitors, std::uint32_t index) noexcept {
    __try {
        void* service = monitors ? *monitors : nullptr;
        if (!service) return nullptr;
        void* const* table = *static_cast<void* const* const*>(service);
        using Get = void* const*(void*, std::uint32_t);
        auto* record = reinterpret_cast<Get*>(table[kMonitorSlot])(service, index);
        return record && *record ? reinterpret_cast<std::int32_t*>(static_cast<char*>(*record) + kMonitorRectAt) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool Put(std::int32_t* rect, char* settings, const std::int32_t* rect_values, const std::int32_t* sizes, std::uint8_t square) noexcept {
    return WriteBytes(rect, rect_values, 4 * sizeof(std::int32_t)) && WriteBytes(settings + kWindowAt, sizes, 2 * sizeof(std::int32_t)) &&
           WriteBytes(settings + kFullscreenSizeAt, sizes + 2, 2 * sizeof(std::int32_t)) &&
           WriteBytes(settings + kSquarePixelsAt, &square, sizeof square);
}

}  // namespace

void* const* GlobalOf(const void* load) noexcept {
    if (!load) return nullptr;
    const auto* bytes = static_cast<const std::byte*>(load);
    std::int32_t displacement;
    std::memcpy(&displacement, bytes + 3, sizeof displacement);  // mov reg, [rip + displacement]: 7 bytes
    return reinterpret_cast<void* const*>(bytes + 7 + displacement);
}

bool PlausibleSize(Size size) noexcept {
    return size.width >= kSmallest && size.width <= kLargest && size.height >= kSmallest && size.height <= kLargest &&
           size.width % 16 == 0 && size.height % 16 == 0;
}

SizeAsked::SizeAsked(void* const* monitors, char* settings, Size size) noexcept {
    std::uint32_t monitor;
    std::int32_t window[4];  // WindowWidth, WindowHeight, FullscreenWidth, FullscreenHeight, at 0x10, 0x14, 0x2C, 0x30
    if (!settings || !PlausibleSize(size) || !ReadBytes(settings + kMonitorAt, &monitor, sizeof monitor) ||
        !ReadBytes(settings + kWindowAt, window, 2 * sizeof(std::int32_t)) ||
        !ReadBytes(settings + kFullscreenSizeAt, window + 2, 2 * sizeof(std::int32_t)) ||
        !ReadBytes(settings + kSquarePixelsAt, &saved_square_, sizeof saved_square_)) {
        return;
    }
    std::int32_t* rect = RectOf(monitors, monitor);
    std::int32_t at[4];
    if (!rect || !ReadBytes(rect, at, sizeof at) || at[2] <= at[0] || at[3] <= at[1]) return;
    std::memcpy(saved_rect_, at, sizeof at);
    std::memcpy(saved_sizes_, window, sizeof window);
    const std::int32_t asked_rect[4]{at[0], at[1], at[0] + size.width, at[1] + size.height};
    const std::int32_t asked_sizes[4]{size.width, size.height, size.width, size.height};
    settings_ = settings;
    rect_ = rect;
    changed_ = true;
    if (!Put(rect, settings, asked_rect, asked_sizes, 0)) {
        Put(rect, settings, saved_rect_, saved_sizes_, saved_square_);  // whatever was written goes back
        changed_ = false;
    }
}

SizeAsked::~SizeAsked() {
    if (changed_) Put(rect_, settings_, saved_rect_, saved_sizes_, saved_square_);
}

bool AskForApply(void* app) noexcept {
    const std::uint8_t yes = 1;
    return app && WriteBytes(static_cast<char*>(app) + kPendingChangeAt, &yes, sizeof yes);
}

bool ApplyPending(const void* app) noexcept {
    std::uint8_t flag = 0;
    return app && ReadBytes(static_cast<const char*>(app) + kPendingChangeAt, &flag, sizeof flag) && flag != 0;
}

bool ApplyIdle(const void* app) noexcept {
    std::uint8_t flag = 1;
    return app && ReadBytes(static_cast<const char*>(app) + kPendingChangeAt, &flag, sizeof flag) && flag == 0;
}

std::optional<Sizes> ReadSizes(const void* swapchain) noexcept {
    std::int32_t game[2], native[2];
    const auto* bytes = static_cast<const char*>(swapchain);
    if (!swapchain || !ReadBytes(bytes + kGameSizeAt, game, sizeof game) || !ReadBytes(bytes + kSwapChainSizeAt, native, sizeof native)) return {};
    return Sizes{{game[0], game[1]}, {native[0], native[1]}};
}

}  // namespace decima
