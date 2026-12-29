#include "ds2/view_report.h"

#include <windows.h>

#include "core/json.h"

namespace ds2::views {

std::optional<bool> MatchesOutput(const Construction& sample) {
    if (sample.builder_calls != 1 || !sample.built || !sample.produced) return {};
    return *sample.built == sample.produced->camera;
}

namespace {
std::string DescribeBasis(const decima::ViewFrustum& view) {
    return core::Json().Raw("right", Numbers(view.axis_right)).Raw("forward", Numbers(view.axis_forward))
                       .Raw("up", Numbers(view.axis_up)).Text();
}

std::string DescribeFrustum(const decima::ViewFrustum& view) {
    return core::Json().Add("near", view.near_plane).Add("far", view.far_plane)
                       .Add("top", view.top).Add("bottom", view.bottom).Add("left", view.left).Add("right", view.right)
                       .Add("projection_mode", view.projection_mode).Text();
}

std::string DescribePoseAndFrustum(const decima::ViewFrustum& view) {
    return core::Json().Raw("position", Numbers(view.position)).Raw("basis", DescribeBasis(view))
                       .Raw("frustum", DescribeFrustum(view)).Text();
}

core::Json& CameraFields(core::Json& out, const decima::CameraState& camera) {
    return out.Add("plane_count", camera.plane_count).Raw("planes", Numbers(camera.planes))
        .Raw("camera_to_projected", Numbers(camera.camera_to_projected))
        .Raw("world_to_projected", Numbers(camera.world_to_projected));
}

}  // namespace

std::string Describe(const Observation& observation) {
    core::Json out;
    out.Add("thread", observation.thread).Add("qpc_ticks", observation.tick);
    if (!observation.views) return out.Raw("view_count", "null").Raw("record", "null").Text();
    const auto& views = *observation.views;
    out.Add("view_count", views.count).Add("set_size", views.size).Add("set_flags", views.flags);
    if (!views.view) return out.Raw("record", "null").Text();

    const auto& view = *views.view;
    const auto& f = view.camera.frustum;
    core::Json record;
    record.Add("index", view.index).Add("flags", view.flags)
          .Raw("viewport", Numbers(view.viewport)).Raw("position", Numbers(f.position))
          .Raw("basis", DescribeBasis(f)).Raw("frustum", DescribeFrustum(f));
    return out.Raw("record", CameraFields(record, view.camera).Text()).Text();
}

std::string DescribeCamera(const decima::CameraState& camera) {
    core::Json out;
    out.Raw("view", DescribePoseAndFrustum(camera.frustum));
    return CameraFields(out, camera).Text();
}

std::string Describe(const Construction& sample) {
    core::Json out;
    out.Add("producer_index", sample.producer_index).Add("thread", sample.thread).Add("qpc_ticks", sample.tick)
       .Add("builder_calls", sample.builder_calls).Add("builder_succeeded", sample.builder_succeeded)
       .Add("head_pulse", sample.pulse)
       .Raw("input", sample.input ? DescribePoseAndFrustum(*sample.input) : "null")
       .Raw("built", sample.built ? DescribeCamera(*sample.built) : "null");
    if (sample.produced) {
        out.Raw("viewport", Numbers(sample.produced->viewport)).Raw("produced", DescribeCamera(sample.produced->camera));
    } else {
        out.Raw("produced", "null");
    }
    const auto match = MatchesOutput(sample);
    if (match) out.Add("matches_output", *match);
    else out.Raw("matches_output", "null");
    return out.Text();
}

std::string Describe(const Report& report, bool armed) {
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    return core::Json().Add("ok", true).Add("armed", armed).Add("calls", report.calls)
                      .Add("single_views", report.single_views).Add("multiple_views", report.multiple_views)
                      .Add("read_failures", report.read_failures).Add("qpc_frequency", frequency.QuadPart)
                      .Raw("last", report.last ? Describe(*report.last) : "null").Text();
}

std::string Describe(const BuildReport& report, bool armed) {
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    return core::Json().Add("ok", true).Add("armed", armed).Add("producers", report.producers)
                       .Add("matched", report.matched).Add("replaced", report.replaced).Add("unpaired", report.unpaired)
                       .Add("qpc_frequency", frequency.QuadPart)
                       .Raw("last", report.last ? Describe(*report.last) : "null").Text();
}

std::string DescribeEye(const std::optional<decima::ProducedCamera>& eye) {
    if (!eye) return "null";
    return core::Json().Raw("viewport", Numbers(eye->viewport)).Raw("camera", DescribeCamera(eye->camera)).Text();
}

std::string DescribeSettings(const std::optional<decima::RenderSettings>& settings) {
    if (!settings) return "null";
    return core::Json().Add("aa", settings->antialiasing).Add("dynamic", settings->dynamic_resolution)
        .Add("scale", settings->scale).Raw("modes", Numbers(settings->modes)).Text();
}

std::string DescribeOutput(const std::optional<decima::RenderOutput>& output) {
    if (!output) return "null";
    const auto eye = [](const decima::ArenaEye& value) {
        return core::Json().Add("selector", value.selector).Raw("translation", Numbers(value.translation))
            .Raw("origin", Numbers(value.origin)).Raw("matrix", Numbers(value.matrix)).Text();
    };
    return core::Json().Add("count", output->count).Add("mode", output->mode)
        .Raw("eyes", output->count == 2 ? "[" + eye(output->eyes[0]) + "," + eye(output->eyes[1]) + "]" : "null")
        .Add("requested", output->requested).Add("mip_bias", output->mip_bias).Raw("sizes", Numbers(output->sizes))
        .Raw("first", Numbers(output->first)).Raw("second", Numbers(output->second)).Text();
}

}  // namespace ds2::views
