// What the game wrote over the renderer's settings while a pair had them. Three pairs of a scene ended so in his test of
// 25 December 2026, and the log had only "the host did not confirm the renderer profile", not which setting it was.
#pragma once

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>

#include "decima/render_settings.h"

namespace ds2 {

class ProfileWatch {
public:
    static constexpr std::uint64_t kTold = 40;  // changes told in one game: one that comes with every picture would fill the log

    // With each picture of a run: the settings as the last one left them, as this one found them, and whether the pair goes on.
    void Look(const std::optional<decima::RenderSettings>& left, const std::optional<decima::RenderSettings>& found, bool goes_on) {
        if (!left || !found || (*left == *found && goes_on)) return;
        ++count_;
        if (count_ <= kTold) line_ = Describe(count_, *left, *found, goes_on);
    }
    // The newest change that was not told yet, or nothing.
    std::string Take() { return std::exchange(line_, {}); }
    std::uint64_t count() const { return count_; }

    static std::string Describe(std::uint64_t number, const decima::RenderSettings& left, const decima::RenderSettings& found, bool goes_on) {
        std::string what;
        const auto add = [&](const char* name, double before, double after) {
            if (before == after) return;
            char text[80];
            std::snprintf(text, sizeof text, "%s%s %g to %g", what.empty() ? "" : ", ", name, before, after);
            what += text;
        };
        add("anti-aliasing", left.antialiasing, found.antialiasing);
        add("dynamic resolution", left.dynamic_resolution, found.dynamic_resolution);
        add("scale", left.scale, found.scale);
        add("first view", left.modes[0], found.modes[0]);
        add("second view", left.modes[1], found.modes[1]);
        return "VR: renderer change #" + std::to_string(number) + " under a pair: " + (what.empty() ? "none, the host refused" : what) +
               (goes_on ? ", taken back" : ", the pair ended");
    }

private:
    std::uint64_t count_ = 0;
    std::string line_;
};

}  // namespace ds2
