// Takes DLSS's place in a rehearsal: a pass that keeps its last picture and moves it along, so order and waiting matter alike.
#pragma once

#include "card.h"
#include "upscaler.h"

namespace queues {

class StandIn final : public Upscaler {
public:
    explicit StandIn(Card& card) : card_(card) {}
    std::unique_ptr<Feature> Make(ID3D12GraphicsCommandList* list, const Sizes& sizes) override;

    bool blemish = false;  // on a compute list one pixel comes out wrong: the bench has to notice

private:
    Card& card_;
};

}  // namespace queues
