// What the bench asks of DLSS, so a stand-in can take its place in a rehearsal.
#pragma once

#include <d3d12.h>

#include <memory>
#include <string>

namespace queues {

struct Sizes {
    UINT in_width, in_height, out_width, out_height;
};

// In at NON_PIXEL_SHADER_RESOURCE, out at UNORDERED_ACCESS, and left that way.
struct Inputs {
    ID3D12Resource *colour, *depth, *motion;
    float jitter[2];
    bool reset;
};

// One eye on one queue, with its own memory of the frames before. It goes only once the card is done with it.
class Feature {
public:
    virtual ~Feature() = default;
    // The list's heaps, root signature and pipeline are not what they were after this.
    virtual void Run(ID3D12GraphicsCommandList* list, const Inputs& inputs, ID3D12Resource* out) = 0;
};

class Upscaler {
public:
    virtual ~Upscaler() = default;
    // `list` is of the kind the feature will run on.
    virtual std::unique_ptr<Feature> Make(ID3D12GraphicsCommandList* list, const Sizes& sizes) = 0;
};

}  // namespace queues
