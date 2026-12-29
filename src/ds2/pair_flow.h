// A bounded, explicitly armed experiment. Neither writer waits for the recorder.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "xr/frame_observation.h"

namespace ds2 {

struct FlowPicture {
    std::uint64_t id = 0, publication = 0;
};

struct FlowPublication {
    FlowPicture picture;
    std::int64_t present = 0, before = 0, after = 0;
    bool flat = false;
};

struct FlowRead {
    FlowPicture newest;
    std::int64_t before = 0, after = 0;
};

struct FlowTake {
    FlowPicture picture;
    std::int64_t at = 0;
};

enum class FlowLate { NotCalled, Guard, Empty, Same, LayerOrSize, Allocator, Bind, Taken };
enum class FlowEnd { Unattempted, Suppressed, Allocator, Failed, Empty, Flat, Stereo };

struct FlowFrame {
    FlowRead early, late;
    FlowTake early_take, late_take;
    xr::FrameObservation runtime;
    FlowPicture submitted;
    std::uint64_t epoch = 0, source_epoch = 0, lease = 0;
    std::int64_t display = 0;
    FlowLate reason = FlowLate::NotCalled;
    FlowEnd result = FlowEnd::Unattempted;
    bool tracked = false, reused = false;
};

class PairFlow {
public:
    PairFlow();
    ~PairFlow();
    std::uint64_t ticket() const { return active_.load(std::memory_order_relaxed); }
    void Invalidate();
    void Published(std::uint64_t ticket, const FlowPublication& row);
    void Finished(std::uint64_t ticket, const FlowFrame& row);
    std::string Command(std::string_view words, bool can_arm, std::int64_t qpc_hz);

private:
    struct Rows;
    template<class Row, class Buffer>
    void Append(std::uint64_t ticket, const Row& row, std::mutex& writer,
                std::atomic<std::uint64_t>& lost, Buffer Rows::* stream);
    std::mutex command_, game_, xr_;
    std::unique_ptr<Rows> rows_;
    std::atomic<std::uint64_t> active_ = 0, invalid_ = 0, overflow_ = 0, game_lost_ = 0, xr_lost_ = 0;
    std::uint64_t run_ = 0;
};

// The disabled path constructs neither an observation nor its timestamps.
class FlowFrameScope {
public:
    explicit FlowFrameScope(PairFlow& flow) : flow_(flow), ticket_(flow.ticket()) {
        if (ticket_) frame_.emplace();
    }
    ~FlowFrameScope() { if (frame_) flow_.Finished(ticket_, *frame_); }
    FlowFrameScope(const FlowFrameScope&) = delete;
    explicit operator bool() const { return frame_.has_value(); }
    FlowFrame* operator->() { return &*frame_; }

private:
    PairFlow& flow_;
    std::uint64_t ticket_;
    std::optional<FlowFrame> frame_;
};

}  // namespace ds2
