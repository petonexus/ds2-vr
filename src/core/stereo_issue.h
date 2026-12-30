// The headset, Player and optional support ZIP share this small, closed log vocabulary.
#pragma once

#include <charconv>
#include <string>
#include <string_view>

#include "core/fsr_stop.h"
#include "core/json.h"

namespace core {

struct StereoIssue {
    static constexpr std::string_view kRecovered = "stereo recovered";
    static constexpr std::string_view kSecondEye = "the second eye could not be prepared: VR shows the game on a screen";
    static constexpr unsigned kMaxMs = 86'400'000;
    std::string_view reason;  // static literals only, never a view into a log line
    unsigned ms = 0;
    bool returning = false, recovered = false;

    static constexpr std::string_view Block(std::string_view value) {
        for (std::string_view key : {"dynamic", "pico_scale", "input_scale", "profile", "viewport", "sample"})
            if (value == key) return key;
        return {};
    }

    static StereoIssue Parse(std::string_view line) {
        if (line == kSecondEye) return {"second_eye"};
        constexpr std::string_view start = "stereo issue start ", back = "stereo issue return ";
        const bool again = line.starts_with(back);
        if (!again && !line.starts_with(start)) return {};
        line.remove_prefix(again ? back.size() : start.size());
        const auto split = line.find(' ');
        if (split == line.npos) return {};
        const auto name = line.substr(0, split);
        const auto code = name == "waiting" ? "waiting" : name == "stalled" ? "stalled" : Block(name);
        line.remove_prefix(split + 1);
        if (code.empty() || line.empty() || line.front() == '0') return {};
        unsigned delay = 0;
        const auto end = line.data() + line.size();
        const auto read = std::from_chars(line.data(), end, delay);
        if (read.ec != std::errc{} || read.ptr != end || delay > kMaxMs) return {};
        return {code, delay, again};
    }

    std::string Line() const {
        if (reason == "second_eye") return std::string(kSecondEye);
        return (returning ? "stereo issue return " : "stereo issue start ") + std::string(reason) + " " + std::to_string(ms);
    }

    void Read(std::string_view line) {
        if (line == kRecovered) {
            if (!reason.empty()) recovered = true;
        } else if (reason != "second_eye" || recovered) {
            if (const auto next = Parse(line); !next.reason.empty()) *this = next;
        }
    }

    std::string Json() const {
        if (reason.empty()) return "null";
        return core::Json().Add("phase", returning ? "return" : "start").Add("reason", reason)
            .Add("ms", ms).Add("recovered", recovered).Text();
    }
};

struct StereoSession {
    // A new pair cannot tell whether each eye got its own DLSS evaluation.
    static constexpr std::string_view kSharedDlss = "both eyes share one DLSS: the game's picture has no room for an eye";
    StereoIssue pair;
    bool shared_dlss = false;
    std::string_view fsr_stop;

    void Read(std::string_view line) {
        if (!fsr_stop.empty()) return;
        fsr_stop = FsrStop::Parse(line);
        if (line == kSharedDlss) shared_dlss = true;
        else pair.Read(line);
    }

    std::string Json() const {
        if (!fsr_stop.empty())
            return core::Json().Add("phase", "fsr").Add("reason", fsr_stop).Add("ms", 0).Add("recovered", false).Text();
        if (!shared_dlss || (!pair.reason.empty() && !pair.recovered)) return pair.Json();
        return core::Json().Add("phase", "image").Add("reason", "shared_dlss").Add("ms", 0).Add("recovered", false).Text();
    }
};

}  // namespace core
