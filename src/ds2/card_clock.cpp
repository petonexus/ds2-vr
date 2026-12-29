#include "ds2/card_clock.h"

#include <winternl.h>

#include <d3dkmthk.h>

namespace ds2 {
namespace {

// Which of the card's engines draws. Each of them has a count of its own.
std::optional<UINT> DrawingEngine(LUID card) {
    D3DKMT_QUERYSTATISTICS about{};
    about.Type = D3DKMT_QUERYSTATISTICS_ADAPTER;
    about.AdapterLuid = card;
    if (!NT_SUCCESS(D3DKMTQueryStatistics(&about))) return {};
    const UINT engines = about.QueryResult.AdapterInformation.NodeCount;
    D3DKMT_OPENADAPTERFROMLUID open{card, 0};
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open))) return {};
    std::optional<UINT> found;
    for (UINT i = 0; i < engines && !found; ++i) {
        D3DKMT_NODEMETADATA what{};
        what.NodeOrdinalAndAdapterIndex = i;
        D3DKMT_QUERYADAPTERINFO ask{open.hAdapter, KMTQAITYPE_NODEMETADATA, &what, sizeof what};
        if (NT_SUCCESS(D3DKMTQueryAdapterInfo(&ask)) && what.NodeData.EngineType == DXGK_ENGINE_TYPE_3D) found = i;
    }
    const D3DKMT_CLOSEADAPTER close{open.hAdapter};
    D3DKMTCloseAdapter(&close);
    return found;
}

}  // namespace

std::int64_t DemotedMB(LUID card) {
    D3DKMT_QUERYSTATISTICS ask{};
    ask.Type = D3DKMT_QUERYSTATISTICS_PROCESS_SEGMENT_GROUP;
    ask.AdapterLuid = card;
    ask.hProcess = GetCurrentProcess();
    ask.QueryProcessSegmentGroup = D3DKMT_MEMORY_SEGMENT_GROUP_LOCAL;
    if (!NT_SUCCESS(D3DKMTQueryStatistics(&ask))) return -1;
    std::uint64_t bytes = 0;
    for (const auto amount : ask.QueryResult.ProcessSegmentGroupInformation.Demoted) bytes += amount;
    return static_cast<std::int64_t>(bytes >> 20);
}

CardWork CardWorkReader(LUID card, WorkOf whose) {
    return [card, whose, looked = false, engine = std::optional<UINT>()]() mutable -> std::optional<std::int64_t> {
        if (!looked) looked = true, engine = DrawingEngine(card);
        if (!engine) return {};
        D3DKMT_QUERYSTATISTICS ask{};
        ask.AdapterLuid = card;
        if (whose == WorkOf::Game) {
            ask.Type = D3DKMT_QUERYSTATISTICS_PROCESS_NODE;
            ask.hProcess = GetCurrentProcess();
            ask.QueryProcessNode.NodeId = *engine;
        } else {
            ask.Type = D3DKMT_QUERYSTATISTICS_NODE;
            ask.QueryNode.NodeId = *engine;
        }
        if (!NT_SUCCESS(D3DKMTQueryStatistics(&ask))) return {};
        const auto& said = ask.QueryResult;
        return (whose == WorkOf::Game ? said.ProcessNodeInformation : whose == WorkOf::Paging ? said.NodeInformation.SystemInformation : said.NodeInformation.GlobalInformation)
            .RunningTime.QuadPart;
    };
}

}  // namespace ds2
