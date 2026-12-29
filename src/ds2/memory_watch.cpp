#include "ds2/memory_watch.h"

#include <dxgi1_4.h>
#include <wrl/client.h>

#include <memory>
#include <utility>

#include "core/json.h"
#include "ds2/card_clock.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kTellsAgain = 15;  // looks, while the card stays crowded

std::string Line(const core::MemoryNews& news, const core::CardMemory& now, std::uint64_t pace) {
    using Budget = core::MemoryNews::Budget;
    std::string line = news.budget == Budget::Over ? "VR: card memory over its budget: " :
                       news.budget == Budget::Back ? "VR: card memory back under its budget: " : "VR: card memory went outside the card: ";
    line += std::to_string(now.used) + " of " + std::to_string(now.budget) + " MB on the card, " + std::to_string(now.outside) + " MB outside";
    if (news.grew) line += " (" + std::to_string(news.grew) + " more)";
    return line + ", " + std::to_string(pace) + " pairs/s";
}

}  // namespace

MemoryWatch::Read CardMemoryReader(LUID card, bool include_demotions) {
    using Microsoft::WRL::ComPtr;
    struct Way {
        ComPtr<IDXGIAdapter3> adapter;
        bool looked = false;
    };
    return [card, include_demotions, way = std::make_shared<Way>()]() -> std::optional<core::CardMemory> {
        if (!std::exchange(way->looked, true)) {
            ComPtr<IDXGIFactory4> factory;
            if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) factory->EnumAdapterByLuid(card, IID_PPV_ARGS(&way->adapter));
        }
        DXGI_QUERY_VIDEO_MEMORY_INFO on{}, outside{};
        if (!way->adapter || FAILED(way->adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &on)) ||
            FAILED(way->adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &outside))) return std::nullopt;
        return core::CardMemory{on.CurrentUsage >> 20, GrantOf(on.Budget >> 20), outside.CurrentUsage >> 20, outside.Budget >> 20,
                                include_demotions ? DemotedMB(card) : -1};
    };
}

void MemoryWatch::Start(Read read, std::function<void(const std::string& line)> say, std::function<std::uint64_t()> pace,
                        std::chrono::milliseconds each, Parts parts, Programs programs) {
    Stop();
    last_ = core::CardMemory{};
    samples_ = samples_over_ = at_ = 0;
    over_ = crowded_ = false;
    crowds_ = crowded_looks_ = 0;
    game_part_ = others_part_ = paging_part_ = -1;
    crowd_ = {};
    compared_ = false, long_crowded_ = 0;
    thread_ = std::jthread([this, read = std::move(read), say = std::move(say), pace = std::move(pace), each, parts = std::move(parts),
                            programs = std::move(programs)](std::stop_token stop) {
        try {  // this thread is outside the host's guard: the game goes on without its readings
            Run(stop, read, say, pace, each, parts, programs);
        } catch (...) {
        }
    });
}

void MemoryWatch::Stop() {
    thread_ = {};  // asks it to stop and joins it
}

void MemoryWatch::Run(std::stop_token stop, const Read& read, const std::function<void(const std::string& line)>& say,
                      const std::function<std::uint64_t()>& pace, std::chrono::milliseconds each, const Parts& parts, const Programs& programs) {
    core::MemoryState state;
    std::mutex lock;
    std::condition_variable_any asleep;
    while (!stop.stop_requested()) {
        const auto began = GetTickCount64();
        if (const auto now = read()) {
            const auto news = state.See(*now);
            last_ = *now;
            over_ = state.over();
            at_ = began;
            if (state.over()) ++samples_over_;
            ++samples_;
            if (news && say) say(Line(news, *now, pace ? pace() : 0));
        }
        if (parts) SeeParts(parts, programs, pace ? pace() : 0, say);
        std::unique_lock wait(lock);
        asleep.wait_for(wait, stop, each, [] { return false; });
    }
}

void MemoryWatch::SeeParts(const Parts& parts, const Programs& programs, std::uint64_t pace, const std::function<void(const std::string& line)>& say) {
    const auto read = parts();
    const auto others = read ? std::optional(OthersOf(read->others())) : std::nullopt;
    game_part_ = read ? read->game : -1.f, others_part_ = others.value_or(-1.f), paging_part_ = read ? read->paging : -1.f;
    const bool crowded = crowd_.See(others, pace > 0);
    if (crowded) ++crowded_looks_;
    const auto tell_programs = [&] { if (programs && say) say("VR: the card's memory by program: " + programs()); };
    long_crowded_ = crowded ? long_crowded_ + 1 : 0;
    if (crowded_.exchange(crowded) == crowded) {
        if (long_crowded_ ? long_crowded_ % kTellsAgain == 0 : pace > 0 && others && !std::exchange(compared_, true)) tell_programs();
        return;
    }
    if (crowded) ++crowds_;
    const auto percent = [](float part) { return std::to_string(static_cast<int>(part * 100 + .5f)) + " %"; };
    const auto now = last_.load();
    if (say) say((crowded ? "VR: other programs keep the card busy, so the game's memory makes room: they draw " : "VR: the card is the game's again: other programs draw ") +
                 percent(*others) + " of the time (Windows' moving of memory " + percent(read->paging) + "), the game " + percent(read->game) + ", " + std::to_string(now.used) + " of " + std::to_string(now.budget) + " MB on the card, " +
                 std::to_string(pace) + " pairs/s");
    tell_programs();
}

std::optional<std::int64_t> MemoryWatch::Free(std::uint64_t* read_at) const {
    if (read_at) *read_at = at_;  // before last_: never claim a reading newer than these numbers
    const auto last = last_.load();
    return last.budget ? std::optional(static_cast<std::int64_t>(last.budget) - static_cast<std::int64_t>(last.used)) : std::nullopt;
}

std::string MemoryWatch::Json(std::uint64_t now_ms) const {
    const auto last = last_.load();
    const auto at = at_.load();
    return core::Json().Add("samples", samples_.load()).Add("samples_over", samples_over_.load()).Add("over_budget", over_.load())
        .Add("used_mb", last.used).Add("budget_mb", last.budget).Add("outside_mb", last.outside).Add("outside_budget_mb", last.outside_budget)
        .Raw("demoted_mb", last.demoted >= 0 ? std::to_string(last.demoted) : "null")
        .Add("age_ms", at && now_ms > at ? now_ms - at : 0)
        .Add("crowded", crowded_.load()).Add("crowds", crowds_.load()).Add("crowded_samples", crowded_looks_.load())
        .Add("game_draws_percent", game_part_ * 100).Add("others_draw_percent", others_part_ * 100).Add("paging_percent", paging_part_ * 100).Text();
}

}  // namespace ds2
