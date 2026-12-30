// Pictures of one eye alone, for a pass of the game that reads and writes only at the top left corner.
#pragma once

#include <d3d12.h>

#include <string>

namespace render {

inline constexpr auto kEyeInputState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
inline constexpr char kNoEyeRoom[] = "the game's picture has no room for an eye";

// Where the eye is in the game's own picture, which holds both.
struct EyePlace {
    UINT left, width, height;
};

// A picture with room for the eye. It belongs to `whole` and goes with it, so a later version of the mod finds it again and
// nobody has to wait for the GPU. An output is ready for unordered access, an input is in kEyeInputState.
// Null with the reason in `why`.
ID3D12Resource* EyeOutput(ID3D12Resource* whole, const EyePlace& place, std::string& why);
ID3D12Resource* EyeInput(ID3D12Resource* whole, const EyePlace& place, std::string& why);
// Only for a full-sized, single-channel bias hint as observed in the game. Other pictures return null without an allocation.
ID3D12Resource* EyeHint(ID3D12Resource* whole, const EyePlace& place, UINT width, UINT height, D3D12_RESOURCE_STATES state,
                        std::string& why);

// Record the copy of the eye to or from its place. `whole` is left in the state it is in.
void PutInPlace(ID3D12GraphicsCommandList* list, ID3D12Resource* eye, ID3D12Resource* whole, const EyePlace& place,
                D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
struct EyeSource {
    ID3D12Resource* eye;
    ID3D12Resource* whole;
    D3D12_RESOURCE_STATES state;
};
// Save the motion tile and any private hint in the same batch. Each source and destination returns to its original state.
void TakeFromPlace(ID3D12GraphicsCommandList* list, const EyePlace& place, EyeSource motion, EyeSource hint = {});

}  // namespace render
