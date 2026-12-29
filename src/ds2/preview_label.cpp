#include <algorithm>

#include "ds2/placement_aim.h"

namespace ds2 {

std::optional<PreviewLabel> LabelOf(const decima::Placement& read) {
    const bool builder = read.tool >= 104 && read.tool <= 106, anchor = read.tool >= 109 && read.tool <= 111;
    if ((!builder && !anchor) || read.state != 4 || !read.preview || !read.visible || !read.position || !read.category ||
        read.category != read.preview_category) return {};
    const auto end = read.offers.begin() + read.count;
    if (std::none_of(read.offers.begin(), end, [&](const auto& row) {
            return row.id == read.project && row.category == read.category;
        })) return {};
    return PreviewLabel{read.category, {}, builder && read.count > 1, anchor, read.checks_weapon_readiness == false};
}

bool WouldBuild(const std::optional<decima::Placement>& read, decima::Gun tool) {
    return read && read->tool == tool.id && read->state == 4 && read->preview && read->visible && read->position &&
           read->category == read->preview_category && read->checks_weapon_readiness == true && !read->fire_queue;
}

std::optional<bool> LongLadder(const std::optional<decima::Placement>& read, decima::Gun tool) {
    if (!read || read->tool != tool.id || read->state != 4 || !read->preview || !read->visible ||
        read->category != read->preview_category || read->fire_queue || !read->ladder_variant) return {};
    return *read->ladder_variant == 1;
}

bool SameSweep(const core::Pose& used, const core::Pose& now) {
    constexpr core::Vec3 forward{0, 0, -1};
    return core::Length(used.position - now.position) <= .30f &&
           core::Dot(core::Rotate(used.orientation, forward), core::Rotate(now.orientation, forward)) >= .866f;
}

}  // namespace ds2
