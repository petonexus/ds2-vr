// Every request that the hands make during a reload has somebody who answers it: the feed is the real one, and so is the table
// that the session asks. A trial's own commands take a longer table, so they prove nothing about this one.
#include "../xr/reload_attempt.h"

#include <array>
#include <set>

#include "ds2/mod.h"

namespace {

struct Reload : Attempt {
    std::size_t heard = 0;
    const char* place = "in";

    Reload() {
        rifle = as_arms = true;
        controls.input.left.trigger = 0;
        feed.SetManualReload(true);
    }
    void Say() {
        for (; heard < wishes.size(); ++heard) {
            const auto& wish = wishes[heard];
            if (wish == "drop") place = "out";
            if (wish == "take") place = "hand";
            if (wish == "back") place = "out";
            if (wish == "seat") place = "bolt";
            if (wish == "bolt") place = "in";
        }
        extra = std::string(R"(, "own_magazine": ")") + place + R"(", "spare": true)";
    }
    void Go(float from, float to, float squeeze, int ms) {
        for (int t = 20; t <= ms; t += 20) {
            Say();
            Move(from + (to - from) * float(t) / float(ms), squeeze);
        }
    }
    void Bolt(float from, float to, float squeeze, int ms) {
        for (int t = 20; t <= ms; t += 20) {
            Say();
            controls.pose.left.grip.pose.position = {.05f, 1.42f + from + (to - from) * float(t) / float(ms), -.42f};
            Send(squeeze);
        }
    }
};

bool Answered(const std::string& request) {
    std::array<char, 4096> answer{};
    return ds2::SessionCommand(request.c_str(), answer.data(), answer.size()) &&
           std::string_view(answer.data()).starts_with(R"({"ok": )");
}

}  // namespace

int main() {
    Reload a;
    a.Go(0, 0, 0, 400);
    a.controls.input.right.secondary = true;
    a.Go(0, 0, 0, 100);
    a.controls.input.right.secondary = false;
    a.Go(0, 0, 0, 1100);
    a.Go(0, 0, 1, 100);
    a.Go(0, .35f, 1, 200);
    a.Go(.35f, .35f, 0, 300);  // opened on the way, still far from the gun: back, and once more from the hip
    a.Go(0, 0, 0, 300);
    a.Go(0, 0, 1, 100);
    a.Go(0, 1, 1, 300);
    a.Go(1, 1, 0, 300);
    a.controls.input.right.trigger = 1;
    a.Go(1, 1, 0, 60);
    a.controls.input.right.trigger = 0;
    a.Bolt(0, 0, 0, 200);
    a.Bolt(0, 0, 1, 100);
    a.Bolt(0, .13f, 1, 200);
    a.Bolt(.13f, .13f, 0, 200);

    const std::set<std::string> asked(a.wishes.begin(), a.wishes.end());
    for (const char* wish : {"drop", "take", "back", "seat", "click", "pull", "bolt"})
        Check(asked.contains(wish), (std::string("the hands ask for it: ") + wish).c_str());
    for (const auto& wish : asked) Check(Answered("gun magazine " + wish), ("the session gets an answer: gun magazine " + wish).c_str());
    Check(Answered("gun project next"), "the session gets an answer: gun project next");
    return 0;
}
