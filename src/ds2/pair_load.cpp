#include "ds2/pair_load.h"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <vector>

#include "core/json.h"

namespace ds2 {

bool SlowCore(unsigned processor) {
    static const auto slow = [] {
        std::array<bool, 64> found{};
        ULONG size = 0;
        GetSystemCpuSetInformation(nullptr, 0, &size, GetCurrentProcess(), 0);
        std::vector<std::byte> bytes(size);
        if (!size || !GetSystemCpuSetInformation(reinterpret_cast<SYSTEM_CPU_SET_INFORMATION*>(bytes.data()), size, &size, GetCurrentProcess(), 0)) return found;
        const auto each = [&](const auto& tell) {
            for (ULONG at = 0; at < size;) {
                const auto& set = *reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(bytes.data() + at);
                if (!set.Size) break;
                if (set.Type == CpuSetInformation && set.CpuSet.Group == 0 && set.CpuSet.LogicalProcessorIndex < found.size()) tell(set.CpuSet);
                at += set.Size;
            }
        };
        BYTE best = 0;
        each([&](const auto& set) { best = std::max(best, set.EfficiencyClass); });
        each([&](const auto& set) { found[set.LogicalProcessorIndex] = set.EfficiencyClass < best; });
        return found;
    }();
    return processor < slow.size() && slow[processor];
}

ThreadStamp ThreadStamp::Now() {
    ThreadStamp stamp{QpcTicks(), __rdtsc()};
    ULONG64 cycles = 0;
    if (!QueryThreadCycleTime(GetCurrentThread(), &cycles)) return stamp;
    stamp.cycles = cycles, stamp.thread = GetCurrentThreadId(), stamp.processor = GetCurrentProcessorNumber();
    return stamp;
}

std::optional<std::uint64_t> ThreadStamp::CpuMicrosSince(const ThreadStamp& before) const {
    if (!thread || thread != before.thread || at <= before.at || clock <= before.clock || cycles < before.cycles) return {};
    // Windows counts a thread's cycles on the processor's constant clock, whose rate the two stamps give.
    const double us = 1e6 / static_cast<double>(QpcFrequency());
    return static_cast<std::uint64_t>(static_cast<double>(cycles - before.cycles) * static_cast<double>(at - before.at) * us /
                                      static_cast<double>(clock - before.clock));
}

void PairLoad::Camera(const ThreadStamp& stamp) {
    if (const auto question = question_.load(); question != answered_) {
        answered_ = question;
        ++asked_;
        if (fence_.load()->GetCompletedValue() < question) ++busy_;
    }
    const auto [now, clock, cycles, thread, processor] = stamp;
    if (!thread) return;
    const double us = 1e6 / static_cast<double>(QpcFrequency());
    if (thread != thread_) {
        if (thread_) ++moved_;
    } else if (const auto spent = stamp.CpuMicrosSince({at_, clock_, cycles_, thread})) {
        cpu_us_ += *spent;
        if (const auto shown = shown_at_.load(); shown > at_ && now > shown) rest_us_ += static_cast<std::uint64_t>(static_cast<double>(now - shown) * us);
        ++pairs_;
        if (SlowCore(processor)) ++slow_;
    }
    thread_ = thread, cycles_ = cycles, clock_ = clock, at_ = now;
}

void PairLoad::Finished(std::int64_t drawn, std::int64_t now) {
    const std::lock_guard lock(lock_);
    for (std::uint64_t back = 1; back <= std::min<std::uint64_t>(count_, 8); ++back) {
        auto& pair = last_[(count_ - back) % kPairs];
        if (pair.drawn != drawn) continue;
        if (!pair.finished) pair.finished = now;
        return;
    }
}

std::uint64_t PairLoad::Seen(std::int64_t present, std::int64_t display, std::int64_t previous) {
    const std::lock_guard lock(lock_);
    for (std::uint64_t back = 1; back <= std::min<std::uint64_t>(count_, 8); ++back) {
        auto& pair = last_[(count_ - back) % kPairs];
        if (pair.present != present) continue;
        const auto number = count_ - back + 1;
        if (!pair.seen) {
            pair.seen = display;
            pair.previous = previous && previous == seen_present_ ? seen_number_ : 0;
            seen_present_ = present;
            seen_number_ = number;
        }
        return number;
    }
    return 0;
}

void PairLoad::Shown(unsigned behind, ID3D12CommandQueue* queue, std::int64_t drawn, std::int64_t present, std::int64_t now) {
    shown_at_ = now;
    showing_ = GetCurrentThreadId();
    if (drawn > 0) {
        const std::lock_guard lock(lock_);
        last_[count_++ % kPairs] = {drawn, present};
    }
    ++behind_[std::min<std::size_t>(behind, behind_.size() - 1)];
    if (!queue) return;
    if (!queue_) {
        queue_ = queue;  // one try: a failure leaves this measure out
        ID3D12Device* device = nullptr;
        ID3D12Fence* fence = nullptr;
        if (FAILED(queue->GetDevice(IID_PPV_ARGS(&device)))) return;
        if (SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) fence_ = fence;
        device->Release();
    }
    if (auto* fence = fence_.load(); fence && queue == queue_ && SUCCEEDED(queue->Signal(fence, question_ + 1))) ++question_;
}

PairLoad::Newest PairLoad::Last() const {
    const std::lock_guard lock(lock_);
    if (count_ < 2) return {count_};
    return {count_, static_cast<double>(last_[(count_ - 1) % kPairs].drawn - last_[(count_ - 2) % kPairs].drawn) / static_cast<double>(QpcFrequency())};
}

std::string PairLoad::Json(bool clocks) const {
    std::string behind = "[";
    std::array<Pair, kPairs> last;
    std::uint64_t count = 0;
    {
        const std::lock_guard lock(lock_);
        last = last_, count = count_;
    }
    // Each pair in microseconds: from the camera before to its own, and from its own camera to the present, to the card being done
    // and to the refresh that first showed it. 0: not yet, or not measured in this mode.
    const double us = 1e6 / static_cast<double>(QpcFrequency());
    const auto since = [&](std::int64_t ticks, std::int64_t from) {
        return std::to_string(ticks ? static_cast<std::int64_t>(static_cast<double>(ticks - from) * us) : 0);
    };
    std::string rows = "[", draws = "[";
    core::Json links;  // only exceptions: most pairs follow the preceding one
    std::int64_t before = 0;
    for (auto i = count - std::min<std::uint64_t>(count, kPairs); i < count; ++i) {
        const auto& pair = last[i % kPairs];
        if (clocks) draws += (draws.size() > 1 ? "," : "") + std::to_string(pair.drawn);
        if (pair.seen && pair.previous != i) links.Add(std::to_string(i + 1), pair.previous);
        const auto seen = pair.seen ? pair.seen / 1000 - static_cast<std::int64_t>(static_cast<double>(pair.drawn) * us) : 0;
        rows += (rows.size() > 1 ? ",[" : "[") + (before ? since(pair.drawn, before) : "0") + "," + since(pair.present, pair.drawn) + "," +
                since(pair.finished, pair.drawn) + "," + std::to_string(seen) + "]";
        before = pair.drawn;
    }
    for (const auto& deep : behind_) behind += (behind.size() > 1 ? "," : "") + std::to_string(deep.load());
    core::Json report;
    if (clocks) report.Raw("draw_qpc", draws + "]");
    return report.Add("pairs", pairs_.load()).Add("camera_cpu_us", cpu_us_.load()).Add("camera_on_slow_core", slow_.load())
        .Add("camera_thread_moved", moved_.load()).Add("present_to_camera_us", rest_us_.load())
        .Add("cameras_after_a_pair", asked_.load()).Add("card_busy_at_camera", busy_.load()).Raw("card_behind", behind + "]")
        .Add("last_pair", count).Raw("last_pairs", rows + "]").Raw("display_links", links.Text()).Text();
}

PairLoad& GamePairLoad() {
    static PairLoad load;
    return load;
}

}  // namespace ds2
