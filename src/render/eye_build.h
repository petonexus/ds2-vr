// Makes the eye that the game did not draw, from the eye it drew and from its pictures of the frames before. eye_build.hlsl says how.
// What comes out is a pair like any other: a picture of both eyes, with the depth and the motion of both.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "render/build_frame.h"
#include "render/frame_warp.h"
#include "render/middle_pictures.h"
#include "render/sky_motion.h"

namespace render {

class EyeBuild {
public:
    static constexpr UINT kSources = 4, kPlaces = 6;  // pictures that one eye is made from, and those that are kept

    // For the game's pictures of this format and size, both eyes side by side. Takes a third of a second: not on a thread that draws.
    static std::unique_ptr<EyeBuild> Create(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT picture, UINT width, UINT height,
                                            std::string& error);
    bool Fits(DXGI_FORMAT picture, UINT width, UINT height) const { return picture == format_ && width == W_ * 2 && height == H_; }

    struct Made {
        PairMotion motion;  // both eyes, as large as the game wrote them. Made here when it is empty or of another size
        WarpEyes eyes{};    // as frame_warp.h needs them, without how the head moved in the room
        bool given = false;  // BuildFrame::paired: what the game wrote is that already, and the two above stay as they were
        bool lent = false;   // Lending::to is written
        bool motion_failed = false;  // a real allocation refusal, separate from a missing guide or old picture
    };
    // What a larger DLSS saw of the drawn eyes (PairMiddle::stops), for the one that is made: `to` gets it, as large as theirs, for BuildFrame::parts
    // of that eye.
    struct Lending {
        const PairMiddle* now = nullptr;   // of this frame
        const PairMiddle* then = nullptr;  // of the last one that showed the other eye, or null
        std::uint32_t then_serial = 0;     // which frame that was
        ID3D12Resource* to = nullptr;      // R8_SNORM, for unordered access from any queue. Nothing keeps it but the caller
    };
    // Every frame of the game in turn, in lists of one queue. `game` is in COPY_SOURCE and `picture` in COPY_DEST, before and after.
    // `kept` is what the game wrote. False, with the reason in `error`: nothing of use is in `picture`.
    bool Record(ID3D12GraphicsCommandList* list, ID3D12Resource* game, const PairMotion& kept, const BuildFrame& frame, ID3D12Resource* picture,
                Made& made, std::string& error, const Lending* lending = nullptr);
    void Restart();  // the next frame has nothing to do with the last
    // What has no depth of its own, as light in the air or a spark on snow, stays where the made eye itself saw it last (Mine in the shader).
    void PreferOwn(bool on) { prefers_own_ = on; }
    // The colour of a figure's edge stays beside the figure (Clear in the shader).
    void KeepEdges(bool on) { keeps_edges_ = on; }
    // The sky of the made eye is written without a depth, as the game leaves that of the drawn one (Lead in the shader).
    void ClearSky(bool on) { clears_sky_ = on; }
    // A place that no picture shows is as far as what its colour came from (Painted in the shader).
    void FillWithOwnDepth(bool on) { fills_own_ = on; }
    UINT microseconds() const;  // that the card took for the last eye it has finished
    // Buffer payload only, without allocator padding. Several shader registers may use the same storage at different times.
    UINT64 BufferBytes() const {
        UINT64 bytes = 0;
        for (UINT i = 0; i < kBuffers; ++i) {
            UINT j = 0;
            while (j < i && buffers_[j].Get() != buffers_[i].Get()) ++j;
            if (j == i) bytes += buffers_[i]->GetDesc().Width;
        }
        return bytes;
    }

private:
    template <class T> using Com = Microsoft::WRL::ComPtr<T>;
    enum Pass { Step, Wipe, BackA, BackB, Follow, NearA, NearB, Spread, SplatA, SplatB, Cracks, Fold, Holes, Compose, Sides, Paint, Lead, Lend, kPasses };
    enum Buffer { Steps, BackK, BackI, Way, Turn, Way2, MapK, MapP, MendK, MendP, Tiles, Deep, Side, Near, kBuffers };
    static constexpr UINT kInFlight = 16, kSets = 2, kViews = 9;  // frames that the card may be behind; numbers for each; views of a frame
    struct Cam {
        std::array<float, 4> r, s, a, b, c, p, more;
    };
    struct Limb {  // core::LimbMoves from the last picture of the made eye until now. The fourth number of its first joint: 1, it is known
        std::array<std::array<float, 4>, 4> joints;
        std::array<std::array<float, 4>, 3> turns, ways;
    };
    struct Numbers {
        UINT w, h, W, H, count, eye, n1, n2, n3, drawn_width, drawn_height, tile, lead_width, lead_height, clears, leads;  // leads: 1 ClearSky, 2 FillWithOwnDepth
        Cam to;
        std::array<Cam, kSources> src;
        Cam old;
        std::array<Cam, 2> was;
        std::array<Limb, 2> limbs;
    };
    struct One {  // of the shader
        UINT source, wide, high, lends;
        std::array<float, 4> to, now, then;
    };
    // A picture that the game drew, and how it saw.
    struct Kept {
        BuildEye eye{};
        double seconds = 0;
        std::uint32_t serial = 0;
        std::uint64_t order = 0;  // 0: empty
        unsigned side = 0;
        bool moves = false;  // it is known how things moved in it
        core::LimbsPosed limbs{};
    };

    EyeBuild() = default;
    bool Room(PairMotion& motion, UINT width, UINT height);
    UINT Keep(const BuildFrame& frame, unsigned side);

    Com<ID3D12Device> device_;
    Com<ID3D12RootSignature> root_;
    std::array<Com<ID3D12PipelineState>, kPasses> passes_;
    std::array<Com<ID3D12Resource>, kBuffers> buffers_;
    Com<ID3D12Resource> pictures_, made_, numbers_, times_;
    Com<ID3D12DescriptorHeap> tables_;
    Com<ID3D12QueryHeap> clock_;
    std::uint8_t* written_ = nullptr;
    const UINT64* read_ = nullptr;
    UINT64 ticks_ = 0;
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN, view_ = DXGI_FORMAT_UNKNOWN;
    UINT W_ = 0, H_ = 0, w_ = 0, h_ = 0, turn_ = 0;
    std::uint64_t order_ = 0;
    bool prefers_own_ = true, keeps_edges_ = true, clears_sky_ = false, fills_own_ = false;
    std::array<Kept, kPlaces> places_{};
    std::optional<BuildFrame> last_;
};

}  // namespace render
