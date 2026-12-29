// What a larger DLSS of an eye, or of a part of it, saw beyond the game's own picture: kept with the pair for the frames made after it.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <string>
#include <vector>

#include "render/middle_pictures.h"
#include "render/sky_motion.h"

namespace render {

inline constexpr DXGI_FORMAT kStopsFormat = DXGI_FORMAT_R8_SNORM;  // a byte a pixel: up to seven pairs wait at once
inline constexpr float kMostStops = 1.5f;                           // what 1 stands for there. A step is less than 1 % of the light

// Whether `to` holds such a texture of this size, made when it does not. One of another size goes to `replaced`: the card may still use it.
bool StopsOf(ID3D12Device* device, UINT width, UINT height, Microsoft::WRL::ComPtr<ID3D12Resource>& to,
             std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& replaced);

// Puts the eye in its place in the game's picture, as small as it is shown there, from an output that covers all of it. No other DLSS has to
// make that one then. Both are left in the state they are in. When it fails, with the reason in `why`, nothing was recorded.
bool PutSmaller(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, const MiddleOutput& eye, std::string& why);

// The same from what the game drew, when no DLSS made anything of an eye that is too wide for its own (ds2/one_eye.h, own.across): softer, for one
// pair. `width` and `height`: of the eye, in the corner of `drawn`.
bool PutPlain(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, ID3D12Resource* drawn,
              D3D12_RESOURCE_STATES drawn_state, UINT width, UINT height, UINT shown_width, UINT shown_height, std::string& why);

// As KeepMiddle, but one eye may be missing, its output then null. Fills PairMiddle::stops and `has`. An output that covers all of its eye, or
// all that is shown of it, keeps its detail up to the border. `more`: what was kept of the pair's other eye stays, so that both can come out
// of one texture in turn.
bool KeepStops(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, const std::array<MiddleOutput, 2>& eyes,
               PairMiddle& kept, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& replaced, std::string& why, bool more = false);
// How the eye of a tile stands over the ground.
inline constexpr float kNoFeet = 10000;
struct Stand {
    std::array<float, 4> lens{};  // tangents at the tile's upper left corner, and the step of a drawn pixel to the right and down
    std::array<float, 3> rise{};  // how much its right, its up and its forward point to the sky. All 0: not known, and all plants are taken for grass
    float near_plane = 0;         // the depth of a pixel is this over its distance
    float feet = kNoFeet;         // metres from the eye up to the player's feet, so below 0
};
// Before KeepMiddle or KeepStops, with the same eyes: where grass is in them (`middle.plants`, middle_plants.hlsl), so that it gets less of the detail.
// Trees and bushes keep theirs (`middle.trees`, middle_tall.hlsl). `motion`: of the same pair, as SkyMotion has just written it in the same list, and
// it stays so. `stands`: of its tiles, left first. Fills PairMiddle::plants, or leaves `less` at 0: all keep their detail then.
void MarkPlants(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, const PairMotion& motion, const std::array<Stand, 2>& stands, const std::array<MiddleOutput, 2>& eyes,
                PairMiddle& kept, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& replaced);
void ForgetStops();  // the passes. The game's picture holds them for as long as the card may use them

}  // namespace render
