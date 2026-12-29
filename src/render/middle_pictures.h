// Pictures of the middle of each eye, for a DLSS of its own that makes it denser than the eye around it.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace render {

struct MiddlePlace {
    UINT left, top, width, height;
};

struct MiddlePicture {
    ID3D12Resource *motion, *hint, *output;  // both inputs rest in kEyeInputState, the output in UNORDERED_ACCESS
};

// The three of one eye, for a part of `width` by `height` that comes out at `full_width` by `full_height`. They belong to the game's picture and go
// with it, so a later version of the mod finds them again and nobody has to wait for the card. `hint` may be null, and is then null
// in the answer. Nothing, with the reason in `why`, when they cannot be made or are there in another kind.
std::optional<MiddlePicture> MiddleOfEye(ID3D12Resource* picture, ID3D12Resource* motion, ID3D12Resource* hint, unsigned eye, UINT width,
                                         UINT height, UINT full_width, UINT full_height, std::string& why);

// The output alone, for an eye as a whole. Under one number both eyes can use it in turn. LetGo takes those of this size and what eye_stops.h left beside them from the game's
// picture, once the card has long finished with them.
ID3D12Resource* LargerEye(ID3D12Resource* picture, unsigned eye, UINT width, UINT height, std::string& why);
// What DLSS reads from the corner of a picture alone, for a part of an eye that does not begin there: room for the whole eye, one for both in turn.
// The output is null.
std::optional<MiddlePicture> PartInput(ID3D12Resource* picture, ID3D12Resource* motion, ID3D12Resource* hint, UINT width, UINT height, std::string& why);
ID3D12Resource* RoughStops(ID3D12Resource* picture, UINT width, UINT height, std::string& why);  // for eye_stops.cpp, in UNORDERED_ACCESS
void LetGo(ID3D12Resource* picture, UINT width, UINT height);

// Records the copy of that part of `whole` to the corner of `part`. Both are left in the state they are in.
void TakeMiddle(ID3D12GraphicsCommandList* list, ID3D12Resource* whole, D3D12_RESOURCE_STATES state, const MiddlePlace& place,
                ID3D12Resource* part);

// The middles of one pair for the frames made after it: what their own DLSS gave, and what the eye's has in the same place. Both eyes
// side by side, left first. The textures rest in COMMON, and any queue may read them. No width: there is none.
struct PairMiddle {
    Microsoft::WRL::ComPtr<ID3D12Resource> dense, plain;
    UINT width = 0, height = 0, plain_width = 0, plain_height = 0;  // of one eye
    std::array<std::array<float, 4>, 2> place{};                    // of the middle in its eye: left, top, width, height, as shares
    std::array<std::array<float, 4>, 2> inside{};                   // of the middle in its half of `plain`: the same in pixels
    // Of whole eyes there is less to keep: only what the two above come to, in parts of kMostStops (eye_stops.h), and only of the eyes in
    // `has`. Those two are not used then.
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, 2> stops;
    std::array<bool, 2> has{};
    // Where grass is (MarkPlants in eye_stops.h), both eyes side by side, where the middle lies in it, as shares of it, and how much of
    // the detail is left out there. 0: nobody looked for them.
    Microsoft::WRL::ComPtr<ID3D12Resource> plants;
    std::array<std::array<float, 4>, 2> plants_at{};
    std::array<float, 2> less{};
    float ebb = 0;  // over which share of its size that fades towards its border. 0: it goes to the border of the eye, and nothing fades
};

struct MiddleOutput {
    ID3D12Resource* dense;       // in UNORDERED_ACCESS, denser than `drawn` and as large for both eyes
    MiddlePlace drawn, eye;      // the middle and its eye in what the game drew
    UINT shown_left, shown_width, shown_height;  // the eye in `picture`
    bool to_edge = false;        // nobody is shown what lies beside it (KeepStops): nothing fades towards its border
};

// Records the copies, after both DLSS of the eyes and of their middles. Everything returns to the state it came in. `replaced` takes
// textures of another size, which the card may still be using.
bool KeepMiddle(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, const std::array<MiddleOutput, 2>& eyes,
                PairMiddle& kept, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& replaced, std::string& why);

}  // namespace render
