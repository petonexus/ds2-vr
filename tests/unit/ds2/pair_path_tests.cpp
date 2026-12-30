#include "ds2/pair_path.h"
#include "ds2/dlss_frames.h"
#include "ds2/qpc.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace {

void Require(std::string_view got, std::string_view expected) {
    if (got.find(expected) != got.npos) return;
    std::fprintf(stderr, "missing %.*s in %.*s\n", static_cast<int>(expected.size()), expected.data(),
                 static_cast<int>(got.size()), got.data());
    std::exit(1);
}

using ds2::NativeLink;
using ds2::NewNativeDraw;
using ds2::PairPath;

PairPath::Picture Picture(std::uint64_t draw) {
    return {10, 4, draw, 70, 75, 6, 8, 8, 0, 1000, 20};
}

void EffectiveResolution() {
    const auto draw = NewNativeDraw(20);
    ds2::RecordNativeEvaluation({draw, 30, 40, 50, 60, NativeLink::TwoEyes, 992, 992, 1120, 1536, 1536, 1728});
    PairPath path;
    path.Reset(10);
    path.Take(Picture(draw.id));
    PairPath::Projection current{10, 4, 0, 1100, 90, true, false};
    current.copy = {{DXGI_FORMAT_R10G10B10A2_UNORM, 1536, 1728, render::SbsDecode::Srgb}, 1536, 1728, 2, 75};
    path.Finish(PairPath::Outcome::Stereo, current);
    Require(path.Report(), R"("dlss_input_left": 992)");
    Require(path.Report(), R"("dlss_input_right": 992)");
    Require(path.Report(), R"("dlss_input_height": 1120)");
    Require(path.Report(), R"("dlss_output_height": 1728)");
    Require(path.Report(), R"("transfer": "srgb_shader")");
    Require(path.Report(), R"("detail_percent": 75)");
    Require(path.Report(), R"("pixel_matched": true)");
    current.reused_image = true;
    current.display += 10;
    current.ended += 10;
    current.copy = {};
    path.Finish(PairPath::Outcome::Stereo, current);
    Require(path.Report(), R"("detail_percent": 75)");
    current.id++;
    current.display += 10;
    current.ended += 10;
    path.Finish(PairPath::Outcome::Stereo, current);
    Require(path.Report(), R"("eye_copy": null)");
    path.Reopen(112);
    Require(path.Report(), R"("dlss_input_left": 0)");
    Require(path.Report(), R"("eye_copy": null)");
}

void LastMeasuredInputs() {
    enum Case { Both, MissingRight, Refused };
    for (const auto mode : {Both, MissingRight, Refused}) {
        const bool refused = mode == Refused;
        const auto at = ds2::QpcTicks() - 100;
        const auto draw = NewNativeDraw(at);
        ds2::NativeEvaluation evaluation{draw, at + 1, at + 2, mode == MissingRight ? 0 : at + 3, at + 4};
        evaluation.link = ds2::MeasureDlssPair(evaluation, {0, 0, {1432, 1616}, {1792, 2016}},
                                                {1432, 1792, {1424, 1616}, {1792, 2016}}, refused);
        if (refused && (evaluation.link != NativeLink::NoInput || evaluation.input_left || evaluation.input_right)) std::exit(1);
        ds2::RecordNativeEvaluation(evaluation);
        PairPath path;
        path.Reset(at);
        auto picture = Picture(draw.id);
        picture.drawn_at = at;
        picture.present = at + 5;
        picture.taken = at + 6;
        path.Take(picture);
        Require(path.Report(), R"("measured_input": null)");
        PairPath::Projection current{10, 4, 0, 1100, at + 7, true, false};
        path.Finish(PairPath::Outcome::Stereo, current);
        if (mode != Both) {
            Require(path.Report(), R"("measured_input": null)");
            Require(path.Report(), R"("fresh_with_two_eye_calls": 0)");
            if (path.InputForPanel().present) std::exit(1);
            continue;
        }
        Require(path.Report(), R"("left": 1432)");
        Require(path.Report(), R"("right": 1424)");
        Require(path.Report(), R"("height": 1616)");
        const auto measured = path.InputForPanel();
        if (measured.present != picture.present || !measured.Current(at + 305, 100) ||
            measured.Current(at + 306, 100) || measured.Current(at + 4, 100) || measured.Current(at + 7, 0))
            std::exit(1);
        current.reused_image = true;
        ++current.display;
        ++current.ended;
        path.Finish(PairPath::Outcome::Stereo, current);
        Require(path.Report(), R"("left": 1432)");
        ++picture.id;
        ++picture.publication;
        path.Take(picture);  // XR asks for the last completed pair before this submission ends
        Require(path.Report(), R"("left": 1432)");
        path.Finish(PairPath::Outcome::Stereo, current);  // wrong publication
        Require(path.Report(), R"("measured_input": null)");
        path.Reopen(at + 10);
        Require(path.Report(), R"("measured_input": null)");
    }
}

