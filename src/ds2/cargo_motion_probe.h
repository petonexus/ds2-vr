#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/pose.h"

namespace live { struct Host; }

namespace ds2 {

struct CargoThrow {
    std::uint64_t until, id;
    core::Vec3 velocity, spin;
};

// Only a successful native throw can arm this. A trace never arms or clears it.
void QueueCargoSpin(std::size_t side, const CargoThrow& request, std::uint64_t now);
void CancelCargoSpin();
// The player's open hand lets this exact piece go, thrown or not. If the game holds that kind of case still, the hold ends at
// its first free tick. Nothing else asks, so what the game puts down itself keeps its hold.
void QueueCargoFall(std::size_t side, std::uint64_t id, std::uint64_t now);
void CancelCargoMotion();  // the spin and the fall
std::uint64_t CargoHoldsEnded();

// The optional trace reads the same free tick independently.
void InstallCargoMotionProbe(const live::Host& host);
void BeginCargoMotionProbe(std::uint64_t capture, std::uint64_t id, std::uint64_t now);
void StopCargoMotionProbe();
std::string CargoMotionProbeReport(std::uint64_t capture);

}  // namespace ds2
