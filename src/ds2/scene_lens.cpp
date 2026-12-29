#include "ds2/scene_lens.h"

#include <algorithm>
#include <charconv>

namespace ds2 {

float SubjectOf(const std::optional<std::array<float, 2>>& focus) {
    const bool sense = focus && (*focus)[0] >= SceneView::kNearest && (*focus)[0] <= SceneView::kFarthest && (*focus)[1] >= (*focus)[0];
    return sense ? (*focus)[0] : SceneView::kSubject;
}

EyeLens SceneLens(const decima::ViewFrustum& camera, const SceneView& view) {
    const float plane = camera.near_plane;
    const core::Frustum whole{camera.left / plane, camera.right / plane, camera.bottom / plane, camera.top / plane};
    const float frame = (whole.right - whole.left) * view.subject;  // metres that the shot shows where the subject is
    EyeLens lens;
    lens.separation = view.eyes * std::min(1.0f, frame / view.width);
    // The left eye stands to the left, and looks past the middle of the frame to the right.
    const float aside = lens.separation / 2 / view.subject;
    lens.fields = {{{whole.left + aside, whole.right + aside, whole.down, whole.up},
                    {whole.left - aside, whole.right - aside, whole.down, whole.up}}};
    lens.own_near = true;
    return lens;
}

std::optional<SceneRequest> ParseSceneRequest(std::string_view arguments, std::uint64_t most) {
    SceneRequest request;
    if (arguments == "kept") return SceneRequest{.way = SceneWay::Around, .kept = true};
    const auto* end = arguments.data() + arguments.size();
    const auto ms = std::from_chars(arguments.data(), end, request.duration_ms);
    if (ms.ec != std::errc{} || !request.duration_ms || request.duration_ms > most) return {};
    std::string_view rest(ms.ptr, end);
    if (constexpr std::string_view kAround = " around"; rest.starts_with(kAround)) {
        request.way = SceneWay::Around;
        rest.remove_prefix(kAround.size());
    }
    if (rest.empty()) return request;
    const auto subject = rest.front() == ' ' ? std::from_chars(rest.data() + 1, end, request.subject) : std::from_chars_result{rest.data(), std::errc::invalid_argument};
    if (subject.ec != std::errc{} || subject.ptr != end ||
        !(request.subject >= SceneView::kNearest && request.subject <= SceneView::kFarthest)) return {};
    return request;
}

}  // namespace ds2
