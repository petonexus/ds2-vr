// The game's card memory: what is said of it and when, that nobody waits for a reading, and that the real one can be had.
#include "ds2/memory_watch.h"

#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using namespace std::chrono_literals;

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "memory watch: %s\n", why.c_str());
    std::exit(1);
}

void WhatIsNews() {
    using Budget = core::MemoryNews::Budget;
    core::MemoryState state;
    Check(!state.See({9000, 14000, 1000, 16000}), "a first reading under the budget is no news");
    Check(!state.See({13990, 14000, 1256, 16000}), "256 MB more outside is not yet more than 256");
    Check(state.See({13990, 14000, 1257, 16000}).grew == 257, "257 MB more outside is news");
    Check(!state.See({13990, 14000, 1300, 16000}), "it is said once");
    Check(!state.See({13990, 14000, 1100, 16000}), "less outside is no news");
    Check(state.See({13990, 14000, 1400, 16000}).grew == 300, "growth counts from the least since");

    const auto over = state.See({14001, 14000, 1400, 16000});
    Check(over.budget == Budget::Over && !over.grew && state.over(), "one MB over the budget is over");
    Check(!state.See({14500, 14000, 1400, 16000}), "over is said once");
    Check(!state.See({13980, 14000, 1400, 16000}) && state.over(), "at the edge of the budget it is still over: no line each second");
    const auto back = state.See({13936, 14000, 1400, 16000});
    Check(back.budget == Budget::Back && !state.over(), "64 MB under the budget is back");
    // The budget can fall under a game that did nothing: another program took the card.
    const auto pushed = state.See({13936, 11000, 3400, 16000});
    Check(pushed.budget == Budget::Over && pushed.grew == 2000, "both at once are one piece of news");

    core::MemoryState blind;
    Check(!blind.See({9000, 0, 0, 0}) && !blind.over(), "a budget that is not known cannot be passed");
    core::MemoryState late;
    Check(late.See({9000, 8000, 5000, 16000}).budget == Budget::Over, "a session that begins over the budget says so");
}

void TheWatch() {
    const std::vector<core::CardMemory> seen{{9000, 14000, 1000, 16000}, {14200, 14000, 1000, 16000}, {13000, 14000, 1500, 16000}};
    std::atomic<std::size_t> next = 0;
    std::mutex lock;
    std::vector<std::string> lines;
    ds2::MemoryWatch watch;
    Check(watch.Json(1).find("\"samples\": 0,") != std::string::npos, "nothing was read before the start: " + watch.Json(1));
    watch.Start([&]() -> std::optional<core::CardMemory> {
        if (next == seen.size()) return std::nullopt;
        return seen[next++];
    }, [&](const std::string& line) { const std::lock_guard hold(lock); lines.push_back(line); }, [] { return std::uint64_t{26}; }, 1ms);
    for (int i = 0; i < 2000 && watch.Json(1).find("\"samples\": 3,") == std::string::npos; ++i) Sleep(1);
    watch.Stop();
    const std::vector<std::string> wanted{
        "VR: card memory over its budget: 14200 of 14000 MB on the card, 1000 MB outside, 26 pairs/s",
        "VR: card memory back under its budget: 13000 of 14000 MB on the card, 1500 MB outside (500 more), 26 pairs/s"};
    Check(lines == wanted, "said " + std::to_string(lines.size()) + " lines, the first: " + (lines.empty() ? "none" : lines[0]));
    const auto status = watch.Json(GetTickCount64());
    Check(status.starts_with(R"({"samples": 3, "samples_over": 1, "over_budget": false, "used_mb": 13000, "budget_mb": 14000, "outside_mb": 1500, )"),
          "the status holds the last reading: " + status);
}

void Demotions() {
    ds2::MemoryWatch watch;
    for (const std::int64_t amount : {250, 0, -1}) {
        watch.Start([amount] { return std::optional(core::CardMemory{6500, 8000, 900, 16000, amount}); }, {}, {}, 60s);
        for (int i = 0; i < 2000 && watch.Json(1).find("\"samples\": 1,") == std::string::npos; ++i) Sleep(1);
        watch.Stop();
        const auto status = watch.Json(1);
        const std::string expected = amount < 0 ? "null" : std::to_string(amount);
        Check(status.find("\"demoted_mb\": " + expected) != std::string::npos, "known, zero and unavailable must differ: " + status);
        Check(watch.Free() == 1500 && !watch.Crowded(), "demotions are a reading and do not change the grant or the crowd rule");
    }
}

