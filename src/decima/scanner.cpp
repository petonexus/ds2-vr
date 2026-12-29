#include "decima/scanner.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr Address kPointer = 0x623E9F0;  // the manager's pointer, set at 0xD8B77F once its constructor (0xDE6340) has run
constexpr Address kTable = 0x323AF90, kRecord = 0x434E0A0;  // its constructor stores this table at +0; the record is DSOdradekSensorManager
constexpr unsigned kRecordSize = 0x200;
constexpr std::size_t kRunning = 0x28, kScans = 0xA4;  // BeginSensor (0xDE5B40) sets the byte and adds one to the dword

// The manager up to its counter, in one read so that its numbers are of the same moment.
constexpr std::size_t kSize = kScans + sizeof(std::int32_t);

}  // namespace

std::optional<ScannerState> ReadScanner(const ScannerPlaces& places) noexcept {
    Address manager = 0;
    std::array<std::byte, kSize> object{};
    if (!IsPrimaryTable(places.table, places.record, kRecordSize) || !ReadMemory(places.pointer, manager) ||
        !ReadMemory(manager, object)) return {};
    Address table = 0;
    std::memcpy(&table, object.data(), sizeof table);
    if (table != places.table) return {};
    ScannerState state;
    std::memcpy(&state.scans, object.data() + kScans, sizeof state.scans);
    state.running = std::to_integer<std::uint8_t>(object[kRunning]) != 0;
    return state;
}

std::optional<ScannerState> ReadScanner() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    return base ? ReadScanner({base + kPointer, base + kTable, base + kRecord}) : std::nullopt;
}

}  // namespace decima
