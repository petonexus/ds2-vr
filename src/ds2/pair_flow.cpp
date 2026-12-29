#include "ds2/pair_flow.h"

#include <algorithm>
#include <charconv>
#include <vector>

#include "core/json.h"

namespace ds2 {
namespace {

std::string Tuple(auto... values) {
    std::string out = "[";
    ((out += (out.size() == 1 ? "" : ",") + std::to_string(values)), ...);
    return out + "]";
}

std::string Read(const FlowRead& r) {
    return Tuple(r.before, r.after, r.newest.id, r.newest.publication);
}

std::string Take(const FlowTake& t) {
    return Tuple(t.at, t.picture.id, t.picture.publication);
}

std::string Text(const FlowPublication& row) {
    return Tuple(row.picture.id, row.picture.publication, row.present, row.before, row.after, row.flat);
}

std::string Text(const FlowFrame& row) {
    static constexpr const char* kLate[]{"not_called", "guard", "empty", "same", "layer_or_size", "allocator", "bind", "taken"};
    static constexpr const char* kEnd[]{"unattempted", "suppressed", "allocator", "failed", "empty", "flat", "stereo"};
    return core::Json().Raw("early", Read(row.early)).Raw("late", Read(row.late))
        .Raw("take_early", Take(row.early_take)).Raw("take_late", Take(row.late_take))
        .Raw("wait", Tuple(row.runtime.wait_in, row.runtime.wait_out, row.runtime.late_selection))
        .Raw("end", Tuple(row.runtime.end_in, row.runtime.end_out))
        .Raw("xr_results", Tuple(row.runtime.wait_result, row.runtime.begin_result, row.runtime.end_result))
        .Raw("submitted", Tuple(row.submitted.id, row.submitted.publication, row.display, row.epoch,
                                row.source_epoch, row.lease, row.tracked, row.reused))
        .Add("late_reason", kLate[static_cast<unsigned>(row.reason)]).Add("result", kEnd[static_cast<unsigned>(row.result)]).Text();
}

void Mark(std::atomic<std::uint64_t>& target, std::uint64_t ticket) {
    auto seen = target.load(std::memory_order_relaxed);
    while (seen < ticket && !target.compare_exchange_weak(seen, ticket, std::memory_order_relaxed)) {}
}

std::string Failure(const char* why) { return core::Json().Add("ok", false).Add("why", why).Text(); }

}  // namespace

struct PairFlow::Rows {
    std::vector<FlowPublication> publications;
    std::vector<FlowFrame> frames;
    explicit Rows(bool minute) {
        publications.reserve(minute ? 3300 : 1024);
        frames.reserve(minute ? 6400 : 1400);
    }
};

PairFlow::PairFlow() = default;
PairFlow::~PairFlow() = default;

void PairFlow::Invalidate() {
    auto current = active_.load();
    if (current) {
        Mark(invalid_, current);
        active_.compare_exchange_strong(current, 0);
    }
}

template<class Row, class Buffer>
void PairFlow::Append(std::uint64_t ticket, const Row& row, std::mutex& writer,
                      std::atomic<std::uint64_t>& lost, Buffer Rows::* stream) {
    if (!ticket || ticket != active_.load()) return;
    const std::unique_lock lock(writer, std::try_to_lock);
    if (!lock) {
        if (ticket == active_.load()) Mark(lost, ticket);
        return;
    }
    if (ticket != active_.load()) return;
    auto& events = rows_.get()->*stream;
    if (events.size() == events.capacity()) {
        Mark(overflow_, ticket);
        active_.compare_exchange_strong(ticket, 0);
        return;
    }
    events.push_back(row);
}

void PairFlow::Published(std::uint64_t ticket, const FlowPublication& row) {
    Append(ticket, row, game_, game_lost_, &Rows::publications);
}

void PairFlow::Finished(std::uint64_t ticket, const FlowFrame& row) {
    Append(ticket, row, xr_, xr_lost_, &Rows::frames);
}

std::string PairFlow::Command(std::string_view words, bool can_arm, std::int64_t qpc_hz) {
    const std::lock_guard command(command_);
    if (words == "start" || words == "start minute") {
        if (!can_arm || qpc_hz <= 0) return Failure("start the trace in active stereo");
        if (ticket()) return Failure("the trace is already running");
        auto fresh = std::make_unique<Rows>(words == "start minute");
        {
            const std::scoped_lock writers(game_, xr_);
            rows_ = std::move(fresh);
        }
        active_.store(++run_);
        return core::Json().Add("ok", true).Add("run", run_).Add("qpc_hz", qpc_hz).Text();
    }
    if (words == "stop") active_.store(0);
    if (ticket()) return Failure("stop the trace before reading");
    if (!rows_) return Failure("no trace has been armed");
    const std::scoped_lock writers(game_, xr_);
    auto reply = core::Json().Add("ok", true).Add("run", run_).Add("qpc_hz", qpc_hz)
        .Add("publications", rows_->publications.size()).Add("frames", rows_->frames.size())
        .Add("invalidated", invalid_.load() == run_).Add("overflow", overflow_.load() == run_)
        .Add("lost", game_lost_.load() == run_ || xr_lost_.load() == run_);
    if (words == "stop" || words.empty()) return reply.Text();
    const auto space = words.find(' ');
    if (space == words.npos) return Failure("use publications AFTER or frames AFTER");
    std::size_t after = 0;
    const auto parsed = std::from_chars(words.data() + space + 1, words.data() + words.size(), after);
    if (parsed.ec != std::errc{} || parsed.ptr != words.data() + words.size()) return Failure("invalid trace cursor");
    const auto page = [&](const auto& events) {
        if (after > events.size()) return Failure("trace cursor beyond the end");
        std::string json = "[";
        const auto end = after + std::min<std::size_t>(events.size() - after, 24);
        for (auto i = after; i < end; ++i) {
            if (i != after) json += ',';
            json += Text(events[i]);
        }
        return reply.Add("after", after).Add("next", end).Raw("rows", json + "]").Text();
    };
    if (words.substr(0, space) == "frames") return page(rows_->frames);
    if (words.substr(0, space) == "publications") return page(rows_->publications);
    return Failure("unknown trace stream");
}

}  // namespace ds2
