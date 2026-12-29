#include "ds2/card_programs.h"

#include <winternl.h>

#include <d3dkmthk.h>
#include <tlhelp32.h>

#include <algorithm>
#include <filesystem>

namespace ds2 {
namespace {

// Which parts of the memory that the card reaches lie outside it.
std::vector<bool> Segments(LUID card) {
    D3DKMT_QUERYSTATISTICS about{};
    about.Type = D3DKMT_QUERYSTATISTICS_ADAPTER;
    about.AdapterLuid = card;
    if (!NT_SUCCESS(D3DKMTQueryStatistics(&about))) return {};
    std::vector<bool> outside(about.QueryResult.AdapterInformation.NbSegments);
    for (UINT i = 0; i < outside.size(); ++i) {
        D3DKMT_QUERYSTATISTICS ask{};
        ask.Type = D3DKMT_QUERYSTATISTICS_SEGMENT;
        ask.AdapterLuid = card;
        ask.QuerySegment.SegmentId = i;
        if (!NT_SUCCESS(D3DKMTQueryStatistics(&ask))) return {};
        outside[i] = ask.QueryResult.SegmentInformation.Aperture != 0;
    }
    return outside;
}

}  // namespace

CardPrograms ReadCardPrograms(LUID card) {
    CardPrograms found;
    const auto outside = Segments(card);
    const HANDLE all = outside.empty() ? INVALID_HANDLE_VALUE : CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return found;
    PROCESSENTRY32W entry{sizeof entry};
    for (BOOL more = Process32FirstW(all, &entry); more; more = Process32NextW(all, &entry)) {
        if (!entry.th32ProcessID) continue;
        const HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process) {
            ++found.closed;
            continue;
        }
        std::uint64_t bytes[2]{};
        for (UINT i = 0; i < outside.size(); ++i) {
            D3DKMT_QUERYSTATISTICS ask{};
            ask.Type = D3DKMT_QUERYSTATISTICS_PROCESS_SEGMENT;
            ask.AdapterLuid = card;
            ask.hProcess = process;
            ask.QueryProcessSegment.SegmentId = i;
            if (NT_SUCCESS(D3DKMTQueryStatistics(&ask))) bytes[outside[i]] += ask.QueryResult.ProcessSegmentInformation.BytesCommitted;
        }
        CloseHandle(process);
        const auto name = std::filesystem::path(entry.szExeFile).stem().u8string();
        if (CardProgram one{{name.begin(), name.end()}, bytes[0] >> 20, bytes[1] >> 20}; one.on || one.outside) found.known.push_back(std::move(one));
    }
    CloseHandle(all);
    std::ranges::sort(found.known, std::ranges::greater{}, [](const CardProgram& one) { return one.on + one.outside; });
    return found;
}

std::string LineOf(const CardPrograms& programs, std::size_t most) {
    if (programs.known.empty()) return "nobody knows";
    const auto memory = [](const CardProgram& one) { return " " + std::to_string(one.on) + "+" + std::to_string(one.outside); };
    std::string line;
    CardProgram rest;
    for (std::size_t i = 0; i < programs.known.size(); ++i) {
        const auto& one = programs.known[i];
        if (i < most) line += (i ? ", " : "") + one.name + memory(one);
        else rest.on += one.on, rest.outside += one.outside;
    }
    if (programs.known.size() > most) line += ", " + std::to_string(programs.known.size() - most) + " more" + memory(rest);
    return line + " (MB on the card + outside)" + (programs.closed ? "; " + std::to_string(programs.closed) + " are closed to us" : "");
}

}  // namespace ds2
