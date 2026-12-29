// Makes the pictures between two real pairs, from both pictures and from each pair's own depth and motion.
// The passes come from FS25VR (MIT, see THIRD_PARTY.md); frame_warp.hlsl says how they work.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>

#include "render/dense_eyes.h"
#include "render/sky_motion.h"

namespace render {

// Where his arms and chest are in the newest pair, in the axes of one of its eyes: metres to the right, up and back.
struct WarpBody {
    std::array<std::array<float, 3>, 2> hands{};
    std::array<float, 3> chest{}, up{};  // the middle between his shoulders, and up in the room. up 0: nobody knows where his body is
    std::array<float, 3> came{};         // how far his neck, which the chest hangs from, went since the pair before
    std::array<bool, 2> carries{};       // the hands that have cargo in them
    // From where each hand is to where it was in the pair before, and its turn from now back to then: radians about an axis. All 0: not known.
    std::array<std::array<float, 3>, 2> hands_way{}, hands_turn{};
    std::array<std::array<float, 3>, 2> fingers{};  // where they point, one long. All 0: not known, and all that is near a hand goes with it
};

// How one eye of a pair saw. Spans are tangents: left, right, bottom, top.
struct WarpEye {
    std::array<float, 4> drawn, drawn_before;  // of the depth and the motion, with their frame's jitter
    float near_plane = 0;                      // over the distance is the depth
    std::array<float, 4> shown, shown_before;  // of the pictures
    std::array<float, 12> to_before{};         // from this eye to where the head had it for the pair before: three rows, metres
    // The place of a texel's centre in the frame before by the camera alone: three rows, each with what 1 of depth adds. All 0: not known.
    std::array<float, 12> camera{};
    std::array<float, 3> came{};  // how far the head took this eye since the pair before, in its own axes: metres to the right, up and back
    WarpBody body{};
};
using WarpEyes = std::array<WarpEye, 2>;

class FrameWarp {
public:
    static inline const std::atomic<double>* ride = nullptr;  // "set own.ride 0": what the camera's way does to a distance counts for nothing, as until R41
    // The most texels of the motion field, as a share of the picture's own pixels each way: what Detail draws at 60 %. Finding out where
    // each texel goes is most of the work of a made picture and grows with their number, and the picture is taken at its full size anyway.
    static constexpr double kMostField = .6;
    // For pictures of this size and format that hold both eyes side by side. On a compute queue every pass is a compute pass, with the same
    // result, and the made details of Middles start and end in COMMON.
    static std::unique_ptr<FrameWarp> Create(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT picture, UINT width, UINT height,
                                             std::string& error, double most_field = kMostField);

    // Each new pair in turn, once: what moved since the pair before it. A pair that is left out needs a Restart. Their two pictures, in
    // COPY_DEST before and after, tell a drop of rain from what only has a wrong motion before the sky. Null: not known.
    bool RecordMotion(ID3D12GraphicsCommandList* list, const PairMotion& pair, const WarpEyes& eyes, ID3D12Resource* before, ID3D12Resource* newest,
                      std::string& error);
    void Restart() { pairs_ = 0, followed_ = {}; }
    // The field is as large for any share that the game draws above kMostField. Below it the field has the game's own texels.
    bool Fits(const PairMotion& pair) const {
        return !drawn_width_ || (pair.width == drawn_width_ && pair.height == drawn_height_) || (pair.width > field_width_ && drawn_width_ > field_width_);
    }
    // The newest two pairs both have their motion.
    bool ready() const { return pairs_ >= 2; }

    // The most that a picture may be made past the newest pair, whose things then go on as they went: part of the way between two pairs.
    static constexpr float kFurthest = 1.5f;
    // What was there `part` (0 to kFurthest) of the way from the picture before to the newest, seen from the newest's eyes. Both
    // pictures start and end in COPY_DEST, and so does the made one.
    // `detail`: what dense middles add to both, taken along in the same way.
    struct Middles {
        const MiddleDetail &before, &newest, &made;
    };
    // How far each eye, and his neck too, has gone on from the place that the picture has it at, by the time that it is seen: metres to the
    // right, up and back, in the axes of that eye of the newest pair.
    struct Later {
        std::array<std::array<float, 3>, 2> eyes{}, neck{};
        bool operator==(const Later&) const = default;
    };
    bool RecordPicture(ID3D12GraphicsCommandList* list, ID3D12Resource* before, ID3D12Resource* newest, float part, std::string& error,
                       const Middles* detail = nullptr, const Later& later = {});
    ID3D12Resource* picture() const { return made_.Get(); }
    // `own.quads`: ilightq says once where four texels of the plan are one surface, and the passes of the picture and of its detail take its word for it:
    // 14 reads in place of 20 for a pixel of the detail, and 10 where nothing moves but the head. 0: each looks for itself, for a trial. Not on a compute queue.
    static inline const std::atomic<double>* quads = nullptr;
    static constexpr double kQuads = 1;  // what every opening starts with, and what holds where nobody chooses
    static bool Quads() { return !quads || quads->load(std::memory_order_relaxed) > 0; }
    static constexpr UINT kEven = 1u << 30;  // its bit in the texture of the marks (kEven in frame_warp.hlsl)
    // For its test: takes each texture of its own that led to the last picture (name, texture, the state that it rests in).
    template <class Take> void Own(const Take& take) const {
        constexpr const char* names[]{"landed", "mark", "turn", "moved", "placed"};
        for (UINT eye = 0; eye < 2; ++eye) {
            take("field-newest", eye, fields_[newest_].eyes[eye].Get(), read_), take("field-before", eye, fields_[newest_ ^ 1].eyes[eye].Get(), read_);
            for (int i = 0; i < kScratch; ++i) take(names[i], eye, scratch_[eye][i].Get(), i == Landed ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : read_);
        }
    }

