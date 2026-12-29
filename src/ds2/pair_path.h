// Diagnostic identity from the native DLSS hooks to a successful OpenXR stereo submission.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>

#include "render/sbs_copy.h"

namespace ds2 {

struct NativeDraw {
    std::uint64_t id = 0;
    std::int64_t at = 0;
};

NativeDraw NewNativeDraw(std::int64_t at);

enum class NativeLink { Pending, Missing, Busy, ObservationLost, SlotAdvanced, Duplicate, OutOfOrder, Shared, TwoEyes, OneEye, NoInput };

struct NativeEvaluation {
    NativeDraw draw;
    std::int64_t constants = 0, left = 0, right = 0, recorded = 0;  // host QPC
    NativeLink link = NativeLink::Pending;
    std::int32_t input_left = 0, input_right = 0, input_height = 0;
    std::int32_t output_left = 0, output_right = 0, output_height = 0;
};

void RecordNativeEvaluation(const NativeEvaluation& evaluation);
NativeEvaluation FindNativeEvaluation(std::uint64_t draw, std::int64_t present);
// When DLSS had been given both eyes of this draw, host QPC. 0: not yet. -1: the observation was lost.
std::int64_t EvaluatedAt(std::uint64_t draw);

class PairPath {
public:
    // A handoff ID belongs to the loader; publication counts successful copies in the current picture ring.
    struct Picture {
        std::uint64_t id = 0, publication = 0, draw = 0;
        std::int64_t present = 0, taken = 0;
        std::uint64_t pose = 0, drawn_lease = 0, sent_lease = 0, source_epoch = 0;
        std::int64_t source_display = 0;  // OpenXR time, only for a named, tracked source
        std::int64_t drawn_at = 0;  // host QPC, even if this draw did not use DLSS
        bool flat = false;
    };
    struct Projection {
        std::uint64_t id = 0, publication = 0, epoch = 0;
        std::int64_t display = 0, ended = 0;  // OpenXR time and host QPC, respectively
        bool tracked = false, reused_image = false;
        render::SbsCopy copy{};
    };
    enum class Outcome { Pending, Failed, Empty, FlatOrFading, Stereo };

    // Last completed stereo submission, even between the next Take and Finish. A single drawn eye cannot supply both inputs.
    struct MeasuredInput {
        std::int32_t left = 0, right = 0, height = 0;
        std::int64_t present = 0;
        bool Current(std::int64_t now, std::int64_t hz) const {
            return present > 0 && now >= present && hz > 0 && now - present <= 3 * hz;
        }
    };
    // Only the submitting XR thread, before the next Finish. Other threads read the published snapshot through Report.
    MeasuredInput InputForPanel() const { return state_.measured; }

    void Reset(std::int64_t since);
    void Reopen(std::int64_t since);
    void Take(const Picture& picture);
    void Finish(Outcome outcome, Projection projection);
    // A frame generator that reads DLSS takes the vectors handed over last when the headset's image is released (READ in
    // OFXR-Bridge v0.5.1). This counts whether they were the picture's own or already those of the next draw.
    void Released(std::uint64_t draw, std::int64_t present, std::int64_t now);
    std::string Report() const;

private:
    enum class PoseLink { Missing, PriorSession, WrongLease, WrongEpoch, InvalidTime, SameEpoch };
    enum class Delivery { None, Incompatible, Reused, Fresh };
    struct Guides {
        std::uint64_t own = 0, next = 0, unsure = 0, in_row = 0, gaps = 0, ahead = 0, spare = 0, spares = 0;  // ahead, spare: QPC
        std::uint64_t draw = 0;
        std::int64_t at = 0;
    };
    struct Snapshot {
        Picture picture;
        Guides guides;
        NativeEvaluation native;
        MeasuredInput measured;
        Projection projection;
        Outcome outcome = Outcome::Pending;
        PoseLink pose = PoseLink::Missing;
        Delivery delivery = Delivery::None;
        std::uint64_t session = 0, takes = 0, untaken = 0, replaced = 0, fresh = 0, reused = 0,
                      incompatible = 0, failed = 0, empty = 0, other = 0, two_eyes = 0, linked_pose = 0, linked_both = 0;
    };

    void Publish();
    PoseLink PoseAt(const Projection& project) const;
    Snapshot state_;
    std::int64_t since_ = 0, last_display_ = 0, last_present_ = 0;
    std::uint64_t last_projected_ = 0, last_taken_ = 0, last_id_ = 0;
    bool pending_ = false, ordered_take_ = false;
    mutable std::mutex snapshot_lock_;
    Snapshot snapshot_;
};

}  // namespace ds2
