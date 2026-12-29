#include "decima/view_match.h"

#include <cstdio>
#include <limits>

namespace {
int failures = 0;
void Check(bool ok, const char* text) {
    if (ok) return;
    std::printf("FAIL: %s\n", text);
    ++failures;
}
}  // namespace

int main() {
    // Producer and consumer, run S085. Keep the measured float rounding in both projections.
    decima::ProducedCamera producer{};
    producer.viewport = {0, 0, 1720, 720};
    producer.camera.camera_to_projected = {1.0058222f, 0, 0, 0, 0, 1.00004f, 0, 1, 0, 0, 2.4027972f, 0, 0, -0.40000802f, 0, 0};
    producer.camera.world_to_projected = {
        0.07480078f, -0.98227614f, -0.41395423f, -0.9822368f, 1.003037f, 0.07325258f, 0.03087034f, 0.073249646f,
        9.367449e-10f, -0.17276543f, 2.3666692f, -0.17275852f, 3888.533f, 1240.021f, 234.69812f, 1240.3713f};
    decima::SourceView source{0, 1, producer.viewport, producer.camera};
    Check(decima::SameProjectedView(producer, source), "exact match");
    source.camera.camera_to_projected = {1.0058222f, 0, 0, 0, 0.0003633721f, 1.00004f, -0.00056584366f, 1, 0, 0, 2.4027972f, 0, 0, -0.40000802f, 0, 0};
    source.camera.world_to_projected = {
        0.07444386f, -0.98227614f, -0.41339844f, -0.9822368f, 1.0030636f, 0.07325258f, 0.030828893f, 0.073249646f,
        -0.000062774685f, -0.17276543f, 2.366767f, -0.17275852f, 3888.9836f, 1240.021f, 233.99626f, 1240.3713f};
    Check(decima::SameProjectedView(producer, source), "the same subpixel shift in both matrices");
    const auto reject = [&](auto change, const char* reason) {
        auto altered = source;
        change(altered);
        Check(!decima::SameProjectedView(producer, altered), reason);
    };
    reject([](auto& s) { s.camera.frustum.position[0] += 0.001; }, "different eye");
    reject([](auto& s) { s.camera.planes[2] += 0.00001f; }, "different plane");
    reject([](auto& s) { s.viewport[3] += 1; }, "different viewport");
    reject([](auto& s) { s.camera.world_to_projected[1] += 0.00001f; }, "changed depth");
    reject([](auto& s) { s.camera.camera_to_projected[0] *= 1.00001f; }, "changed zoom");
    reject([](auto& s) { s.camera.world_to_projected[14] += 0.01f; }, "projection mismatch");
    reject([](auto& s) { s.camera.camera_to_projected[6] = std::numeric_limits<float>::quiet_NaN(); },
           "non-finite offset");
    reject([](auto& s) { s.camera.world_to_projected[0] = std::numeric_limits<float>::infinity(); },
           "non-finite world transform");
    reject([&](auto& s) {
        const float dx = 1.01f / 1720;
        s.camera.camera_to_projected[4] = dx;
        for (int i = 0; i < 16; i += 4) {
            const auto& m = producer.camera.world_to_projected;
            s.camera.world_to_projected[i] = m[i] + dx * m[i + 3];
        }
    }, "beyond the half-pixel bound");

    decima::CameraState camera{};
    camera.frustum = {{}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 0.2f, 1000, 0.1f, -0.1f, -0.2f, 0.2f, 0};
    camera.plane_count = 6;
    for (std::size_t i = 0; i < camera.planes.size(); i += 4) camera.planes[i] = 1;
    Check(decima::ValidCamera(camera), "a finite perspective camera with six planes");
    const auto invalid = [&](auto change, const char* reason) {
        auto altered = camera;
        change(altered);
        Check(!decima::ValidCamera(altered), reason);
    };
    invalid([](auto& c) { c.plane_count = 5; }, "too few planes");
    invalid([](auto& c) { c.planes[8] = 0; }, "a plane without a normal");
    invalid([](auto& c) { c.frustum.left = c.frustum.right; }, "an empty lens");
    invalid([](auto& c) { c.frustum.projection_mode = 1; }, "not a perspective");
    invalid([](auto& c) { c.world_to_projected[3] = std::numeric_limits<float>::infinity(); }, "a non-finite transform");
    return failures ? 1 : 0;
}
