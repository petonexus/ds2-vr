// Only the static development host can attempt this DS2 renderer transaction.
#pragma once
#include <algorithm>
#include "decima/stereo_sites.h"

namespace decima::stereo {

enum class TrialResult { Original, Paired, Unsafe };

// All edits belong to the secondary lighting and post-processing paths of the recognized executable.
template <typename Pages>
TrialResult PrepareTrial(std::span<std::uint8_t> image, Pages& pages) noexcept {
    if (!CheckRenderTrial(image)) return TrialResult::Original;
    if (!pages.Open() || !QualityMatches(image, false)) {
        return pages.Close() ? TrialResult::Original : TrialResult::Unsafe;
    }
    const auto apply = [&](bool both) {
        for (const auto& entry : kAdjustments) {
            const auto& quality = both ? entry.replacement : entry.original;
            std::copy_n(quality.begin(), entry.size, image.data() + entry.signature_rva + entry.offset);
        }
        return QualityMatches(image, both) && pages.Flush();
    };
    auto result = TrialResult::Paired;
    if (!apply(true)) result = apply(false) ? TrialResult::Original : TrialResult::Unsafe;
    return pages.Close() ? result : TrialResult::Unsafe;
}

}  // namespace decima::stereo
