#include "ds2/goal_watch.h"

#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool test, const char* why) {
    if (test) return;
    std::fprintf(stderr, "goal watch: %s\n", why);
    std::exit(1);
}
}  // namespace

int main() {
    int player = 0, second = 1, reads = 0;
    ds2::GoalWatch watch;
    decima::MissionGoal result{decima::GoalState::Ready};
    result.bytes[0] = 'A';
    auto read = [&] { ++reads; return result; };
    const auto text = [&](std::uint64_t now, const void* actor, bool visible = true) {
        return watch.Follow(now, actor, visible, read);
    };
    Check(text(100, nullptr).empty() && text(100, &player, false).empty() && !reads, "no read when the list is closed");
    Check(text(100, &player) == "A" && reads == 1, "the map goal is independent of the native HUD image");
    Check(text(199, &player) == "A" && reads == 1, "bounded reads while the wrist remains still");
    result.bytes[0] = 'B';
    Check(text(200, &player) == "B" && reads == 2, "changing objective replaces the previous message");
    result = {decima::GoalState::Changed};
    Check(text(300, &player).empty() && reads == 3, "interrupted lookup cannot retain a previous objective");
    Check(ds2::GoalStatus(watch.state()) == std::string_view("changed"), "report the reason without any game text");
    result = {decima::GoalState::Ready};
    result.bytes[0] = 'C';
    Check(text(301, &second) == "C" && reads == 4, "a new actor forces a new sample");
    Check(text(302, &second) == "C" && reads == 4, "changing pages does not reread the same goal");
    Check(text(303, &second, false).empty() && reads == 4, "the loupe releases the goal cache");
    Check(text(304, &second) == "C" && reads == 5, "returning to the list reads the goal anew");
    Check(text(299, &second) == "C" && reads == 6, "a backwards clock discards the old value");
    Check(text(310, nullptr).empty() && watch.state() == decima::GoalState::Off, "menu or tracking loss clears the page");
    Check(text(311, &second) == "C" && reads == 7, "returning from a menu requires fresh data");

    // The step's report outlives the look that asked for it, so that a status read a moment later still names the reason.
    ds2::StepWatch step;
    Check(step.Json(500).find(R"("state": "not asked")") != std::string::npos && step.Json(500).find("age_ms") == std::string::npos,
          "nothing was searched yet");
    step.Note({decima::StepState::Hidden, 8, 2, 5, 0, 3, 1, 240}, 1000);
    Check(step.Json(3500) == R"({"source": "current mission task", "state": "no visible task", "age_ms": 2500, "type": 8, )"
                             R"("missions": 2, "tasks": 5, "pending": 0, "authored": 3, "unreadable": 1, "reads": 240})", "every count is reported");
    for (int i = 0; i <= static_cast<int>(decima::StepState::Ready); ++i)
        for (int j = 0; j < i; ++j)
            Check(ds2::StepStatus(static_cast<decima::StepState>(i)) != std::string_view(ds2::StepStatus(static_cast<decima::StepState>(j))),
                  "every reason has a name of its own");
    return 0;
}
