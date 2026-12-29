// The clouds of a pair are traced once, for the first eye's record, which reaches one eye's width farther to the left than
// the eye itself (see HoldToTile). The second eye reads that picture where it is drawn, the left half, so it would show the
// clouds of the directions about one eye's width to its left. Its own lie in a band of the picture further right: u from
// SecondEye() on, of the part of the picture that the first eye's record fills. Seen running (hook map, "The command list and
// the cloud pictures of the colorize pass"): the two pictures ColorizePass reads, their state, and that this band is what the left eye
// needs.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima::clouds {

// Seen running, run S013.
// Of the context that ColorizePass gets as its second argument: the ID3D12GraphicsCommandList it records into. The right eye
// and the left eye have lists of their own.
inline constexpr std::size_t kContextCommandList = 0xD58;
// The D3D12_RESOURCE_STATES the game's own record has them in when the pass runs: all shader resource. The game's own pass relies
// on it: the record says each picture's first use in the left eye's list needs it, and the list puts in no barrier of its own.
// The mod's copies start from it and end in it. The barrier that brings the pictures there was not seen (hook map, a lead):
// the mod relies only on what the game's own list relies on.
inline constexpr unsigned kCloudPictureState = 0xC0;
// What each cloud picture is: a texture of D3D12_RESOURCE_DIMENSION_TEXTURE2D, one mip and one layer, wider and taller than
// the 4 x 4 fallback, 1720 x 720 at 3440 x 1440 in the format seen (R16G16B16A16_FLOAT, 10). The mod's copies and scratch take
// the picture's own format byte for byte, so ordinary colour formats can be moved as well. Without clouds the same
// arguments are a 4 x 4 picture of another format (read in the lab file, not seen).
inline constexpr int kTexture2D = 3;
inline constexpr std::uint64_t kLargerThanFallback = 4;

// Of a view context (ColorizePass's 16th argument) and of the record it came from: how far the frustum reaches at the near
// plane to each side. The left is negative. The right eye's wide record reaches 2L + R to the left and R to the right, for
// an eye that sees L to its left and R to its right.
inline constexpr std::size_t kReachLeft = 0x70, kReachRight = 0x74;
// Of a view context: the picture it draws, four 32-bit coordinates (x0, y0, x1, y1).
inline constexpr std::size_t kViewport = 0x200;

struct Reach {
    float left, right;
};

struct Span {
    float from, to;  // across the cloud picture: 0 at its left edge, 1 at its right
};

// Where the second eye's own directions lie in the cloud picture, from the tangents of the half angles of each eye to its
// own left and right.
Span SecondEye(float first_left, float first_right, float second_left, float second_right) noexcept;

// A band of a picture, in pixels.
struct Band {
    int from, width;
    bool operator==(const Band&) const = default;
};

// Where a view draws in the target, in pixels.
struct Extent {
    int from, to, top = 0, bottom = 0;
};

// Only a matched pair of half-resolution cloud traces can leave rows untouched.
// Unknown sizes or a different alignment require the whole height as before.
unsigned BandRows(const void* target, const Extent& wide, const Extent& tile, unsigned width, unsigned height) noexcept;

// The band of a picture `picture_width` wide that the second eye's tile reads. The picture is as wide as half of a target
// `target_width` wide, and holds the trace of the first eye's wide record in the part that its viewport covers, the rest being
// unused: so every pixel of the viewports counts for half a pixel of the picture. The second eye's own directions start at
// SecondEye().from of that record, and its tile reads `tile` of the picture from its left edge: the band is as wide as that, from
// where its directions start. Nothing for a reach that is not a wide first eye and a second one, a tile that does not start at
// the left edge, or a band that does not fit twice in the picture or strays beyond the drawn viewport by more than two pixels.
std::optional<Band> BandOf(const Reach& wide, const Reach& second, const Extent& wide_view, const Extent& tile, int picture_width,
                           int target_width) noexcept;

// Whether this can be a cloud picture and its format permits copying arbitrary columns.
struct PictureShape {
    std::uint64_t width;
    std::uint32_t height;
    unsigned mips, layers;
    int dimension, format;
};
bool IsCloudPicture(const PictureShape& shape) noexcept;