// Others drawing in the game's place is told once, with who draws how much, and so is the end of it. Which programs have memory on the card is
// told in the first quiet pair, with each of the two, and again while it lasts.
void TheCrowd() {
    std::atomic<int> looks = 0;
    std::mutex lock;
    std::vector<std::string> lines, all;
    ds2::MemoryWatch watch;
    watch.Start([] { return std::optional(core::CardMemory{12000, 14000, 1000, 16000}); },
                [&](const std::string& line) { const std::lock_guard hold(lock); all.push_back(line); }, [] { return std::uint64_t{7}; }, 1ms,
                [&]() -> std::optional<ds2::CardParts> {
                    const int look = looks++;
                    if (look == 0) return std::nullopt;  // the first look has none before it
                    return look < 10 ? ds2::CardParts{.7f, .6f, .01f} : look < 200 ? ds2::CardParts{.89f, .22f, .3f} : ds2::CardParts{.7f, .6f, .01f};
                }, [] { return std::string("theirs"); });
    for (int i = 0; i < 2000 && !watch.Crowded(); ++i) Sleep(1);
    Check(watch.Crowded(), "a crowded card is seen");
    const auto during = watch.Json(1);
    Check(during.find("\"crowds\": 1") != std::string::npos && during.find("\"crowded\": true") != std::string::npos, "and in the status: " + during);
    for (int i = 0; i < 5000 && watch.Crowded(); ++i) Sleep(1);
    watch.Stop();
    const std::string programs = "VR: the card's memory by program: theirs";
    for (const auto& line : all) if (line != programs) lines.push_back(line);
    Check(all.size() > 5 && all.front() == programs && all[1] != programs && all[2] == programs && all[3] == programs && all.back() == programs && all[all.size() - 2] != programs,
          "the programs are told in a quiet pair, with the crowd, while it lasts and after it");
    Check(lines.size() == 2 && lines[0] == "VR: other programs keep the card busy, so the game's memory makes room: they draw 67 % of the time (Windows' moving of memory 30 %), the game 22 %, 12000 of 14000 MB on the card, 7 pairs/s" &&
              lines[1].starts_with("VR: the card is the game's again: other programs draw 10 %"),
          "told in " + std::to_string(lines.size()) + " lines, the first: " + (lines.empty() ? "none" : lines[0]));
}

// A reading that hangs holds up neither the status nor, once it ends, the stop; and a stop does not sit out the second.
void NobodyWaits() {
    const HANDLE begun = CreateEventW(nullptr, TRUE, FALSE, nullptr), go = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ds2::MemoryWatch watch;
    auto at = GetTickCount64();
    watch.Start([&]() -> std::optional<core::CardMemory> {
        SetEvent(begun);
        WaitForSingleObject(go, 5000);
        return core::CardMemory{1, 2, 3, 4};
    }, {}, {}, 60s);
    Check(WaitForSingleObject(begun, 5000) == WAIT_OBJECT_0, "the watch reads at once");
    Check(watch.Json(1).find("\"samples\": 0,") != std::string::npos && GetTickCount64() - at < 4000, "the status waited for a reading");
    SetEvent(go);
    for (int i = 0; i < 2000 && watch.Json(1).find("\"samples\": 1,") == std::string::npos; ++i) Sleep(1);
    at = GetTickCount64();
    watch.Stop();
    Check(GetTickCount64() - at < 4000, "the stop sat out the time to the next reading");
    CloseHandle(begun);
    CloseHandle(go);
}

void TheRealCard() {
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapters1(0, &adapter))) return;
    DXGI_ADAPTER_DESC1 about{};
    adapter->GetDesc1(&about);
    const auto now = ds2::CardMemoryReader(about.AdapterLuid)();
    if (!(about.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) Check(now && now->budget > 0 && now->outside_budget > 0, "the card tells no budget");
    if (now) std::printf("%llu of %llu MB on the card, %llu of %llu outside\n", now->used, now->budget, now->outside, now->outside_budget);
    Check(!ds2::CardMemoryReader(LUID{0xFFFFFFFF, 0x7FFFFFFF})(), "a card that is not there was read");
    Check(!now || now->demoted < 0, "the ordinary DXGI path should not ask for demotions");
    if (const auto watched = ds2::CardMemoryReader(about.AdapterLuid, true)()) {
        std::printf("process demotions: %lld MB (-1 when unavailable)\n", watched->demoted);
        Check(watched->demoted >= -1, "invalid demotion reading");
    }
}

}  // namespace

int main() {
    WhatIsNews();
    TheWatch();
    Demotions();
    TheCrowd();
    NobodyWaits();
    TheRealCard();
    return 0;
}
