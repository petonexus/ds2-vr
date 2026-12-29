#pragma once

#include "decima/signatures.h"

namespace decima {

using PopulatePccRows = void(void* inventory, unsigned char option, int slot);
inline constexpr Signature kPopulatePccRows{"Native PCC row population",
    "88 54 24 10 48 81 EC A8 00 00 00 4C 8B 0D ?? ?? ?? ?? 41 83 F8 FF 74 12 49 8B 41 58 49 63 D0 44 0F B6 84 10 87 04 00 00"};

using QueuePccRow = void(void* commands, unsigned char kind);
inline constexpr Signature kQueuePccRow{"Native equipment row command enqueue",
    "48 63 01 45 33 C9 4C 8B D9 85 C0 7E 3D 4C 8B D0 45 8B C1 48 8B 41 08 38 10 74 10 41 FF C1 49 FF C0"};

using ProcessPccRows = void(void* inventory);
inline constexpr Signature kProcessPccRows{"Native PCC row command consumer",
    "40 53 48 83 EC 60 48 8B 05 ?? ?? ?? ?? 48 8B D9 4C 8B 40 58 45 0F B6 98 6B FA 00 00 4D 85 DB 0F 84"};

}  // namespace decima