    // What the card took for the last picture that it has finished, in microseconds.
    void Submitted(UINT64 list) { timed_[next_time_] = list; next_time_ = (next_time_ + 1) % kTimes; }
    UINT MicrosecondsOf(UINT64 finished_list) const;

private:
    template <class T> using Com = Microsoft::WRL::ComPtr<T>;
    enum Pass { Clear, Curve, Marks, Flow, Splat, SplatBefore, Plan, Light, LightTell, kPasses };
    enum Scratch { Landed, Mark, Turn, Moved, Placed, kScratch };
    static constexpr UINT kTables = 64, kReads = 9, kWrites = 6, kTable = kReads + kWrites, kTimes = 8;

    struct Field {
        std::array<Com<ID3D12Resource>, 2> eyes;
        WarpEyes views{};
    };
    struct Constants {
        std::array<float, 4> now, before;
        std::array<float, 12> to_before;
        float scale[2], inverse_near, most, size[2], extent[2], part, eye, drawn[2];
        std::array<float, 12> camera;
        std::array<std::array<float, 4>, 4> body;
        std::array<float, 3> up;
    };
    static_assert(sizeof(Constants) / sizeof(float) <= 63, "a root signature has room for 64, and one is the table");
    struct Read {
        ID3D12Resource* texture = nullptr;
        DXGI_FORMAT format = DXGI_FORMAT_R32_FLOAT;
    };

    FrameWarp() = default;
    bool MakeRoot();
    bool FitsPicture(ID3D12Resource* picture) const;
    D3D12_RESOURCE_FLAGS Drawable() const { return beside_ ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET; }
    bool Room(const PairMotion& pair);
    D3D12_CPU_DESCRIPTOR_HANDLE Target(UINT index) const;
    using Scratches = std::array<Com<ID3D12Resource>, kScratch>;
    D3D12_GPU_DESCRIPTOR_HANDLE Table(const std::array<Read, kReads>& reads, const Scratches* writes, const Read& target = {});
    // One pass over `width` x `height`, on a compute queue.
    void Run(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline, const Constants& constants, D3D12_GPU_DESCRIPTOR_HANDLE table,
             UINT width, UINT height);
    void Draw(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline, const Constants& constants, D3D12_GPU_DESCRIPTOR_HANDLE table,
              D3D12_CPU_DESCRIPTOR_HANDLE target, UINT left, UINT width, UINT height);

    Com<ID3D12Device> device_;
    Com<ID3D12RootSignature> root_;
    Com<ID3D12PipelineState> motion_, blend_, detail_, blend_told_, detail_told_, passes_[kPasses];  // (the two for LightTell: only on the drawing queue)
    Com<ID3D12DescriptorHeap> tables_, targets_;
    Com<ID3D12Resource> made_;
    std::array<Scratches, 2> scratch_;  // of each eye, so that the card works at both at once
    std::array<ID3D12Resource*, 2> followed_{};  // the pictures whose motion from one to the other is worked out (Moved, Turn)
    std::array<Field, 2> fields_;
    Com<ID3D12QueryHeap> clock_;
    Com<ID3D12Resource> times_;
    UINT64 ticks_ = 0;
    std::array<UINT64, kTimes> timed_{};
    UINT next_time_ = 0;
    DXGI_FORMAT view_ = DXGI_FORMAT_UNKNOWN;
    bool beside_ = false;  // its lists are of a compute queue
    D3D12_RESOURCE_STATES read_{}, target_{};  // of its own textures: while they are read, and while a picture is drawn on them
    UINT width_ = 0, height_ = 0;              // of one eye's picture
    UINT drawn_width_ = 0, drawn_height_ = 0;  // of one eye's motion, as the game wrote it
    UINT field_width_ = 0, field_height_ = 0;  // and as it is used: see kMostField
    double most_field_ = kMostField;
    UINT table_ = 0, pairs_ = 0, newest_ = 0;
};

}  // namespace render
