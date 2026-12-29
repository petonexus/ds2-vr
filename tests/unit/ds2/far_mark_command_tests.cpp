// What `farmark` says, which a trial reads by name (#154).
#include "ds2/far_mark.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "far mark command: %s\n", why.c_str());
    std::exit(1);
}

std::string Ask(const char* request) {
    char answer[1024] = "";
    Check(ds2::FarMarkCommand(request, answer, sizeof answer), std::string("it takes ") + request);
    return answer;
}

}  // namespace

int main() {
    Check(ds2::FarMarkOffer(true, 1000) == core::MarkOffer::None, "outside the game nothing can be marked");
    const std::string text = R"({"ok": false, "on": true, "open": false, "offer": "none", "words": 0, "other": 0, "listed": false, )"
                             R"("offered": 0, "turned": 0, "pressed": 0)";
    Check(Ask("farmark").starts_with(text), "the names that the trial reads: " + Ask("farmark"));
    Check(Ask("farmark off").find(R"("on": false)") != std::string::npos, "it can be switched off");
    ds2::NoteFarMark();
    Check(Ask("farmark on").find(R"("on": true)") != std::string::npos && Ask("farmark").find(R"("pressed": 1)") != std::string::npos,
          "and on, and counts its presses");
    char answer[64] = "";
    Check(!ds2::FarMarkCommand("farmarks", answer, sizeof answer), "nothing else is its");
    std::puts("far mark command: ok");
}
