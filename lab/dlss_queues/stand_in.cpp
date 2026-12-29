#include "stand_in.h"

namespace queues {
namespace {

constexpr auto kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

class Temporal final : public Feature {
public:
    Temporal(Card& card, const Sizes& sizes, const bool& blemish) : card_(card), sizes_(sizes), blemish_(blemish) {
        constexpr auto kUav = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        for (auto& kept : kept_) kept = card.Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, sizes.out_width, sizes.out_height, kUav, kRead);
    }

    void Run(ID3D12GraphicsCommandList* list, const Inputs& inputs, ID3D12Resource* out) override {
        if (inputs.colour != colour_ || out != out_) {
            for (UINT i = 0; i < 2; ++i) tables_[i] = card_.Textures({inputs.colour, inputs.motion, kept_[1 - i].Get()}, {out, kept_[i].Get()});
            colour_ = inputs.colour, out_ = out;
        }
        turn_ = 1 - turn_;
        Barrier(list, kept_[turn_].Get(), kRead, kWrite);
        Card::Constants constants{{sizes_.out_width, sizes_.out_height},
                                  {static_cast<float>(sizes_.out_width) / static_cast<float>(sizes_.in_width),
                                   static_cast<float>(sizes_.out_height) / static_cast<float>(sizes_.in_height)},
                                  {inputs.jitter[0], inputs.jitter[1]}};
        constants.reset = inputs.reset;
        constants.blemish = blemish_ && list->GetType() == D3D12_COMMAND_LIST_TYPE_COMPUTE;
        card_.Compute(list, card_.stand_in.Get(), tables_[turn_], constants);
        list->Dispatch((sizes_.out_width + 7) / 8, (sizes_.out_height + 7) / 8, 1);
        Barrier(list, kept_[turn_].Get(), kWrite, kRead);
    }

private:
    Card& card_;
    const Sizes sizes_;
    const bool& blemish_;
    ComPtr<ID3D12Resource> kept_[2];
    ID3D12Resource *colour_ = nullptr, *out_ = nullptr;
    Card::Table tables_[2]{};
    UINT turn_ = 0;
};

}  // namespace

std::unique_ptr<Feature> StandIn::Make(ID3D12GraphicsCommandList*, const Sizes& sizes) { return std::make_unique<Temporal>(card_, sizes, blemish); }

}  // namespace queues
