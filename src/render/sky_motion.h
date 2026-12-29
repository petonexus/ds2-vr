#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <wrl/client.h>
#include "render/eye_output.h"

namespace render {

// How each eye's camera moved since the frame before: three rows for each eye (left first), what its own way adds for the
// depth of a pixel, and which frame it leads to.
struct EyeWarp {
    std::array<float,24> rows;
    std::array<float,8> closer;
    std::uint32_t frame;
    // The eye in this tile (0 left) was last drawn two frames ago, as in decima::sky::Transfer.
    struct Older {
        std::size_t tile=0;
        std::array<float,12> rows{};
        std::array<float,4> closer{}, beside{};
        bool alone=false;  // this frame has only that eye, in the left tile. What moves by itself is kept for the frame after
    };
    std::optional<Older> older{};
    bool told=false;  // The last right tile held motion even if the two-frame transform was lost.
    bool single=false;  // the pair has one eye, in the left tile, which may be wider than that. Nothing is done for the right one
    float reach=0;      // as a depth: how near his hands are at least, whose way is measured over nine places. 0: over one, like everything else
};

// The depth and the motion of one pair, for the frames made after it. Both eyes, left first, `width` by `height` each, in the
// corner of textures that may be larger; of a pair with one eye that one alone. They rest in COMMON, and any queue may read them.
struct PairMotion {
    Microsoft::WRL::ComPtr<ID3D12Resource> depth, motion;
    UINT width = 0, height = 0;
};
// Room for eyes of this size. Textures that are too small give way, once, to some for all that the game may draw into `vectors`: the
// part of it that it draws can change while the pairs run. `replaced` takes the old ones, which the card may still be using.
// `single`: of one eye alone, as in EyeWarp.
bool RoomFor(ID3D12Resource* vectors, EyePlace right, PairMotion& kept, std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>& replaced, bool single=false);

// Before the DLSS evaluation, which already requires the host to rebind compute state.
// The returned texture belongs to the native motion texture. Both eyes are changed or neither is.
// `follows`: the frame before went through here too, with this texture and this size. A vector that did not change since
// is a leftover. Without that frame nothing tells a new vector from an old one, and all of the sky gets the camera's.
// `kept`: where the depth and the motion of this pair go as well (RoomFor made the room), for what is made from it later.
ID3D12Resource* SkyMotion(ID3D12GraphicsCommandList* list, EyePlace right, EyeSource vectors,
                          ID3D12Resource* depth, D3D12_RESOURCE_STATES depth_state,
                          const EyeWarp& warp, bool follows, std::string& why, const PairMotion* kept = nullptr);

// After DLSS has written both eyes of `picture`, in the same list as SkyMotion and with the same warp: takes away what DLSS left
// where a snow flake was in the last frames. `colour` is what DLSS read, `drawn` and `shown` are the size of one eye in each.
// `single`: only the left eye, as in EyeWarp. Everything returns to the state it came in. False with the reason in `why`, and then nothing was recorded.
struct Seen {
    ID3D12Resource* resource;
    D3D12_RESOURCE_STATES state;
};
bool CleanTrails(ID3D12GraphicsCommandList* list, ID3D12Resource* vectors, Seen colour, Seen picture, EyePlace drawn, EyePlace shown,
                 std::uint32_t frame, std::string& why, bool single=false);

}  // namespace render
