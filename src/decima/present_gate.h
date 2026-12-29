// Whether the game shows the frame it is drawing (DS2 1.10.89.0, read in the executable). A view that asks for a cut, such as
// one whose camera was just changed, keeps its frame off the screen: the consumer of the views turns the request into a count of
// frames to hide, and the end of the frame then draws everything and leaves out the present. A view that asks on every frame
// leaves the last picture up for as long as it does.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// The end of the game's frame: the byte that allows any present, the renderer, its count, the frame that count belongs to.
inline constexpr Signature kPresentDecision{
    "Present decision",
    "40 38 2D ?? ?? ?? ?? 4C 8B 05 ?? ?? ?? ?? 74 23 41 39 A8 0C 09 00 00 74 16 48 8B 05 ?? ?? ?? ?? 8B 88 68 A8 84 00 41 39 88 "
    "08 09 00 00 74 04 B2 01"};
// The loop that asks every enabled view for a cut. Only its place is used: it names the list of views and the request's field.
inline constexpr Signature kCutEveryView{
    "Cut of every view",
    "4C 8B 0D ?? ?? ?? ?? 4D 63 81 A0 A2 00 00 4D 85 C0 7E 2B 0F 1F 84 00 00 00 00 00 49 8B 81 A8 A2 00 00 48 8B 0C D0 80 B9 C0 "
    "07 00 00 00 74 07 83 89 64 07 00 00 01"};

// Of a view record, 16 bits: 1 no time passed, 2 the view asks for a cut, 8 the cut hides two frames instead of one.
inline constexpr std::size_t kRecordRequests = 0x04;
inline constexpr std::uint16_t kCutRequests = 2 | 8;

struct PresentState {
    std::uint32_t hide = 0;    // frames still to hide, this one included
    std::uint32_t frame = 0;
    std::uint16_t views = 0;   // the requests of the last views, as the consumer kept them
    bool this_frame = false;   // the count belongs to the frame in progress
    bool allowed = false;
    bool Hidden() const noexcept { return hide != 0 && this_frame; }
};

class PresentGate {
public:
    constexpr PresentGate() = default;
    explicit PresentGate(const void* decision) noexcept;
    explicit operator bool() const noexcept { return renderer_ != 0; }

    // On the render thread, after the consumer. Nothing for any renderer but the game's own.
    std::optional<PresentState> Read(const void* renderer) const noexcept;
    // Lets this frame be shown. False, with nothing written, unless the count still says what `seen` did and is a cut's.
    bool Show(void* renderer, const PresentState& seen) const noexcept;

private:
    std::uintptr_t allowed_ = 0, renderer_ = 0, device_ = 0;
};

// Drops the cut requests of a record. True when it had one.
bool DropCut(std::byte* record) noexcept;
// What a set's first record asks for. Zero when it cannot be read.
std::uint16_t CutRequested(const void* source) noexcept;

// Who asks: the state of the first enabled view, for the log and for ReadTopCamera.
struct CutView {
    std::uint32_t request = 0;       // 1 pending, 2 this frame, 4 dropped when the camera has not moved
    std::int32_t cameras = 0;        // on the view's stack
    std::uintptr_t camera = 0;       // the table of the last one, from the start of the image
    std::uintptr_t last = 0;         // the last one itself: the camera that the view shows
    std::uint8_t held = 0;           // asks for as long as it is set
    std::uint32_t until = 0;         // asks until this frame
};
std::optional<CutView> ReadCutView(const void* cut_every_view) noexcept;

}  // namespace decima
