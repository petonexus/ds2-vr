#include "ds2/cargo_trace_text.h"

#include <cstdio>

#include "core/json.h"

namespace ds2 {

std::string CargoTraceReply(const CargoTraceHead& head, std::span<const CargoTraceSample> samples,
                            const std::optional<CargoThrow>& release) {
    const auto xyz = [](double x, double y, double z) {
        char text[96];
        std::snprintf(text, sizeof text, "[%.17g,%.17g,%.17g]", x, y, z);
        return std::string(text);
    };
    const auto vec = [](core::Vec3 v) {
        char text[64];
        std::snprintf(text, sizeof text, "[%.9g,%.9g,%.9g]", v.x, v.y, v.z);
        return std::string(text);
    };
    std::string rows = "[";
    for (const auto& [tick, us, frame] : samples) {
        auto row = core::Json().Add("tick", tick).Add("time_us", us).Add("piece_id", head.identity);
        if (frame) {
            const auto& [x, y, z] = frame->world.position;
            row.Add("phase", frame->held ? "held" : "world").Raw("position", xyz(x, y, z))
                .Raw("axes", "[" + vec(frame->world.right) + "," + vec(frame->world.forward) + "," + vec(frame->world.up) + "]");
        } else row.Raw("phase", "null");
        if (rows.size() > 1) rows += ',';
        rows += row.Text();
    }
    auto out = core::Json().Add("ok", true).Add("piece_id", head.identity).Add("capture", head.capture)
        .Add("offset", head.offset).Add("total", head.total).Add("read_at", head.read_at)
        .Raw("samples", rows + ']').Raw("native_physics", CargoMotionProbeReport(head.capture));
    if (release) out.Add("release_tick", head.released_at).Raw("velocity", vec(release->velocity)).Raw("wrist_spin", vec(release->spin));
    return out.Text();
}

}  // namespace ds2
