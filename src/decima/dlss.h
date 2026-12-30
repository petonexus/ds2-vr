// The game's own DLSS, and how two eyes side by side go through it. DS2 1.10.89.0.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/eye_records.h"
#include "decima/fsr_choice.h"
#include "decima/signatures.h"

namespace decima::dlss {

inline constexpr Signature kSignatures[] = {
    {"DlssEvaluate",
     "48 89 5C 24 20 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 B0 FB"},
    {"UpscalerConstants",
     "48 89 5C 24 20 55 56 57 41 56 41 57 48 8D AC 24 D0 FE FF FF 48 81 EC 30 02 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 85 20 01 00 00 4D 8B F0 48 8D 81 40 10 00 00"},
    {"JitterRecord",
     "48 89 5C 24 10 57 48 81 EC F0 00 00 00 C5 F8 10"},
};

// Runs DLSS once, for one viewport of Streamline. Each viewport keeps a history of its own.
using Evaluate = void(void* upscaler, const void* arguments, void* frame, std::uint32_t viewport);
// Tells Streamline the jitter and the scale of the motion vectors of one viewport in one frame. Comes before Evaluate.
using SetConstants = void(void* app, const void* constants, void* frame, std::uint32_t viewport);
// Shifts every projection of a view's record by the first two numbers of `offset`, in clip space.
using JitterRecord = void(void* record, const float* offset);
// Streamline's slSetTagForFrame: which pictures, and which part of each, the next evaluation works on.
using SetTags = std::int32_t(const void* frame, const void* viewport, void* tags, std::uint32_t count, void* commands);

struct Size {
    std::int32_t width, height;
    bool operator==(const Size&) const = default;
};

// A picture of the game and the D3D12_RESOURCE_STATES it is in.
struct Picture {
    void* resource;
    std::uint32_t state;
    bool operator==(const Picture&) const = default;
};

// The second argument of Evaluate.
struct alignas(8) Arguments {
    std::array<std::byte, 0xB8> bytes;