void OneMeasuredInput() {
    enum Fault { None, Missing, Extra, WrongSide, Time, NoDimensions, NoInput, Epoch, Duplicate };
    for (const bool right : {false, true}) {
        for (const auto fault : {None, Missing, Extra, WrongSide, Time, NoDimensions, NoInput, Epoch, Duplicate}) {
            const auto at = ds2::QpcTicks() - 100;
            const auto draw = NewNativeDraw(at);
            const auto stamp = fault == Missing ? 0 : fault == Time ? at + 5 : at + 2;
            const int width = right ? 1792 : 1432, height = right ? 2016 : 1616;
            ds2::NativeEvaluation sample{draw, at + 1, right ? 0 : stamp, right ? stamp : 0, at + 4, NativeLink::OneEye,
                                         right ? 0 : width, right ? width : 0, height, right ? 0 : 1792, right ? 1792 : 0, 2016};
            if (fault == Extra) sample.left = sample.right = at + 2;
            if (fault == WrongSide) sample.left = right ? stamp : 0, sample.right = right ? 0 : stamp;
            if (fault == NoDimensions) sample.input_height = 0;
            if (fault == NoInput) sample.link = NativeLink::NoInput;
            ds2::RecordNativeEvaluation(sample);
            if (fault == Duplicate) ds2::RecordNativeEvaluation(sample);
            PairPath path;
            path.Reset(at);
            auto picture = Picture(draw.id);
            picture.drawn_at = at;
            picture.present = at + 6;
            picture.taken = at + 7;
            path.Take(picture);
            PairPath::Projection proposed{10, 4, 0, 1100, at + 8, true, false};
            if (fault == Epoch) ++proposed.epoch;
            path.Finish(PairPath::Outcome::Stereo, proposed);
            Require(path.Report(), R"("measured_input": null)");
            Require(path.Report(), R"("fresh_with_two_eye_calls": 0)");
            const auto result = path.InputForPanel();
            if (fault != None) {
                if (result.present) std::exit(1);
                Require(path.Report(), R"("measured_single": null)");
                continue;
            }
            Require(path.Report(), right ? R"("measured_single": {"eye": "right", "width": 1792, "height": 2016,)"
                                         : R"("measured_single": {"eye": "left", "width": 1432, "height": 1616,)");
            if (result.left != sample.input_left || result.right != sample.input_right || result.height != height ||
                result.present != picture.present || result.Current(at + 307, 100)) std::exit(1);
            proposed.reused_image = true;
            ++proposed.display;
            ++proposed.ended;
            path.Finish(PairPath::Outcome::Stereo, proposed);
            if (path.InputForPanel().present != picture.present) std::exit(1);
            ++picture.publication;
            ++picture.id;
            path.Take(picture);
            if (path.InputForPanel().present != at + 6) std::exit(1);
            path.Finish(PairPath::Outcome::Empty, {});
            Require(path.Report(), R"("measured_single": null)");
        }
    }
}

void StaleNative() {
    const auto draw = NewNativeDraw(20);
    ds2::RecordNativeEvaluation({draw, 30, 40, 50, 80, NativeLink::TwoEyes});
    PairPath path;
    path.Reset(10);
    path.Take(Picture(draw.id));
    path.Finish(PairPath::Outcome::Stereo, {10, 4, 0, 1100, 90, true, false});
    Require(path.Report(), R"("native": "out_of_order")");
    Require(path.Report(), R"("fresh_with_two_eye_calls": 0)");
}

