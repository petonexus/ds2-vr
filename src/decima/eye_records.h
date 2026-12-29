// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstddef>

#include "decima/view_source.h"

namespace decima {

using RecordFromCamera = void(void* record, const void* camera, const void* viewport);

struct EyeRecordBuilders {
    CameraStateSetFromFrustum* set_from_frustum;
    RecordFromCamera* record_from_camera;
};

inline constexpr std::size_t kEyeRecordBytes = 0xA60;

struct alignas(16) EyeRecord {
    std::array<std::byte, kEyeRecordBytes> bytes;
};

// DS2 1.10.89.0 copies this set and its records into its render arena during SourceSetConsumer.
struct EyeSourceSet {
    std::int32_t count, size;
    const void* records;
    std::int32_t flags;
    std::uint32_t padding;
};
static_assert(sizeof(EyeSourceSet) == 0x18 && offsetof(EyeSourceSet, records) == 0x08 &&
              offsetof(EyeSourceSet, flags) == 0x10);

// The right eye comes first. A screen pass widened for the right tile also writes over the left tile, which the engine
// draws afterwards.
struct EyeRecords {
    std::array<EyeRecord, 2> records;
    std::int32_t flags;

    const EyeRecord& right() const noexcept { return records[0]; }
    const EyeRecord& left() const noexcept { return records[1]; }

    EyeSourceSet SourceSet() const & noexcept { return {2, 2, records.data(), flags, 0}; }
    EyeSourceSet SourceSet() const && = delete;
    // The left tile as the game's first and single view.
    EyeSourceSet LeftAlone() & noexcept;
};

// FitSideBySide centers each horizontal frustum and preserves its vertical extent and the eye pose.
// Where the right tile of a target starts: the half of its width, down to a multiple of eight.
constexpr std::int64_t EyeSplit(std::int64_t width) noexcept { return width / 2 / 8 * 8; }

enum class EyeProjection { PreserveFrusta, FitSideBySide };

// The right eye is the first record and draws the right tile. Many passes of the game assume that the first view starts at
// the left edge of its target, so this one does: its record covers the whole target and its frustum widens to the left by as
// much, which keeps every ray of the tile. What draws must be held to the tile (tiles::HoldToTile). The left eye is the
// second record, has the left tile, and draws after the right one in every pass.
//
// Take a snapshot of a single main view on the render thread. Both builders must have been
// resolved and verified by the caller. Inspect the copies while the source set is valid. Give the pair of the frame
// before so each eye remembers where it was; without one, each eye starts as if it had not moved.
//
// `lone_width`: the pair is drawn with one eye (LeftAlone), this many pixels wide. The right half of the game's targets is empty then, so it
// may be wider than its tile. Both records are told of a picture of twice that width, and whoever halves it finds the eye. 0: as wide as a tile.
std::optional<EyeRecords> BuildEyeRecords(const void* source, const ViewFrustum& left, const ViewFrustum& right,
                                         EyeRecordBuilders builders,
                                         EyeProjection projection = EyeProjection::PreserveFrusta,
                                         const EyeRecords* last_frame = nullptr, std::int32_t lone_width = 0) noexcept;

// The first view of a pair before the pair exists: the eye that draws first, and whether it draws alone, in the left tile.
struct FirstEye {
    ViewFrustum view{};
    bool alone = false;
    std::int32_t width = 0;  // of an eye drawn alone, as `lone_width` above
};

// Its record as BuildEyeRecords and LeftAlone make it, from the game's own `record`. For what the game prepares with its single view and
// then uses on the first view's pictures.
std::optional<EyeRecord> BuildFirstRecord(const void* record, const FirstEye& eye, EyeRecordBuilders builders) noexcept;

// The game goes on choosing terrain, decals and water with its own single view after it has taken the pair, so it would keep
// only what that narrower view holds. Gives that view the clipping planes of the right eye, which reach past the left one
// too. `source` is the set that the pair was built from, and the game writes its view anew for every frame.
bool LendPlanes(const void* source, const EyeRecord& right) noexcept;

}  // namespace decima
