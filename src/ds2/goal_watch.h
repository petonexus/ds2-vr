#pragma once

#include <atomic>
#include <cstdint>
#include <string>

#include "core/json.h"
#include "decima/mission_goal.h"

namespace ds2 {

inline const char* GoalStatus(decima::GoalState state) {
    using enum decima::GoalState;
    switch (state) {
        case Tables: return "tables";
        case System: return "system";
        case Database: return "database";
        case Missing: return "none";
        case Resource: return "resource";
        case Translation: return "translation";
        case Changed: return "changed";
        case Ready: return "ready";
        default: return "off";
    }
}

inline const char* StepStatus(decima::StepState state) {
    using enum decima::StepState;
    switch (state) {
        case Tables: return "tables";
        case Store: return "store";
        case None: return "no mission";
        case Hidden: return "no visible task";
        case Aside: return "not in the menu";
        case Task: return "unknown task";
        case Text: return "text";
        case Changed: return "changed";
        case Ready: return "ready";
        default: return "not asked";  // not "off", which a reader of the status takes for the whole session
    }
}

// The last search for the current mission's next step, for the status. It stays after the wrist is lowered, with its age, so that
// a report asked for a moment later still names the reason. Counts and states only, never the game's text.
class StepWatch {
public:
    void Note(const decima::MissionStep& step, std::uint64_t now) {
        step_.store(step, std::memory_order_relaxed);
        at_.store(now, std::memory_order_release);
    }
    std::string Json(std::uint64_t now) const {
        const auto at = at_.load(std::memory_order_acquire);
        const auto step = step_.load(std::memory_order_relaxed);
        core::Json json;
        json.Add("source", "current mission task").Add("state", StepStatus(step.state));
        if (at && now >= at) json.Add("age_ms", now - at);
        return json.Add("type", static_cast<unsigned>(step.type)).Add("missions", static_cast<unsigned>(step.missions))
            .Add("tasks", static_cast<unsigned>(step.tasks)).Add("pending", static_cast<unsigned>(step.pending))
            .Add("authored", static_cast<unsigned>(step.authored)).Add("unreadable", static_cast<unsigned>(step.unreadable))
            .Add("reads", static_cast<unsigned>(step.reads)).Text();
    }

private:
    std::atomic<decima::MissionStep> step_{};
    std::atomic<std::uint64_t> at_ = 0;
};

inline StepWatch& LastStep() {
    static StepWatch watch;
    return watch;
}

class GoalWatch {
public:
    // Read the map independently of the HUD image and of the current order page.
    std::string_view Follow(std::uint64_t now, const void* player, bool visible, auto read) {
        if (!player || !visible) {
            if (player_) *this = {};
        } else if (player_ != player || now < at_ || now - at_ >= 100) {
            player_ = player;
            at_ = now;
            sample_ = read();
        }
        return sample_.Text();
    }
    decima::GoalState state() const { return sample_.state; }

private:
    const void* player_ = nullptr;
    std::uint64_t at_ = 0;
    decima::MissionGoal sample_{};
};

}  // namespace ds2