void NativeTags() {
    const auto draw = NewNativeDraw(20);
    ds2::RecordNativeEvaluation({draw, 30, 0, 0, 65, NativeLink::Shared});
    PairPath path;
    path.Reset(10);
    path.Take(Picture(draw.id));
    path.Finish(PairPath::Outcome::Stereo, {10, 4, 0, 1100, 90, true, false});
    Require(path.Report(), R"("native": "shared")");
    Require(path.Report(), R"("fresh_with_two_eye_calls": 0)");
    ds2::RecordNativeEvaluation({draw, 32, 40, 50, 65, NativeLink::TwoEyes});
    path.Reset(10);
    path.Take(Picture(draw.id));
    path.Finish(PairPath::Outcome::Stereo, {10, 4, 0, 1100, 90, true, false});
    Require(path.Report(), R"("native": "duplicate")");
    for (int i = 0; i < 64; ++i) {
        ds2::RecordNativeEvaluation({NewNativeDraw(20), 30, 40, 50, 65, NativeLink::TwoEyes});
    }
    path.Reset(10);
    path.Take(Picture(draw.id));
    path.Finish(PairPath::Outcome::Stereo, {10, 4, 0, 1100, 90, true, false});
    Require(path.Report(), R"("native": "slot_advanced")");
}

// OFXR takes the vectors that DLSS was given last when the headset's image is released.
void Guides() {
    const auto evaluated = [](std::int64_t recorded) {
        const auto draw = NewNativeDraw(20);
        ds2::RecordNativeEvaluation({draw, 30, 40, 50, recorded, NativeLink::TwoEyes});
        return draw.id;
    };
    PairPath path;
    path.Reset(10);
    const auto first = evaluated(60);
    path.Released(first, 70, 100);
    path.Finish(PairPath::Outcome::Empty, {});
    Require(path.Report(), R"("guides": {"own": 1, "next": 0, "unsure": 0, "in_row": 0, "gaps": 0)");
    const auto second = evaluated(130), third = evaluated(155);
    path.Released(second, 150, 160);  // the next draw went to DLSS 5 before
    path.Finish(PairPath::Outcome::Empty, {});
    Require(path.Report(), R"("own": 1, "next": 1, "unsure": 0, "in_row": 1, "gaps": 0, "ahead_qpc": 5, "spare_qpc": 30, "spares": 1)");
    path.Released(third + 1, 200, 210);  // one draw never came
    path.Finish(PairPath::Outcome::Empty, {});
    Require(path.Report(), R"("gaps": 1)");
    const auto fourth = evaluated(220);
    evaluated(230);
    path.Released(fourth, 240, 250);  // recorded before the picture was shown: the estimate of its draw may be one off
    path.Released(0, 260, 270);
    path.Finish(PairPath::Outcome::Empty, {});
    Require(path.Report(), R"("unsure": 2)");
}

void Delivery() {
    const auto draw = NewNativeDraw(20);
    ds2::RecordNativeEvaluation({draw, 30, 40, 50, 65, NativeLink::TwoEyes});
    auto picture = Picture(draw.id);
    PairPath path;
    path.Reset(10);
    path.Take(picture);
    path.Finish(PairPath::Outcome::Failed, {10, 4, 0, 1100, 80, true, false});
    Require(path.Report(), R"("failed": 1)");
    Require(path.Report(), R"("fresh": 0)");
    path.Finish(PairPath::Outcome::Stereo, {11, 4, 0, 1100, 80, true, false});
    Require(path.Report(), R"("delivery": "incompatible")");
    path.Finish(PairPath::Outcome::Stereo, {10, 5, 0, 1100, 80, true, false});
    Require(path.Report(), R"("delivery": "incompatible")");
    path.Finish(PairPath::Outcome::Stereo, {10, 4, 0, 1100, 90, true, false});
    Require(path.Report(), R"("delivery": "fresh")");
    Require(path.Report(), R"("pose": "same_epoch")");
    Require(path.Report(), R"("fresh_with_two_eye_calls": 1)");
    Require(path.Report(), R"("fresh_with_two_eye_calls_and_pose": 1)");
    path.Finish(PairPath::Outcome::Stereo, {10, 4, 1, 1200, 95, true, true});
    Require(path.Report(), R"("pose": "wrong_epoch")");
    Require(path.Report(), R"("reused": 1)");
    path.Finish(PairPath::Outcome::Stereo, {10, 4, 1, 1100, 96, true, true});
    Require(path.Report(), R"("delivery": "incompatible")");

    picture.id = 100;
    picture.publication = 6;
    picture.draw = 0;
    picture.present = 100;
    picture.taken = 105;
    picture.sent_lease = 9;
    path.Take(picture);
    Require(path.Report(), R"("ring_publications_not_taken": 1)");
    path.Finish(PairPath::Outcome::Stereo, {100, 6, 0, 1300, 110, true, true});
    Require(path.Report(), R"("pose": "wrong_lease")");
    Require(path.Report(), R"("reused": 2)");
    path.Finish(PairPath::Outcome::Stereo, {100, 6, 0, 1400, 120, true, false});
    Require(path.Report(), R"("reused": 3)");
    Require(path.Report(), R"("fresh": 1)");

    path.Reopen(200);
    path.Take(picture);
    path.Finish(PairPath::Outcome::Stereo, {100, 6, 0, 800, 230, true, false});
    Require(path.Report(), R"("xr_session_generation": 2)");
    Require(path.Report(), R"("delivery": "incompatible")");
    Require(path.Report(), R"("fresh": 1)");

    picture.id = 105;
    picture.publication = 7;
    picture.present = 210;
    picture.taken = 215;
    picture.sent_lease = picture.drawn_lease;
    path.Take(picture);
    path.Finish(PairPath::Outcome::Stereo, {105, 7, 0, 1100, 230, true, false});
    Require(path.Report(), R"("pose": "prior_session")");
    picture.id = 106;
    picture.publication = 8;
    picture.present = 211;
    picture.drawn_at = 205;
    path.Take(picture);
    picture.source_display = 1400;
    path.Finish(PairPath::Outcome::Stereo, {106, 8, 0, 1200, 231, true, false});
    Require(path.Report(), R"("pose": "same_epoch")");
    picture.id = 107;
    picture.publication = 9;
    picture.present = 212;
    path.Take(picture);
    path.Finish(PairPath::Outcome::Stereo, {107, 9, 0, 1300, 232, true, false});
    Require(path.Report(), R"("pose": "invalid_time")");
    Require(path.Report(), R"("fresh_with_same_epoch_pose": 2)");
    Require(path.Report(), R"("fresh": 4)");
}