// Reads from a view context. Nothing when it cannot be read.
std::optional<Reach> ReadReach(const void* view_context) noexcept;
std::optional<Extent> ReadViewport(const void* view_context) noexcept;
std::optional<int> ReadWidth(const void* texture) noexcept;           // of a texture of the game (+0x2C)

// The command list that a rendering context records into, when its first method lies in Direct3D 12 or Streamline: its table
// is a copy on the heap, so the table itself cannot be asked. Null when it cannot be read or is not such an object.
void* CommandListOf(const void* context) noexcept;
// The separate high cloud target and the context's actual shader-read state after the pass.
const void* CirrusOf(const void* world) noexcept;
const void* CirrusTexture() noexcept;
bool ReadsOnly(const void* context, const void* picture) noexcept;

// The trace ends each ray where the scene begins. It asks two pictures of the scene's depth in metres, in cells of 32 pixels
// (`MinDepthPyramidTexture` and `MaxDepthPyramidTexture` of `CloudRendererParams`). A hand or a gun is in them as much as a
// mountain, so the picture had no clouds where the first eye's hand covers the sky, and the second eye, which sees past that
// hand, showed the hole. A depth beyond the far plane of the same block (9,968 m) ends no ray. With a far plane nearer than
// everything no depth does, and the pass that lays the clouds over the scene still tests its own. Seen running, run
// S032, trial 006: no hole, the same cost. The price, alike in both eyes: mist over slopes in the middle distance is
// 0.06 to 0.09 stops brighter, and the high sky 0.03 to 0.09. The cirrus gets the value too, through the trace's copy.
//
// Writes the trace's constants into a block of the caller's own, right before their upload. The trace is its only caller.
inline constexpr Signature kTraceConstants{
    "CloudTraceConstants", "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 4C 89 64 24 20 41 55 41 56 41 57 B8 C0 11 00 00"};
using TraceConstants = void(void* state, void* gpu, const void* rect, std::uint32_t frame, std::uint32_t piece, const void* view, void*,
                            void*, void*, char quarter, void* colour, void* attributes, void* block);
inline constexpr std::size_t kStateNearest = 0x28, kStateFarthest = 0x30;  // of the cloud state: the two pictures of the depth
inline constexpr std::size_t kBlockNearest = 0x260, kBlockFarthest = 0x280, kBlockFarPlane = 0x168;
// Lets every ray run through the whole sky. False, and nothing changed, unless the block holds the two pictures of this state
// and a far plane in metres.
bool TraceWholeSky(const void* state, void* block) noexcept;

// Before the trace the game draws the boxes of the cloud cells around the camera, for where each ray may begin and end
// (`PrepassMinTexture` and `PrepassMaxTexture`). The trace reads them at its own pixel. That first pass keeps only the opening
// of the view and lays it evenly about the middle, which is right for the game's own camera. A pair's wide record reaches 3.06
// to one side and 1.38 to the other, so each ray got the bounds of a direction 0.84 beside its own, in tangents: what is in the
// sky would change with where it lies in the view, and a turn would put new sky over old, dot by dot. Read in the lab file
// (0x2586160, its lens at 0x25862F0), not seen in the game.
inline constexpr Signature kFirstPass{"CloudFirstPass", "40 53 56 57 41 54 41 55 41 56 41 57 B8 80 19 00 00"};
using FirstPass = void(void* state, void* gpu, const void* view, void*, void*, const void*, float, float, float, const void*);
inline constexpr Signature kLensMatrix{"LensMatrix", "48 83 EC 58 C5 FA 10 AC 24 80 00 00 00 C5 F8 29 74 24 40"};
using LensMatrix = void*(void* matrix, float left, float right, float bottom, float top, float nearest, float farthest);

struct Lens {
    float left, right, bottom, top;  // tangents: left and bottom are below zero
    bool operator==(const Lens&) const = default;
};
// How a view context sees. Nothing for what is no perspective lens that looks ahead.
std::optional<Lens> LensOf(const void* view_context) noexcept;
// Whether this is the lens that the first pass gives a view with the lens `own`: as open, but even about the middle.
bool IsEvenLens(const Lens& given, const Lens& own, float nearest, float farthest) noexcept;

// Whether the first method of an object's table lies in Direct3D 12 or Streamline: ask nothing of a COM object before this.
bool IsDirect3DObject(const void* object) noexcept;

}  // namespace decima::clouds
