// Observe the display on the headset thread. A camera, a requested pair and a submitted
// stereo picture are three different events. Only the last one clears a reported issue.
#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

#include "core/stereo_issue.h"

namespace ds2 {

class StereoWatch {
public:
    enum class View { Inactive, Flat, Stereo };

    // Reopening OpenXR starts a fresh observation in the same game log, with any previous issue still pending.
    void Pause() { wait_ = {}; }

    // 'sample' is a monotonically increasing trial number in the mod's own view pair reply.
    // Reading the same refusal every 50 ms does not make it an independent observation.
    static std::uint64_t Sample(std::string_view reply) {
        constexpr std::string_view field = "\"sample\": ";
        const auto pos = reply.find(field);
        if (pos == reply.npos) return 0;
        const auto end = reply.data() + reply.size();
        std::uint64_t id = 0;
        const auto n = std::from_chars(reply.data() + pos + field.size(), end, id);
        return n.ec == std::errc{} && n.ptr != end && (*n.ptr == ',' || *n.ptr == '}') ? id : 0;
    }

    std::string Follow(std::uint64_t now, View view, std::uint64_t pictures,
                       std::string_view block, std::uint64_t sample, bool stopped) {
        if (view != View::Flat) {
            Pause();
            if (view == View::Stereo) {
                started_ = true;
                if (!reported_.empty()) {
                    reported_ = {};
                    return std::string(core::StereoIssue::kRecovered);
                }
            }
            return {};
        }
        if (!wait_.since || pictures < wait_.pictures || now < wait_.since) wait_ = {now, pictures};
        const auto ms = now - wait_.since;
        const auto code = core::StereoIssue::Block(block);
        bool confirmed = false;
        if (!code.empty() && sample > wait_.sample) {
            // A sample can still be in flight at the next poll. Only fresh results count.
            confirmed = code == wait_.code && now - wait_.last <= 500;
            wait_.code = code;
            wait_.sample = sample;
            wait_.last = now;
        }
        std::string_view reason;
        if (stopped && ms >= 2000) reason = "stalled";
        else if (confirmed && ms >= 4000 && pictures - wait_.pictures >= 8) reason = code;
        else if (ms >= 10000) reason = "waiting";
        // Keep the strongest evidence until recovery. Never repeat a warning at every poll.
        if (Priority(reason) <= Priority(reported_)) return {};
        reported_ = reason;
        const auto delay = static_cast<unsigned>(std::min<std::uint64_t>(ms, core::StereoIssue::kMaxMs));
        return core::StereoIssue{reason, delay, started_}.Line();
    }

private:
    static int Priority(std::string_view reason) {
        if (reason.empty()) return 0;
        if (reason == "waiting") return 1;
        if (reason == "stalled" || reason == "sample") return 2;
        return 3;
    }

    struct Wait {
        std::uint64_t since = 0, pictures = 0, last = 0, sample = 0;
        std::string_view code;
    } wait_;
    bool started_ = false;
    std::string_view reported_;
};

}  // namespace ds2
