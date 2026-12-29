// What the log of a headset session says of the arms, pose by pose.
#include "ds2/arms_log.h"
#include "ds2/issues.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::printf("FAIL: %s\n", why.c_str());
    std::exit(1);
}

void RecordingWindow() {
    using Mode = ds2::Issues::Mode;
    auto& menu = ds2::PlayerIssues();
    bool persistent = false;
    const auto choose = [&](bool more) {
        menu.StepRecording(more);
        return menu.ApplyRecording(persistent, [](unsigned) { return true; });
    };
    ds2::ArmsLog log;
    menu.ReadRecording(0, false);
    const auto old = GetTickCount64();
    log.Note({old, 8, false, {}, {core::Vec3{.123f, .456f, .789f}, std::nullopt}});
    Check(choose(true) == Mode::Session, "opt in from the headset");
    Check(log.Json() == R"({"last": 0, "pair": 0, "poses": []})",
          "the first recording sample must exclude hand poses from before consent");
    // An in-flight update can deliver an old pose after the setting was confirmed.
    log.Note({old, 9, false, {}, {core::Vec3{.123f, .456f, .789f}, std::nullopt}});
    const auto active = GetTickCount64() + 1;
    log.Note({active, 10, false, {}, {core::Vec3{.211f, .432f, .654f}, std::nullopt}});
    const auto first = log.Json();
    Check(first.find("[123,456,789]") == first.npos && first.find("[211,432,654]") != first.npos,
          "only poses acquired after consent can reach the recording");
    Check(choose(true) == Mode::Always && persistent && log.Json() == first &&
          choose(false) == Mode::Session && !persistent && log.Json() == first,
          "continuing the same recording keeps its authorised hand poses");
    Check(choose(false) == Mode::Off, "stop recording");
    log.Note({GetTickCount64(), 11, false, {}, {core::Vec3{.357f, .246f, .579f}, std::nullopt}});
    Check(choose(true) == Mode::Session && log.Json().find("[357,246,579]") == std::string::npos,
          "resuming cannot import the interval without consent");
}

}  // namespace

int main() {
    ds2::ArmsLog log;
    Check(log.Json() == R"({"last": 0, "pair": 0, "poses": []})", "nothing yet: " + log.Json());
    log.Note({1000, 7, false, {.1f, .4f, 1.5f}, {core::Vec3{-.2f, .3f, 1.2f}, core::Vec3{.05f, .4f, 1.4f}}});
    log.Note({1033, 9, true, {.1f, .4f, 1.48f}, {std::nullopt, core::Vec3{.05f, .4f, 1.38f}}});
    Check(log.Json() == R"({"last": 1033, "pair": 9, "poses": [[33,2,0,[100,400,1500],[-200,300,1200],[50,400,1400]],[0,0,1,[100,400,1480],null,[50,400,1380]]]})",
          "a base that falls 20 mm as one eye comes back: " + log.Json());
    for (int i = 0; i < 200; ++i) log.Note({2000u + i, 10, true, {}, {}});
    const auto many = log.Json();
    Check(std::count(many.begin(), many.end(), '[') == 1 + 2 * 96, "no more than three seconds of them: " + many.substr(0, 200));
    Check(many.find(R"("last": 2199)") != std::string::npos && many.find("[[95,0,1,") != std::string::npos, "the newest of them: " + many.substr(0, 200));
    RecordingWindow();
    std::puts("ok");
}
