// Which textures Windows leaves on a card that is full. What is drawn into has a high rank, and there the smaller goes before the larger; the
// rest has the plain rank. So the textures behind the made pictures are among the first to go. On 2026-12-24 the made picture lay off the card
// ten times in one session, read at the speed of the bus. Once all of them did, for 35 seconds: the mod's part of each refresh rose from 1 to
// 9 ms, and 30 pairs a second became 19.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <atomic>

namespace render {

struct CardRanks {
    std::atomic<unsigned> given = 0, refused = 0;  // textures, since the start
};
inline CardRanks& Ranks() {
    static CardRanks ranks;
    return ranks;
}

// The top of the high rank, which Windows itself gives only to the largest targets. It changes no picture and takes no memory.
inline bool KeepOnCard(ID3D12Pageable* texture) {
    constexpr auto kTop = static_cast<D3D12_RESIDENCY_PRIORITY>(D3D12_RESIDENCY_PRIORITY_HIGH | 0xFFFF);
    if (!texture) return false;
    Microsoft::WRL::ComPtr<ID3D12Device1> device;
    const bool taken = SUCCEEDED(texture->GetDevice(IID_PPV_ARGS(&device))) && SUCCEEDED(device->SetResidencyPriority(1, &texture, &kTop));
    ++(taken ? Ranks().given : Ranks().refused);
    return taken;
}

}  // namespace render