void TakeOrder() {
    PairPath path;
    path.Reset(10);
    auto picture = Picture(0);
    picture.flat = true;
    path.Take(picture);
    path.Finish(PairPath::Outcome::FlatOrFading, {10, 4, 0, 1100, 90, true, false});
    picture.id = 14;
    picture.publication = 8;
    picture.flat = false;
    path.Take(picture);
    path.Finish(PairPath::Outcome::Empty, {});
    Require(path.Report(), R"("takes_without_stereo_submission_before_replacement": 0)");
    picture.id = 13;
    picture.publication = 7;
    path.Take(picture);
    path.Finish(PairPath::Outcome::Stereo, {13, 7, 0, 1200, 95, true, false});
    Require(path.Report(), R"("delivery": "incompatible")");
    picture.id = 16;
    picture.publication = 10;
    path.Take(picture);
    Require(path.Report(), R"("ring_publications_not_taken": 4)");
    Require(path.Report(), R"("takes_without_stereo_submission_before_replacement": 1)");
}

void ObservationAtSubmission() {
    const auto draw = NewNativeDraw(20);
    ds2::RecordNativeEvaluation({draw, 30, 40, 50, 65, NativeLink::TwoEyes});
    PairPath path;
    path.Reset(10);
    path.Take(Picture(draw.id));
    ds2::RecordNativeEvaluation({draw, 30, 72, 74, 76, NativeLink::TwoEyes});
    path.Finish(PairPath::Outcome::Stereo, {10, 4, 0, 1100, 90, true, false});
    Require(path.Report(), R"("native": "duplicate")");
    Require(path.Report(), R"("fresh_with_two_eye_calls": 0)");
}

void InvalidFirstProjection() {
    const auto draw = NewNativeDraw(20);
    ds2::RecordNativeEvaluation({draw, 30, 40, 50, 65, NativeLink::TwoEyes});
    PairPath path;
    path.Reset(10);
    path.Take(Picture(draw.id));
    path.Finish(PairPath::Outcome::Stereo, {10, 4, 0, 0, 90, true, false});
    Require(path.Report(), R"("delivery": "incompatible")");
    path.Finish(PairPath::Outcome::Stereo, {10, 4, 0, 1100, 100, true, false});
    Require(path.Report(), R"("delivery": "reused")");
    Require(path.Report(), R"("fresh_with_two_eye_calls": 0)");

    auto next = Picture(0);
    next.id = 11;
    next.publication = 5;
    next.present = 69;
    path.Take(next);
    path.Finish(PairPath::Outcome::Stereo, {11, 5, 0, 1200, 110, true, false});
    Require(path.Report(), R"("delivery": "incompatible")");
}

}  // namespace

int main() {
    OneMeasuredInput();
    LastMeasuredInputs();
    EffectiveResolution();
    StaleNative();
    NativeTags();
    Guides();
    Delivery();
    TakeOrder();
    ObservationAtSubmission();
    InvalidFirstProjection();
}
