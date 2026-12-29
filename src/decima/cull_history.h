// The instance culling of the second eye (DS2 1.10.89.0). The game culls the groups of GPU instances (trees, plants, rocks) once
// for each view, and keeps for the first view alone a stamp of the frame in which each group was last in range, in a GPU buffer
// that its compute pass is given. The second view has neither: a null where the buffer goes, so its pass is bound to a default
// one, and a "seen the frame before" word that is never set. Its trees came out as coloured noise. Once the game has made that
// history for the second view, even for one frame, its trees are right and stay right. Seen running (hook map, "Instance
// culling of each view"): run S033. This file asks the game to make it, with the least that does so.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima::cull {

inline constexpr Signature kSignatures[] = {
    // The work of the job that culls the GPU instances for one view. Eight arguments: the cull system, the view's state, ..., the
    // view's culling object (fifth) and its header (sixth). Returns whether it ran.
    {"CullGpuWork",
     "48 89 5C 24 20 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 20 FF FF FF 48 81 EC E0 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 85 D0 00 00 00 4C 8B AD 48 01 00 00"},
    // Slot 20 of the scene renderer's table. Only its place is used: it says which object is the renderer.
    {"SceneVolumeBlock", "48 63 C2 48 69 C0 B0 00 00 00 48 83 C0 10 48 03 C1 C3 CC CC"},
};

using GpuCullWork = char(void* system, void* state, void*, void*, void* object, void* header, void*, void*);

// Of the scene renderer: the contexts of the first view start at 0x4D90, four of them 0x12D0 apart, and every object of a view
// repeats 0x6460 bytes later for the next one.
inline constexpr std::size_t kContextsInRenderer = 0x4D90, kContextStride = 0x12D0, kContextsOfAView = 4, kViewStride = 0x6460;
// Of the renderer, for the first view: its culling object, and its header right behind it (the culling object is 0xEB0 bytes).
inline constexpr std::size_t kCullObject = 0x3D50, kHeader = 0x4C00;
// Of a header: a dword whose bit 0 says that the view keeps the history. The upper bits are the size of the view's output memory.
inline constexpr std::size_t kHeaderFlags = 0x16C;
inline constexpr std::uint32_t kHistoryBit = 1;
// Of the cull system (the first argument of the work): the shared buffer, the generation, the number of groups.
inline constexpr std::size_t kSystemCells = 0xBC, kSystemBuffer = 0xD0, kSystemGeneration = 0xD8;
// Of a view's state (the second argument), in bytes. The token is the generation with bit 63 set once the state is fresh.
// The two dwords at kStateCells give the group count and the capacity of the array, respectively.
inline constexpr std::size_t kStateToken = 0, kStateBuffer = 0x30, kStateCells = 0x38, kStateHistory = 0x40;
inline constexpr std::uint64_t kTokenBit = 0x8000000000000000ULL;
// Of a view record: its index, 0 for the first view (the right eye) and 1 for the second (the left one).
inline constexpr std::size_t kRecordViewIndex = 0x89C;

constexpr std::uint64_t Token(std::uint64_t generation) noexcept { return generation | kTokenBit; }

// What is read before the second view's cull work: its header and state, the cull system, and the first view's state.
struct Seen {
    std::uint32_t header = 0;
    std::uint64_t generation = 0, token = 0, buffer = 0, cells = 0, history = 0;
    std::uint64_t first_buffer = 0, first_cells = 0, first_history = 0;
};

// What is read after it, of the second view and the cull system.
struct Built {
    std::uint32_t header = 0;
    std::uint64_t token = 0, buffer = 0, cells = 0, history = 0;
    std::uint64_t system_buffer = 0;
    std::int32_t system_cells = 0;
};

// True for a disabled empty history or a complete but stale one, a fresh token and a complete first view.
bool Ready(const Seen& seen) noexcept;

// True when the game has done it: the bit is still set, the token is back, the buffer is the cull system's, the number of cells
// is its own and the first view's, and the array exists.
bool AsExpected(const Seen& seen, const Built& built) noexcept;

// The scene renderer, from any context of the second view and the record it came from (view index 1). Null for anything else.
// `getter` is the place of `SceneVolumeBlock`: the renderer is the object whose table holds it in slot 20.
const std::byte* RendererOf(const void* getter, const void* context, const void* record) noexcept;

class SecondViewHistory {
public:
    // Before the cull work of any view, with the renderer (null when unknown) and the work's arguments. For the first view it
    // only notes its state. For the second it requests a refresh once the first view agrees with the system, for an empty
    // history or a complete one left from another scene. Returns the old state so a skipped refresh can be undone.
    std::optional<Seen> Before(const std::byte* renderer, const void* system, const void* object, void* state, void* header) noexcept;

    // After the work, with what `Before` returned. False on a mismatch: only a bit we set is cleared, the token goes
    // back when the game left it at zero, and it never writes again until Reset. What the game built by then stays: its own teardown
    // frees it.
    bool After(const Seen& seen, const void* system, const void* state, void* header) noexcept;

    bool Stopped() const noexcept { return stopped_.load(); }
    // When the mod stops: the next start may try once more.
    void Reset() noexcept;

private:
    std::atomic<const std::byte*> first_renderer_{nullptr};
    std::atomic<const void*> first_system_{nullptr};
    std::atomic<const void*> first_state_{nullptr};
    std::atomic<bool> stopped_{false};
};

}  // namespace decima::cull
