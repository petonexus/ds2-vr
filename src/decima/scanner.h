// The Odradek's sensor manager: how many scans the game has started, and whether one is running. Read only.
#pragma once

#include <cstdint>
#include <optional>

namespace decima {

struct ScannerState {
    std::int32_t scans = 0;  // goes up by one for every scan started (BeginSensor), from 1 when the manager is made
    bool running = false;    // the manager's running byte: set when a scan begins
};

// Where the manager's pointer is, the table its objects begin with and the record of its type, as addresses of the process.
struct ScannerPlaces {
    std::uintptr_t pointer, table, record;
};

// Nothing unless the table is the primary one of a record of 0x200 bytes and the pointer leads to an object that begins with it.
std::optional<ScannerState> ReadScanner(const ScannerPlaces& places) noexcept;
// The game's own, with the table and the record of `DSOdradekSensorManager`. Nothing outside the game.
std::optional<ScannerState> ReadScanner() noexcept;

}  // namespace decima
