// What the game says to him in first person: its notices in the corner, and its words over the cargo after a scan.
// In the dark after a defeat it says nothing, and the mod does.
#pragma once

#include <cstdint>
#include <optional>

#include "core/notice_corner.h"
#include "core/sensor_words.h"
#include "decima/scanner.h"
#include "ds2/dark_sign.h"
#include "ds2/notice_watch.h"

namespace ds2 {

struct NewsView {
    core::NoticeCorner corner;
    core::SensorWords words;

    static std::optional<std::int32_t> Scans() {
        const auto sensor = decima::ReadScanner();
        return sensor ? std::optional(sensor->scans) : std::nullopt;
    }
};

}  // namespace ds2
