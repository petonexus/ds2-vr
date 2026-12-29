#include "ds2/hitch_log.h"

#include <windows.h>

#include <algorithm>
#include <utility>
#include <vector>

#include "core/json.h"
#include "ds2/qpc.h"

namespace ds2 {
namespace {

struct Refresh {
    std::atomic<std::int64_t> from{0}, to{0};  // `to` is zero while the other one changes
};
std::array<Refresh, 64> g_refreshes;  // the most seen in ten seconds is 12
std::atomic<std::uint32_t> g_next{0};

}  // namespace

void NoteCullRefresh(std::int64_t from, std::int64_t to) noexcept {
    auto& slot = g_refreshes[g_next.fetch_add(1) % g_refreshes.size()];
    slot.to = 0;
    slot.from = from;
    slot.to = to;
    auto& tally = HookTallies()[static_cast<std::size_t>(Timed::CullRefresh)];
    const auto spent = static_cast<std::uint64_t>(std::max<std::int64_t>(to - from, 0));
    ++tally.calls;
    tally.ticks += spent;
    for (auto longest = tally.longest.load(); spent > longest && !tally.longest.compare_exchange_weak(longest, spent);) {
    }
}

HitchLog::Activity HitchLog::Now() noexcept {
    Activity now;
    IO_COUNTERS io{};
    if (GetProcessIoCounters(GetCurrentProcess(), &io)) {
        now.reads = static_cast<std::int64_t>(io.ReadOperationCount);
        now.bytes = static_cast<std::int64_t>(io.ReadTransferCount);
    }
    FILETIME made{}, ended{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user)) {
        const auto whole = [](FILETIME t) { return static_cast<std::int64_t>(std::uint64_t{t.dwHighDateTime} << 32 | t.dwLowDateTime); };
        now.cpu = whole(kernel) + whole(user);
    }
    return now;
}

void HitchLog::Write(Slot& slot, const Values& values) noexcept {
    const auto turn = slot.turn.load(std::memory_order_relaxed);
    slot.turn.store(turn + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    for (std::size_t i = 0; i < Count; ++i) slot.values[i].store(values[i], std::memory_order_relaxed);
    slot.turn.store(turn + 2, std::memory_order_release);
}

bool HitchLog::Read(const Slot& slot, Values& values) noexcept {
    for (int attempt = 0; attempt < 8; ++attempt) {
        const auto turn = slot.turn.load(std::memory_order_acquire);
        for (std::size_t i = 0; i < Count; ++i) values[i] = slot.values[i].load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (!(turn & 1) && slot.turn.load(std::memory_order_relaxed) == turn) return true;
    }
    return false;
}

void HitchLog::Pair(bool follows, std::int64_t shown, std::int64_t from, std::int64_t to, std::uint64_t number) noexcept {
    const auto now = Now(), before = std::exchange(before_, now);
    auto step = std::exchange(step_, {});
    const auto earlier = std::exchange(untold_, {});
    if (!follows) return;
    if (shown < kShortest) {
        untold_ = step;
        return;
    }
    step.Merge(earlier);
    auto* least = &slots_[0];
    for (auto& slot : slots_) {
        if (slot.values[Shown].load(std::memory_order_relaxed) < least->values[Shown].load(std::memory_order_relaxed)) least = &slot;
    }
    if (shown <= least->values[Shown].load(std::memory_order_relaxed)) return;
    Values values{shown, from, to, 0, 0, 0, now.reads - before.reads, now.bytes - before.bytes, now.cpu - before.cpu,
                  static_cast<std::int64_t>(step.step), step.ticks, static_cast<std::int64_t>(number)};
    for (const auto& refresh : g_refreshes) {
        const auto end = refresh.to.load(), start = refresh.from.load();
        if (!end || refresh.to.load() != end) continue;
        const auto inside = std::min(end, to) - std::max(start, from);
        if (inside < 0) continue;
        ++values[Refreshes];
        values[RefreshTicks] += inside;
        values[LongestRefresh] = std::max(values[LongestRefresh], end - start);
    }
    Write(*least, values);
}

void HitchLog::Reset() noexcept {
    for (auto& slot : slots_) Write(slot, {});
    before_ = {};
    step_ = untold_ = {};
}

std::string HitchLog::Report(std::uint64_t now_ms) const {
    std::vector<Values> all;
    for (const auto& slot : slots_) {
        if (Values values; Read(slot, values) && values[Shown]) all.push_back(values);
    }
    std::sort(all.begin(), all.end(), [](const Values& a, const Values& b) { return a[Shown] > b[Shown]; });
    const double ms = 1e3 / static_cast<double>(QpcFrequency());
    const auto now = QpcTicks();
    std::string out = "[";
    for (const auto& v : all) {
        if (out.size() != 1) out += ", ";
        const auto ago = static_cast<std::int64_t>(static_cast<double>(now - v[To]) * ms);
        out += core::Json().Add("tick_ms", static_cast<std::int64_t>(now_ms) - ago).Add("pair_number", v[Number])
                   .Add("shown_gap_ms", static_cast<double>(v[Shown]) * 1e-6).Add("game_gap_ms", static_cast<double>(v[To] - v[From]) * ms)
                   .Add("refreshes", v[Refreshes]).Add("refresh_ms", static_cast<double>(v[RefreshTicks]) * ms)
                   .Add("longest_refresh_ms", static_cast<double>(v[LongestRefresh]) * ms)
                   .Add("reads", v[Reads]).Add("read_mb", static_cast<double>(v[ReadBytes]) / 1048576).Add("cpu_ms", static_cast<double>(v[Cpu]) * 1e-4)
                   .Add("step", core::FrameStepName(static_cast<core::FrameStep>(v[LongestOne]))).Add("step_ms", static_cast<double>(v[StepTicks]) * ms)
                   .Text();
    }
    return out + "]";
}

}  // namespace ds2
