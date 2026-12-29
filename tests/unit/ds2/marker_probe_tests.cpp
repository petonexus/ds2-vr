// What `markers` says, which a trial reads by name.
#include "ds2/marker_probe.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "marker probe: %s\n", why.c_str());
    std::exit(1);
}

}  // namespace

int main() {
    using State = decima::MarkState;
    const decima::MissionMarks none{}, changed{State::Changed}, two{State::Ready, 5, {{{13, 20, 30}, 0, 4, 1, -1}, {{10, 24, 30}, 6, 3, 2}}};
    // A body at 10, 20, 30 that looks along the world's Y.
    const decima::BodyFrame body{{10, 20, 30}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

    const auto text = ds2::MarkersJson(two, true, body);
    Check(text.starts_with(R"({"ok": true, "mission": true, "used": 5, "mine": 2, "marks": [{"kind": 4, "category": 1, "task": -1, )"),
          "the counts and the kind have their names: " + text);
    Check(text.find(R"("place": [13,20,30], "radius": 0, "m": 3, "left": -90})") != std::string::npos,
          "a mark 3 m to the right is 90 degrees off, and to the right is less than nothing: " + text);
    Check(text.find(R"("place": [10,24,30], "radius": 6, "m": 4, "left": )") != std::string::npos, "one straight ahead: " + text);
    Check(ds2::MarkersJson(two, true, {}).find("\"m\"") == std::string::npos, "without a body there is no distance");
    Check(ds2::MarkersJson(changed, true, body) == R"({"ok": false, "why": "the list changed while it was read"})", "a list in motion says so");
    Check(ds2::MarkersJson(none, false, body) == R"({"ok": false, "why": "no list of mission marks of the game's to read"})", "and none to read too");

    char answer[256] = "";
    Check(ds2::MarkersCommand("markers", answer, sizeof answer) && std::string(answer) == ds2::MarkersJson(none, false, {}),
          std::string("outside the game the command says there is none: ") + answer);
    Check(!ds2::MarkersCommand("marker", answer, sizeof answer), "and nothing else is its");
    std::puts("marker probe: all passed");
}
