// What `scanner` says, which a trial reads by name.
#include "ds2/scanner_probe.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "scanner probe: %s\n", why.c_str());
    std::exit(1);
}

}  // namespace

int main() {
    const auto text = ds2::ScannerJson(decima::ScannerState{3, true});
    Check(text == R"({"ok": true, "scans": 3, "running": true})", "the count and the running byte have their names: " + text);
    Check(ds2::ScannerJson(decima::ScannerState{1, false}) == R"({"ok": true, "scans": 1, "running": false})", "a manager at rest");
    Check(ds2::ScannerJson({}) == R"({"ok": false, "why": "no sensor manager of the game's to read"})", "nothing to read says so");

    char answer[256] = "";
    Check(ds2::ScannerCommand("scanner", answer, sizeof answer) && std::string(answer) == ds2::ScannerJson({}),
          std::string("outside the game the command says there is none: ") + answer);
    Check(!ds2::ScannerCommand("scanners", answer, sizeof answer) && !ds2::ScannerCommand("balance", answer, sizeof answer),
          "and nothing else is its");
    std::puts("scanner probe: all passed");
}
