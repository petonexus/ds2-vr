// Two eyes side by side in one target: what the game does not expect of them. DS2 1.10.89.0.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "decima/signatures.h"
#include "decima/eye_records.h"

namespace decima::tiles {

inline constexpr Signature kSignatures[] = {
    {"ToneMapParameters",
     "48 8B C4 48 89 58 08 4C 89 48 20 4C 89 40 18 55 56 57 41 54 41 55 41 56 41 57 48 8D 68 C1"},
    {"ViewContextFromRecord",
     "48 89 5C 24 10 56 57 41 56 48 83 EC 50 4C"},
    {"ColorizePass",
     "48 89 5C 24 18 48 89 74 24 20 57 41 54 41 55 41 56 41 57 B8 20 13 00 00"},
    {"FogVolumePass",
     "40 53 56 57 41 54 41 55 41 56 41 57 B8 70 13 00"},
    {"DepthOfFieldSetup",
     "48 8B C4 48 89 58 10 4C 89 40 18 56"},
    {"InterfaceComposite",
     "4C 89 44 24 18 55 56 57 41 54 41 56 41 57 48 81 EC 88 00 00 00"},
    {"UploadViewBlock",
     "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 54 41 56 41 57 48 83 EC 60 48 8B 05 ?? ?? ?? ?? 4C 8B F2 4C 8B F9 A8 08"},
};

using ToneMapParameters = void*(void* parameters, void*, void*, void*, void*, void*, void*, void*, void*);
// Makes one of the contexts of a view (full size, half, quarter, fog volume) from the view's record.
using ViewContextFromRecord = void(void* context, void*, const void* record, const void* rect, void*, void*, void*, void*, void*, void*);
// Lays fog, clouds and air over the picture of one view. The context is the sixteenth argument.
using ColorizePass = void*(void*, void* gpu, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*,
                           const void* context, void*, void*, void*);
// Fills the one fog volume that there is, for the view whose context it gets. The game calls it for the first view alone.
using FogVolumePass = void(void* fog, void* gpu, const void* context);
// Says through its last two arguments whether the near and far blur run. The caller clears both first.
using DepthOfFieldSetup = void(void* post, const void* context, void*, void*, void*, void*, void* far_blur, void* near_blur);

// Lays the finished interface, one texture for the whole target, over the picture.
using InterfaceComposite = void(void* renderer, void* gpu, void* scene, const void* interface_texture, std::int32_t,
                                const float*, std::int32_t, bool);

// One eye drawn alone is the game's first and single view, in the left tile (EyeRecords::LeftAlone). Neither its index nor its lens
// tells it from the game's own views, so its record is told here first. What a pair needs for the left tile it needs too.
void NoteAlone(const EyeRecord& record) noexcept;
bool IsAlone(const void* record) noexcept;

// Narrows the drawing rectangle of a context just made for the first eye to its own tile, the right end of its picture.
// False, and nothing changed, for the context of any other view.
bool HoldToTile(void* context, const void* record) noexcept;

// Filter a little beyond the seam but sample colour only on this eye's side.
bool RightBloom(const void* record, EyeRecord& copy) noexcept;
inline constexpr Signature kCapture{
    "CaptureBloom", "48 89 5C 24 10 48 89 6C 24 18 56 57 41 54 41 56 41 57 48 83 EC 70 48 8B 81 68 02 00 00 45 33 E4"};
using CaptureBloom = void(void*, const void*, const void*);
bool CaptureTile(const void* record, EyeRecord& copy) noexcept;

// The deferred pass rebuilds the pixel-to-view ray just before upload. Match the eye's
// own projection and jitter, then give the synchronous upload a private corrected copy.
using UploadViewBlock = void(const void*, void*);
struct alignas(16) ViewBlock {
    std::array<std::byte, 0x4B0> bytes;
};
bool NoteEyeRays(const void* context, const void* record) noexcept;
bool CorrectEyeUpload(const void* block, ViewBlock& copy) noexcept;
void ResetEyeRays() noexcept;

// Ambient occlusion reconstructs its own rays from a separate shader constants block.
inline constexpr Signature kOcclusion{
    "OcclusionConstants", "4C 8B DC 49 89 5B 08 49 89 6B 10 49 89 73 18 49 89 7B 20 41 56 48 83 EC 50 8B C2 48 8B DA"};
using UploadShaderConstants = void(void*, std::uint64_t, const void*, std::uint32_t);
struct alignas(16) OcclusionBlock {
    std::array<std::byte, 0x2A0> bytes;
};
bool MatchOcclusion(const void* block, OcclusionBlock& copy) noexcept;

bool IsFirstEye(const void* context) noexcept;
bool IsSecondEye(const void* context) noexcept;

// Holds the context of an eye to its tile and takes up its rays. `second`: it is known to be of the second eye. False for the
// context of any other view, which keeps its own.
bool PrepareEye(void* context, const void* record, bool second) noexcept;

// The fog of the game whose executable is loaded at `game`. Null when it is off, or cannot be read.
void* Fog(const void* game) noexcept;

// The pass that fills the fog reads a picture a quarter as large as the whole target. It finds its part of it by the size of the
// target in the view's context, which in a pair is the size of what is drawn: the left eye would take the whole picture for its own
// and read, from 0.4 of its width on, what belongs to the right one. Thin clouds show that as a straight line down the sky.
// While this lives, the context has the size of `target` itself. Nothing changes when either cannot be read.
class SizeOfTarget {
public:
    SizeOfTarget(const void* context, const void* target) noexcept;
    ~SizeOfTarget();
    SizeOfTarget(const SizeOfTarget&) = delete;
    SizeOfTarget& operator=(const SizeOfTarget&) = delete;

private:
    void* context_ = nullptr;
    std::array<std::int32_t, 2> was_{};
};

// The tone map shader divides by this scale and forgets the offset. With the identity it samples where it draws.
bool SampleWhereDrawn(void* parameters) noexcept;

// The empty texture that the game itself composites when it has no interface. Null when it cannot be read.
const void* EmptyInterface(const void* renderer) noexcept;

}  // namespace decima::tiles