    Size shown() const noexcept;      // the picture that DLSS makes
    void* commands() const noexcept;  // an ID3D12GraphicsCommandList
    Picture colour() const noexcept;  // what the game drew, both eyes
    Picture output() const noexcept;
    Picture depth() const noexcept;
    Picture motion() const noexcept;
    Picture hint() const noexcept;
};
// The second argument of SetConstants.
struct alignas(16) Constants {
    std::array<std::byte, 0x1A0> bytes;
};
std::optional<Arguments> ReadArguments(const void* arguments) noexcept;
std::optional<Constants> ReadConstants(const void* constants) noexcept;

enum class Eye : std::uint32_t { Right, Left };  // in the order of the records, and the number of its viewport
// The middle of each eye's view goes through DLSS once more, at one of a few full sizes. Streamline makes DLSS anew when the full size of
// a viewport changes and never gives the memory back, so each size has viewports of its own, with a history of their own.
struct MiddleSize {
    std::uint32_t number;
    Size made;
    bool operator==(const MiddleSize&) const = default;
};
// The whole of each eye can go through once more in place of its middle. That size comes after the middles' five.
inline constexpr std::uint32_t kWholeNumber = 5;
constexpr std::int32_t WholeLength(std::int32_t shown) noexcept { return (shown * 3 / 2 + 4) / 8 * 8; }
constexpr bool WholeEye(const MiddleSize& size) noexcept { return size.number >= kWholeNumber; }
constexpr std::uint32_t MiddleViewport(Eye eye, std::uint32_t number) noexcept { return 2 + 2 * number + static_cast<std::uint32_t>(eye); }

// The part of each picture that belongs to one eye.
struct Tile {
    std::int32_t drawn_left, shown_left;
    Size drawn, shown;
    std::int32_t drawn_top = 0;
};
// `drawn` is the size at which the game drew both eyes. It tells DLSS the full size, whatever it drew.
Tile TileOf(Size drawn, Size shown, Eye eye) noexcept;

// The full size for the middles of a pair drawn at `drawn` in all, both eyes of it: twice what is drawn of them at 55, 60, 65, 70 or 75%,
// the largest of the five that this pair can fill, since DLSS refuses more than twice what was drawn. Nothing below 55%: at half the size
// twice is no more than the eye's own picture has.
std::optional<MiddleSize> MiddleSizeOf(Size drawn, Size shown) noexcept;
// For a whole eye: half as many pixels again each way as the game's picture shows of it, which is what the headset's image has
// (render::DenseEyes::kDensity). Whatever share of it is drawn, so that DLSS is made once. Nothing when that is more than twice what was drawn.
std::optional<MiddleSize> WholeSizeOf(Size drawn, Size shown) noexcept;
// The part of an eye around straight ahead, which DLSS brings to `made`. `ahead` is where straight ahead falls in the eye, from its top left
// corner as parts of its size. In blocks of eight pixels, wholly inside the eye.
// `image`: how many pixels the headset's image has for the whole eye. With it, each pixel that DLSS makes stands on one of those, a quarter
// off at the worst, so that nothing is lost between them. From 75% drawn on; below that as without it.
Tile MiddleOf(const Tile& eye, std::array<float, 2> ahead, Size made, Size image = {}) noexcept;
// The same for either kind of size: that part, or the whole eye.
Tile PartOf(const Tile& eye, std::array<float, 2> ahead, const MiddleSize& size, Size image = {}) noexcept;
// Both eyes as one picture, for when the right one cannot be had by itself.
Arguments Together(const Arguments& whole, Size drawn) noexcept;
// One eye. DLSS writes its output and reads the motion vectors from the top left corner, whatever the tags say, and clears
// the rest of the output. So the left eye goes first and in place, and the right eye needs both as pictures of its own.
Arguments Alone(const Arguments& whole, const Tile& tile) noexcept;
Arguments Alone(const Arguments& whole, const Tile& tile, Picture output, Picture motion, Picture hint = {}) noexcept;
// Points colour, depth and any shared hint at the tile. A private hint starts at zero. False, with nothing changed, when these are not
// the six tags that Evaluate makes.
bool MoveTags(void* tags, std::uint32_t count, const Tile& tile, bool copied_hint = false) noexcept;

// Motion is in clip space of the record that drew it, and the right eye's record is as wide as both eyes. `restart` forgets
// what the eye saw before.
Constants Of(const Constants& whole, Eye eye, Size drawn, bool restart) noexcept;
// The same for the middle of an eye, from the constants of that eye: the same step is a larger part of a smaller picture.
Constants OfMiddle(const Constants& eye, Size drawn, Size middle, bool restart) noexcept;
// Whether the last SetConstants restarted: it adds a wish of the game's own, and grants it only once.
bool Restarted(const void* app) noexcept;

// The size at which this pair is drawn: the right eye's record spans both eyes.
Size DrawnSize(const EyeRecords& eyes) noexcept;
// The shift of this frame in pixels, as the game chose it for its single view. Nothing when it cannot be read.
std::optional<std::array<float, 2>> ReadJitter(const void* renderer) noexcept;
// Gives both eyes the same shift in pixels.
bool JitterEyes(EyeRecords& eyes, std::array<float, 2> pixels, JitterRecord& jitter) noexcept;

// Streamline's slEvaluateFeature, which Evaluate calls. Not 0: DLSS made nothing.
using EvaluateFeature = std::int32_t(std::uint32_t feature, const void* frame, const void** inputs, std::uint32_t count, void* commands);

// What the graphics options in use say about the end of a picture.
struct Options {
    std::int32_t antialiasing, upscaler;
    bool operator==(const Options&) const = default;
};
inline constexpr Options kDlss{4, 0};  // the game's DLAA, which is DLSS at whatever size the renderer draws
inline constexpr Options kPico{3, 1}, kPicoAa{3, 0};
struct OptionChange {
    const void* game;
    std::byte* app;
    Options before, active;
};
// Even an unchanged profile may be used for a pair. It requires no write on entry or exit.
std::optional<OptionChange> SwapOptions(const void* game, Options next, std::optional<Options> expected = {},
                                        const void* expected_app = nullptr) noexcept;
// Consume this change on the same callback. Never apply it to later settings or another app.
bool RestoreOptions(const void* game, std::optional<OptionChange>& change) noexcept;
// A reduced pair needs the selected per-eye upscaler (DLSS or FSR) to be available.
bool Asked(const void* game) noexcept;
// Only an observed game apply can authorize PICO AA with its method already off.
bool CanReplacePico(const void* game, const void* expected_app = nullptr, Options expected = kPico) noexcept;
// Verify what the fallback actually took before enabling the limit or sending a pair.
bool PicoHeld(const OptionChange& loan) noexcept;
// Only the pending request is ours. The game must see the old active profile
// when it compares the two, or it can keep the previous, smaller textures.
class NativeInput {
public:
    enum class Change { None, Native, PicoQuality };
    Change Prepare(const void* game, void* applying, const fsr::Selection& player) noexcept;
    bool changed() const noexcept { return owner_ != nullptr; }
    bool Applied(const void* game, const void* app) const noexcept;
    bool Restore(const void* game, void* applying) noexcept;

private:
    std::byte* owner_ = nullptr;
    std::array<std::int32_t, 5> original_{}, normalized_{};
};

}  // namespace decima::dlss
