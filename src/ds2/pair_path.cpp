#include "ds2/pair_path.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <utility>

#include "core/json.h"
#include "ds2/qpc.h"

namespace ds2 {
namespace {

std::atomic<std::uint64_t> g_draw_id = 0;
std::mutex g_native_lock;
constexpr std::size_t kNativeSlots = 64;
std::array<NativeEvaluation, kNativeSlots> g_native;
std::array<std::atomic<std::uint64_t>, kNativeSlots> g_native_lost{};

std::string CopyReport(const render::SbsCopy& copy) {
    if (copy.views != 2 || !copy.width || !copy.height) return "null";
    const auto& source = copy.source;
    const bool srgb = source.view_format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
                      source.view_format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    const char* transfer = source.decode == render::SbsDecode::Pq2020 ? "pq_2020" :
                           source.decode == render::SbsDecode::Srgb ? "srgb_shader" :
                           srgb ? "srgb_hardware" : "linear";
    return core::Json().Add("transfer", transfer).Add("view_format", static_cast<unsigned>(source.view_format))
        .Add("source_width", source.eye_width).Add("source_height", source.height)
        .Add("width", copy.width).Add("height", copy.height).Add("pixel_matched", copy.PixelMatched())
        .Add("detail_percent", copy.detail_percent).Text();
}

}  // namespace

NativeDraw NewNativeDraw(std::int64_t at) {
    return {g_draw_id.fetch_add(1, std::memory_order_relaxed) + 1, at};
}

void RecordNativeEvaluation(const NativeEvaluation& eval) {
    if (!eval.draw.id) return;
    const auto index = eval.draw.id % g_native.size();
    const std::unique_lock lock(g_native_lock, std::try_to_lock);
    if (!lock) {
        auto& lost = g_native_lost[index];
        auto last = lost.load(std::memory_order_relaxed);
        while (last < eval.draw.id && !lost.compare_exchange_weak(last, eval.draw.id, std::memory_order_release,
                                                                 std::memory_order_relaxed)) {}
        return;
    }
    auto& stored = g_native[index];
    if (stored.draw.id < eval.draw.id) stored = eval;
    else if (stored.draw.id == eval.draw.id) stored.link = NativeLink::Duplicate;
}

NativeEvaluation FindNativeEvaluation(std::uint64_t draw, std::int64_t present) {
    if (!draw) return {.link = NativeLink::Missing};
    const auto index = draw % g_native.size();
    const std::unique_lock lock(g_native_lock, std::try_to_lock);
    if (!lock) return {.link = NativeLink::Busy};
    auto eval = g_native[index];
    const auto lost = g_native_lost[index].load(std::memory_order_acquire);
    if (lost == draw) return {.link = NativeLink::ObservationLost};
    if (eval.draw.id > draw || lost > draw) return {.link = NativeLink::SlotAdvanced};
    if (eval.draw.id != draw) return {.link = NativeLink::Missing};
    if (eval.link == NativeLink::Duplicate) return eval;
    const bool ordered = eval.draw.at > 0 && eval.draw.at <= eval.constants && eval.constants <= eval.recorded &&
                         eval.recorded <= present;
    const bool split_ordered = eval.constants <= eval.left && eval.left <= eval.right && eval.right <= eval.recorded;
    if (eval.link == NativeLink::OneEye) {
        const bool left = eval.left > 0 && !eval.right && eval.input_left > 0 && !eval.input_right;
        const bool right = eval.right > 0 && !eval.left && eval.input_right > 0 && !eval.input_left;
        const auto returned = left ? eval.left : eval.right;
        if ((!left && !right) || eval.input_height <= 0 || returned < eval.constants || returned > eval.recorded)
            eval.link = NativeLink::OutOfOrder;
    }
    if (!ordered || (eval.link == NativeLink::TwoEyes && !split_ordered)) eval.link = NativeLink::OutOfOrder;
    return eval;
}

std::int64_t EvaluatedAt(std::uint64_t draw) {
    const auto index = draw % g_native.size();
    const std::unique_lock lock(g_native_lock, std::try_to_lock);
    if (!lock || g_native_lost[index].load(std::memory_order_acquire) >= draw || g_native[index].draw.id > draw) return -1;
    return g_native[index].draw.id == draw ? g_native[index].recorded : 0;
}

void PairPath::Reset(std::int64_t since) {
    state_ = {};
    Reopen(since);
}

void PairPath::Reopen(std::int64_t since) {
    since_ = since;
    ++state_.session;
    state_.picture = {};
    state_.measured = {};
    state_.native = {};
    state_.projection = {};
    state_.outcome = Outcome::Pending;
    state_.pose = PoseLink::Missing;
    state_.delivery = Delivery::None;
    last_display_ = last_present_ = 0;
    last_projected_ = last_taken_ = last_id_ = 0;
    pending_ = ordered_take_ = false;
    Publish();
}

void PairPath::Take(const Picture& picture) {
    ++state_.takes;
    if (pending_) ++state_.replaced;
    ordered_take_ = picture.publication > last_taken_ && picture.id > last_id_;
    if (ordered_take_) {
        if (last_taken_) state_.untaken += picture.publication - last_taken_ - 1;
        last_taken_ = picture.publication;
        last_id_ = picture.id;
    }
    state_.picture = picture;
    if (picture.flat) state_.measured = {};
    state_.native = {};
    state_.projection = {};
    state_.outcome = Outcome::Pending;
    state_.pose = PoseLink::Missing;
    state_.delivery = Delivery::None;
    pending_ = ordered_take_ && !picture.flat;
    Publish();
}

PairPath::PoseLink PairPath::PoseAt(const Projection& project) const {
    const auto& picture = state_.picture;
    if (picture.drawn_at && picture.drawn_at < since_) return PoseLink::PriorSession;
    if (!project.tracked || !picture.pose || !picture.drawn_lease || !picture.sent_lease) return PoseLink::Missing;
    if (picture.drawn_lease != picture.sent_lease) return PoseLink::WrongLease;
    if (picture.source_epoch != project.epoch) return PoseLink::WrongEpoch;
    if (picture.drawn_at <= 0 || picture.drawn_at > picture.present) return PoseLink::InvalidTime;
    if (picture.source_display <= 0 || picture.source_display > project.display) return PoseLink::InvalidTime;
    return PoseLink::SameEpoch;
}

void PairPath::Finish(Outcome outcome, Projection project) {
    if (project.reused_image) {
        // No draw this time. The previous slider belongs only to the same released image.
        const auto& last = state_.projection;
        const bool same = project.id && last.id == project.id && last.publication == project.publication;
        project.copy = same ? last.copy : render::SbsCopy{};
    }
    state_.outcome = outcome;
    state_.measured = {};
    state_.projection = project;
    state_.pose = PoseLink::Missing;
    state_.delivery = Delivery::None;
    if (outcome == Outcome::Failed) ++state_.failed;
    if (outcome == Outcome::Empty) ++state_.empty;
    if (outcome == Outcome::FlatOrFading) ++state_.other;
    const auto& picture = state_.picture;
    if (outcome != Outcome::Stereo) {
        Publish();
        return;
    }
    const bool same_take = ordered_take_ && !picture.flat && project.id == picture.id &&
                           project.publication == picture.publication && picture.publication >= last_projected_;
    const bool same_publication = picture.publication == last_projected_;
    const bool reused = project.reused_image || same_publication;
    const bool host_ordered = picture.present > 0 && since_ <= picture.present && picture.present <= picture.taken &&
                              picture.taken <= project.ended && (same_publication ? picture.present >= last_present_ :
                                                                                   picture.present > last_present_);
    const bool display_ordered = project.display > last_display_;
    if (same_take) {
        // This image reached XR even when the clocks cannot support a fresh-pair observation.
        last_projected_ = picture.publication;
        if (host_ordered) last_present_ = picture.present;
        if (display_ordered) last_display_ = project.display;
        pending_ = false;
    }
    if (!same_take || !host_ordered || !display_ordered) {
        state_.delivery = Delivery::Incompatible;
        ++state_.incompatible;
    } else {
        state_.pose = PoseAt(project);
        if (reused) {
            state_.delivery = Delivery::Reused;
            ++state_.reused;
        } else {
            state_.delivery = Delivery::Fresh;
            ++state_.fresh;
            // Read once, at the fresh submission rather than at Take, so delays and intervening losses stay visible.
            state_.native = FindNativeEvaluation(picture.draw, picture.present);
            if (state_.native.draw.id && (picture.drawn_at < since_ || picture.drawn_at != state_.native.draw.at))
                state_.native.link = NativeLink::OutOfOrder;
            const bool two_eyes = state_.native.link == NativeLink::TwoEyes;
            const bool pose = state_.pose == PoseLink::SameEpoch;
            state_.two_eyes += two_eyes;
            state_.linked_pose += pose;
            state_.linked_both += two_eyes && pose;
        }
        const auto& native = state_.native;
        if ((native.link == NativeLink::TwoEyes && native.input_left > 0 && native.input_right > 0 && native.input_height > 0) ||
            (native.link == NativeLink::OneEye && state_.pose == PoseLink::SameEpoch))
            state_.measured = {native.input_left, native.input_right, native.input_height, picture.present};
    }
    Publish();
}

void PairPath::Released(std::uint64_t draw, std::int64_t present, std::int64_t now) {
    auto& guides = state_.guides;
    const auto last = std::exchange(guides.draw, draw);
    const auto at = std::exchange(guides.at, now);
    if (!draw) {
        ++guides.unsure;
        return;
    }
    if (last) ++(draw == last + 1 ? guides.in_row : guides.gaps);
    if (const auto own = EvaluatedAt(draw); last && draw == last + 1 && own > at) {
        guides.spare += static_cast<std::uint64_t>(own - at);  // how long the last release came before these vectors
        ++guides.spares;
    }
    const auto next = EvaluatedAt(draw + 1);
    // The picture's draw is an estimate by its age. Vectors recorded before the picture was shown would belong to it.
    if (next < 0 || (next && next <= present)) {
        ++guides.unsure;
    } else if (next) {
        ++guides.next;
        guides.ahead += static_cast<std::uint64_t>(std::max<std::int64_t>(0, now - next));
    } else {
        ++guides.own;
    }
}

void PairPath::Publish() {
    const std::unique_lock lock(snapshot_lock_, std::try_to_lock);
    if (lock) snapshot_ = state_;
}

std::string PairPath::Report() const {
    Snapshot sample;
    {
        const std::lock_guard lock(snapshot_lock_);
        sample = snapshot_;
    }
    static constexpr const char* kNative[]{"pending", "missing", "busy", "observation_lost", "slot_advanced", "duplicate",
                                          "out_of_order", "shared", "two_eyes", "one_eye", "no_input"};
    static constexpr const char* kPose[]{"missing", "prior_session", "wrong_lease", "wrong_epoch", "invalid_time", "same_epoch"};
    static constexpr const char* kDelivery[]{"none", "incompatible", "reused", "fresh"};
    static constexpr const char* kOutcome[]{"pending", "failed", "empty", "flat_or_fading", "stereo"};
    const auto& picture = sample.picture;
    const auto& native = sample.native;
    const auto& project = sample.projection;
    const auto& guides = sample.guides;
    auto last = core::Json().Add("id", picture.id).Add("publication", picture.publication)
        .Add("dlss_input_left", native.input_left).Add("dlss_input_right", native.input_right)
        .Add("dlss_input_height", native.input_height)
        .Add("dlss_output_left", native.output_left).Add("dlss_output_right", native.output_right)
        .Add("dlss_output_height", native.output_height)
        .Raw("eye_copy", sample.delivery == Delivery::Fresh || sample.delivery == Delivery::Reused
                         ? CopyReport(project.copy) : "null")
        .Add("selected_draw", picture.draw).Add("draw_qpc", picture.drawn_at).Add("native_draw_qpc", native.draw.at)
        .Add("constants_qpc", native.constants)
        .Add("left_call_return_qpc", native.left).Add("right_call_return_qpc", native.right)
        .Add("native_recorded_qpc", native.recorded).Add("present_qpc", picture.present).Add("take_qpc", picture.taken)
        .Add("pose_serial", picture.pose).Add("drawn_lease", picture.drawn_lease).Add("sent_lease", picture.sent_lease)
        .Add("source_epoch", picture.source_epoch).Add("submission_epoch", project.epoch)
        .Add("source_display_time", picture.source_display).Add("submission_display_time", project.display)
        .Add("end_frame_return_qpc", project.ended).Add("submission_ring_id", project.id)
        .Add("submission_publication", project.publication).Add("reused_image", project.reused_image)
        .Add("native", kNative[static_cast<int>(native.link)]).Add("pose", kPose[static_cast<int>(sample.pose)])
        .Add("delivery", kDelivery[static_cast<int>(sample.delivery)]).Add("outcome", kOutcome[static_cast<int>(sample.outcome)]);
    const auto& input = sample.measured;
    const bool current = input.Current(QpcTicks(), QpcFrequency());
    const bool single = (input.left > 0) != (input.right > 0);
    const auto measured = current && !single ?
        core::Json().Add("left", input.left).Add("right", input.right).Add("height", input.height).Add("present_qpc", input.present).Text() : "null";
    const auto one = current && single ?
        core::Json().Add("eye", input.left ? "left" : "right").Add("width", input.left ? input.left : input.right)
            .Add("height", input.height).Add("present_qpc", input.present).Text() : "null";
    return core::Json().Add("xr_session_generation", sample.session).Add("present_match", "camera_age_estimate")
        .Raw("measured_input", measured).Raw("measured_single", one)
        .Add("takes", sample.takes).Add("ring_publications_not_taken", sample.untaken)
        .Add("takes_without_stereo_submission_before_replacement", sample.replaced).Add("fresh", sample.fresh)
        .Add("reused", sample.reused).Add("incompatible", sample.incompatible).Add("failed", sample.failed)
        .Add("empty", sample.empty).Add("flat_or_fading", sample.other).Add("fresh_with_two_eye_calls", sample.two_eyes)
        .Add("fresh_with_same_epoch_pose", sample.linked_pose).Add("fresh_with_two_eye_calls_and_pose", sample.linked_both)
        .Raw("guides", core::Json().Add("own", guides.own).Add("next", guides.next).Add("unsure", guides.unsure)
            .Add("in_row", guides.in_row).Add("gaps", guides.gaps).Add("ahead_qpc", guides.ahead)
            .Add("spare_qpc", guides.spare).Add("spares", guides.spares).Text())
        .Raw("latest", last.Text()).Text();
}

}  // namespace ds2
