// How the game sizes its picture, and a way to ask it for another size. DS2 1.10.89.0. See the hook map rows named
// "NxSwapChainImpl size computation" and the notes of 2026-12-18 on the render size.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// Slot 41, called by the game's own tick before the swapchain receives its settings.
using ApplyGraphics = std::uint8_t(void* app);
inline constexpr Signature kApplyGraphics{
    "NxAppImpl apply queued graphics",
    "40 53 48 81 EC 60 01 00 00 48 8B 01 48 8B D9 FF 90 40 01 00 00 84 C0 75 09 48 81 C4 60 01 00 00 5B C3"};

// The swapchain's own thread calls this to size the picture each time display settings are applied, and once when the
// swapchain is made. `swapchain` is the game's NxSwapChainImpl and `settings` the display settings it applies. It writes two
// sizes into the swapchain: the one of the swapchain's buffers and the one the game draws at, with the tiles of both, and
// returns whether a size changed. In borderless fullscreen the first is the monitor's rectangle and the second is the fullscreen
// size of the settings, scaled to it; windowed, both are the window's size; exclusive, both are the fullscreen size.
using SizeComputation = std::uint8_t(void* swapchain, char* settings);
inline constexpr Signature kSizeComputation{
    "NxSwapChainImpl size computation",
    "40 55 53 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 E1 48 81 EC C8 00 00 00 33 DB"};
// Its first load of the game's monitor service, and the loads of the app and the swapchain in two other places: each is a
// `mov reg, [rip + displacement]` of seven bytes at the start of the match.
inline constexpr Signature kMonitorsLoad{
    "NxSwapChainImpl size computation, monitor service load",
    "48 8B 0D ?? ?? ?? ?? 48 8B F2 8B 52 04 45 32 E4 C5 F8 57 C0 C5 FA 11 45 FB 48 8B 01 89 5D DB 88 5D DF 48 89 5D E3"};
inline constexpr Signature kAppLoad{
    "NxSwapChainImpl apply, app load",
    "48 8B 0D ?? ?? ?? ?? 48 8B 01 FF 90 38 03 00 00 48 8B 0D ?? ?? ?? ?? 49 8D 96 74 01 00 00 4C 8B C6 48 8B 01 FF 50 20"};
inline constexpr Signature kSwapChainLoad{
    "NxSwapChain thread loop, swapchain load", "48 8B 3D ?? ?? ?? ?? 4C 8B 3D ?? ?? ?? ?? C4 E3 F9 16 D3 01 48 8B CB"};
// Where the game keeps what is read here. All of it is read and written with care: none of it is known to stay.
inline constexpr std::size_t kMonitorAt = 0x04;                                                     // of the settings
inline constexpr std::size_t kWindowAt = 0x10, kFullscreenSizeAt = 0x2C;                              // two int32 each
inline constexpr std::size_t kSquarePixelsAt = 0x22;                                                  // a byte: CorrectForNonSquarePixels
inline constexpr std::size_t kMonitorRectAt = 0x88;                                                   // of a monitor: l, t, r, b
inline constexpr std::size_t kMonitorSlot = 6;                                                        // of the service: record of an index
inline constexpr std::size_t kGameSizeAt = 0x11C, kSwapChainSizeAt = 0x17C;                           // of the swapchain
inline constexpr std::size_t kPendingChangeAt = 0xA5A;                                                // of the app: a byte

struct Size {
    std::int32_t width = 0, height = 0;
    friend bool operator==(Size, Size) = default;
};

// The global of the game that a seven-byte `mov reg, [rip + displacement]` at `load` reads. Null without a load.
void* const* GlobalOf(const void* load) noexcept;

// While it lives, the computation sees `size` wherever it takes its sizes from: the monitor's rectangle, the window's size
// and the fullscreen size. It also sees no correction for pixels that are not square, which would make the picture the shape of
// the monitor's own screen: the picture is the shape that was asked. Then everything is put back, so the game's settings and the monitor stay as they were and the
// settings are saved as they were. Nothing is changed when the settings or the monitor cannot be read, or a size is not whole
// and sane. Meant for the swapchain's own thread, around one call of the computation.
class SizeAsked {
public:
    SizeAsked(void* const* monitors, char* settings, Size size) noexcept;
    ~SizeAsked();
    SizeAsked(const SizeAsked&) = delete;
    SizeAsked& operator=(const SizeAsked&) = delete;
    bool changed() const noexcept { return changed_; }

private:
    char* settings_ = nullptr;
    std::int32_t* rect_ = nullptr;
    std::int32_t saved_rect_[4]{}, saved_sizes_[4]{};
    std::uint8_t saved_square_ = 0;
    bool changed_ = false;
};

// Whether a size is one the game can be asked to draw: whole blocks of sixteen, as the pair needs, and well inside what a
// texture can be.
bool PlausibleSize(Size size) noexcept;

// What the swapchain holds after the computation: the size it draws at, and the size of its buffers.
struct Sizes {
    Size game, swapchain;
};
std::optional<Sizes> ReadSizes(const void* swapchain) noexcept;

// Tells the game that the display settings it holds (at `+0x910` of its app) are to be applied. The game's own tick sees it, applies them
// with the swapchain's thread where it applies a change of resolution from its menu, and clears the byte. The settings are
// those it holds: the same ones, so only the size that the computation is asked for changes. False when the app cannot be written.
bool AskForApply(void* app) noexcept;
// Whether the byte is still set, which is while the game has not done it yet.
bool ApplyPending(const void* app) noexcept;
// True only when the flag is readable and clear.
bool ApplyIdle(const void* app) noexcept;

}  // namespace decima
