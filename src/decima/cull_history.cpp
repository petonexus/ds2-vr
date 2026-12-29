#include "decima/cull_history.h"

#include <windows.h>
#include <intrin.h>

#include <array>
#include <cstring>

namespace decima::cull {
namespace {

bool Read(const void* from, std::size_t offset, void* to, std::size_t size) noexcept {
    SIZE_T read = 0;
    return from && ReadProcessMemory(GetCurrentProcess(), static_cast<const std::byte*>(from) + offset, to, size, &read) && read == size;
}

template <class T>
bool Get(const void* from, std::size_t offset, T& value) noexcept {
    return Read(from, offset, &value, sizeof value);
}

// Fetch each object's adjacent fields together. A settled second view needs only the system, its header and its state.
struct State {
    std::uint64_t token;
    std::byte unused[kStateBuffer - sizeof token];
    std::uint64_t buffer, cells, history;
};
static_assert(kStateToken == 0 && offsetof(State, buffer) == kStateBuffer && offsetof(State, cells) == kStateCells &&
              offsetof(State, history) == kStateHistory);

struct System {
    std::int32_t cells;
    std::uint64_t buffer, generation;
};

// The system's count is four bytes off qword alignment.
bool ReadSystem(const void* system, System& result) noexcept {
    static_assert(kSystemGeneration == kSystemBuffer + sizeof(std::uint64_t));
    std::array<std::byte, kSystemGeneration + sizeof(std::uint64_t) - kSystemCells> bytes;
    if (!Get(system, kSystemCells, bytes)) return false;
    std::memcpy(&result.cells, bytes.data(), sizeof result.cells);
    std::memcpy(&result.buffer, bytes.data() + kSystemBuffer - kSystemCells, sizeof result.buffer);
    std::memcpy(&result.generation, bytes.data() + kSystemGeneration - kSystemCells, sizeof result.generation);
    return result.cells > 0 && result.buffer;
}

// Only invalidate the token we read. On rollback, do not overwrite one that the game put back meanwhile.
bool ReplaceToken(void* state, std::uint64_t expected, std::uint64_t next) noexcept {
    __try {
        if (!state || reinterpret_cast<std::uintptr_t>(state) % alignof(std::uint64_t)) return false;
        auto* token = reinterpret_cast<volatile __int64*>(static_cast<std::byte*>(state) + kStateToken);
        return static_cast<std::uint64_t>(_InterlockedCompareExchange64(token, static_cast<__int64>(next),
                                                                      static_cast<__int64>(expected))) == expected;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// The header's flag bit alone, with one locked instruction: the game may change the dword's upper bits meanwhile.
bool ChangeBit(void* header, bool set) noexcept {
    __try {
        if (!header) return false;
        auto* flags = reinterpret_cast<volatile long*>(static_cast<std::byte*>(header) + kHeaderFlags);
        if (set) return !(_InterlockedOr(flags, static_cast<long>(kHistoryBit)) & kHistoryBit);
        _InterlockedAnd(flags, ~static_cast<long>(kHistoryBit));
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// The resize routine compares the current count (low dword) and capacity (high dword) separately.
bool Fits(std::uint64_t cells) noexcept {
    const auto count = static_cast<std::int32_t>(cells), capacity = static_cast<std::int32_t>(cells >> 32);
    return count >= 0 && capacity >= count && capacity > 0;
}

}  // namespace

bool Ready(const Seen& seen) noexcept {
    if (seen.token != Token(seen.generation) || !seen.first_buffer || !Fits(seen.first_cells) || !seen.first_history) return false;
    if (!seen.buffer && !seen.cells && !seen.history) return !(seen.header & kHistoryBit);
    return seen.buffer && Fits(seen.cells) && seen.history && seen.history != seen.first_history &&
           (seen.buffer != seen.first_buffer || static_cast<std::uint32_t>(seen.cells) != static_cast<std::uint32_t>(seen.first_cells));
}

bool AsExpected(const Seen& seen, const Built& built) noexcept {
    const auto cells = static_cast<std::int32_t>(built.cells);
    return (built.header & kHistoryBit) && built.token == Token(seen.generation) && built.buffer && built.buffer == built.system_buffer &&
           built.buffer == seen.first_buffer && Fits(built.cells) && cells == built.system_cells &&
           cells == static_cast<std::int32_t>(seen.first_cells) && built.history && built.history != seen.first_history;
}

const std::byte* RendererOf(const void* getter, const void* context, const void* record) noexcept {
    std::int32_t index = -1;
    if (!getter || !context || !Get(record, kRecordViewIndex, index) || index != 1) return nullptr;
    for (std::size_t which = 0; which < kContextsOfAView; ++which) {  // any of the four contexts may be the one that is given
        const auto* renderer = static_cast<const std::byte*>(context) - kContextsInRenderer - kViewStride - which * kContextStride;
        const void *table = nullptr, *slot = nullptr;
        if (Get(renderer, 0, table) && table && Get(table, 20 * sizeof table, slot) && slot == getter) return renderer;
    }
    return nullptr;
}

std::optional<Seen> SecondViewHistory::Before(const std::byte* renderer, const void* system, const void* object, void* state,
                                              void* header) noexcept {
    if (stopped_ || !renderer || !system || !state) return {};
    if (object == renderer + kCullObject && header == renderer + kHeader) {
        first_state_ = state;
        first_system_ = system;
        first_renderer_ = renderer;
        return {};
    }
    if (object != renderer + kCullObject + kViewStride || header != renderer + kHeader + kViewStride) return {};
    const void* first = first_state_.load();
    if (!first || first == state || first_renderer_.load() != renderer || first_system_.load() != system) return {};
    Seen seen;
    System current;
    State left, right;
    if (!Get(header, kHeaderFlags, seen.header) || !ReadSystem(system, current) ||
        !Get(state, 0, left) || left.token != Token(current.generation)) return {};
    const auto count = static_cast<std::uint32_t>(current.cells);
    // The low word counts groups. The other word can be larger even for the current scene (341 and 345 in the first view).
    if (left.buffer == current.buffer && static_cast<std::uint32_t>(left.cells) == count) return {};
    if (!Get(first, 0, right) || right.token != left.token || right.buffer != current.buffer ||
        static_cast<std::uint32_t>(right.cells) != count) return {};
    seen = {seen.header, current.generation, left.token, left.buffer, left.cells, left.history, right.buffer, right.cells, right.history};
    if (!Ready(seen)) return {};
    // A current token skips the game's refresh even when the game already set the history bit.
    const bool set_bit = !(seen.header & kHistoryBit);
    if (set_bit && !ChangeBit(header, true)) return {};
    if (!ReplaceToken(state, seen.token, 0)) {
        if (set_bit) ChangeBit(header, false);
        stopped_ = true;
        return {};
    }
    // Leave the buffer and array intact. The game's refresh releases the old reference and resizes the array itself.
    return seen;
}

void SecondViewHistory::Reset() noexcept {
    stopped_ = false;
    first_state_ = nullptr;
    first_system_ = nullptr;
    first_renderer_ = nullptr;
}

bool SecondViewHistory::After(const Seen& seen, const void* system, const void* state, void* header) noexcept {
    Built built;
    const bool read = Get(header, kHeaderFlags, built.header) && Get(state, kStateToken, built.token) && Get(state, kStateBuffer, built.buffer) &&
                      Get(state, kStateCells, built.cells) && Get(state, kStateHistory, built.history) && Get(system, kSystemBuffer, built.system_buffer) &&
                      Get(system, kSystemCells, built.system_cells);
    if (read && AsExpected(seen, built)) return true;
    stopped_ = true;  // never write again
    if (!(seen.header & kHistoryBit)) ChangeBit(header, false);
    ReplaceToken(const_cast<void*>(state), 0, seen.token);
    return false;
}

}  // namespace decima::cull
