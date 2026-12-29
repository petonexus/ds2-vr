// What `scene` says, which the trial `scenepair` reads by name.
#include "ds2/scene_pair.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "scene pair: %s\n", why.c_str());
    std::exit(1);
}

}  // namespace

int main() {
    using ds2::SceneRun;
    const ds2::SceneView view{1.25f, .064f, 4.f};
    Check(ds2::ScenePairWord({}) == "off", "no run");
    Check(ds2::ScenePairWord(SceneRun{view, false, {}, {}, {}, true, false, 0, "the native route changed"}) == "warming", "asked for, whatever ended the one before");
    Check(ds2::ScenePairWord(SceneRun{view, false, {}, {}, {}, true, false, 3, ""}) == "drawing", "with pairs");
    for (const char* plain : {"stopped", "pulse expired"}) {
        Check(ds2::ScenePairWord(SceneRun{view, false, {}, {}, {}, false, true, 3, plain}) == "restoring", "on the way back");
        Check(ds2::ScenePairWord(SceneRun{view, false, {}, {}, {}, false, false, 3, plain}) == "off", "and then off");
    }
    Check(ds2::ScenePairWord(SceneRun{view, false, {}, {}, {}, false, false, 3, "the game gave its camera back"}) == "ended: the game gave its camera back", "why it ended");

    const decima::GameStates states{1ull << 6 | 1ull << 30, 1ull << (74 - 64)};
    const auto text = ds2::SceneJson(states, decima::TopCamera{true, std::array{1.25f, 3.f}}, SceneRun{view, false, {}, {}, {}, true, false, 3, ""});
    Check(text.starts_with(R"({"ok": true, "states": [6, 30, 74], "camera": {"marked": true, "focus_m": [1.25,3]}, "pair": "drawing", "subject_m": 1.25)") && text.find(R"("shown": "window")") != text.npos,
          "the names that the trial reads: " + text);
    const auto around = ds2::SceneJson(states, decima::TopCamera{}, SceneRun{view, true, {1, 2, 3}, {0, 1, 0}, {-1, 0, 0}, true, false, 3, ""});
    Check(around.find(R"("shown": "around")") != std::string::npos && around.find(R"("stand": {"at": [1,2,3], "faces": )") != std::string::npos &&
              around.find(R"("looks": 90)") != std::string::npos, "and all around him, where he stands and looks: " + around);
    Check(around.find(R"("shot": null)") != std::string::npos, "an unobserved frame has no camera comparison");
    SceneRun trace{view, true, {}, {}, {}, true, false, 15, "", 9};
    trace.frames.Accept({.pair = 1, .ms = 1100, .restart = true, .window = true});
    Check(trace.frames.before.pair == 0 && trace.frames.first.pair == 1, "the first pair has no invented predecessor");
    trace.frames.Accept({.pair = 2, .ms = 1150, .window = true});
    trace.frames.Accept({.pair = 3, .ms = 1200, .cut = true, .restart = true, .light = 0, .camera = {10, 4, 1}, .eyes = {10, 4, 1.5},
                         .forward = {0, 0, 1}, .looks = {0, 1, 0}});
    for (unsigned i = 4; i <= 15; ++i)
        trace.frames.Accept({.pair = i, .ms = 1200 + (i - 3) * 50, .camera = {10, 4, 2}, .eyes = {10, 4, 1.5}});
    const auto cut = ds2::SceneJson(states, decima::TopCamera{}, trace);
    for (const auto* expected : {R"("shot": {"run": 9, "before": {"pair": 2)", R"("first": {"pair": 3, "tick_ms": 1200, "cut": true)",
                                 R"("camera": [10,4,1], "eyes": [10,4,1.5])", R"("forward": [0,0,1], "looks": [0,1,0])",
                                 R"("latest": {"pair": 15, "tick_ms": 1800)"})
        Check(cut.find(expected) != std::string::npos, "a poll after the fade still sees both sides of the cut: " + cut);
    trace.frames.Accept({.pair = 16, .ms = 1850, .restart = true});
    Check(trace.frames.before.pair == 15 && trace.frames.first.pair == 16 && !trace.frames.first.cut, "a new stand is distinct from an engine cut");
    const auto plain = ds2::SceneJson(decima::GameStates{}, decima::TopCamera{}, {});
    Check(plain == R"({"ok": true, "states": [], "camera": {"marked": false, "focus_m": null}, "pair": "off"})", "nothing raised, no focus, no run: " + plain);
    Check(ds2::SceneJson({}, decima::TopCamera{}, {}).find(R"("ok": false)") != std::string::npos &&
              ds2::SceneJson(states, {}, {}).find("the game shows no camera") != std::string::npos, "what cannot be read says so");
    std::puts("scene pair: all passed");
}
