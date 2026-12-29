// With one eye drawn in turn: DLSS makes the part of each drawn eye that the headset is shown once more, as large as the headset's image, and
// what it saw more is kept with the pair (render/eye_stops.h).
#pragma once

#include <d3d12.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include "decima/dlss.h"
#include "ds2/one_eye_part.h"

namespace ds2 {

// What DLSS of the two tiles read, left first, and the picture that it made.
struct TurnFed {
    ID3D12GraphicsCommandList* list;
    const decima::dlss::Arguments& whole;
    ID3D12Resource *picture, *vectors, *mask;
    D3D12_RESOURCE_STATES mask_state;
    std::array<decima::dlss::Tile, 2> tiles;
    std::array<decima::dlss::Picture, 2> motion;  // of each tile by itself
    D3D12_RESOURCE_STATES picture_state;
};
// `drew`: which eyes; a single one stands in the left tile. Where the parts are all of the eyes the picture gets a smaller copy of them, and needs no
// DLSS of its own. `send` has DLSS make one and says whether it did. False, with the reason: DLSS or the
// card refused, and would again.
bool EnlargeTurn(const TurnFed& fed, const TurnLarger& wanted, const std::array<bool, 2>& drew, std::uint64_t draw,
                 const std::function<bool(const decima::dlss::Arguments&, const decima::dlss::Tile&, std::uint32_t viewport)>& send, std::string& why);

}  // namespace ds2
