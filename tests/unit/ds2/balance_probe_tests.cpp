// What `balance` says, which a trial reads by name.
#include "ds2/balance_probe.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "balance probe: %s\n", why.c_str());
    std::exit(1);
}

}  // namespace

int main() {
    // Numbers that a float and its text agree on.
    decima::BalanceState state{true, 0.25f, 1.5f, -0.125f, 0.75f, true, false, true, false, true, true};
    state.load_skips = true;
    state.intensity = 0.5f;
    const auto text = ds2::BalanceJson(state);
    Check(text == R"({"ok": true, "active": true, "lean": 0.25, "raw": 1.5, "push": -0.125, "gain": 0.75, "unstable": true, )"
              R"("load_skips": true, "locked": false, "intensity": 0.5, )"
                  R"("right_strap": false, "left_strap": true, "right_held": false, "left_held": true, "first_person": true})",
          "every field has its name: " + text);
    Check(ds2::BalanceJson({}) == R"({"ok": false, "why": "no player on foot with a lean to read"})", "nothing to read says so");

    char answer[512] = "";
    Check(ds2::BalanceCommand("balance", answer, sizeof answer) && std::string(answer) == ds2::BalanceJson({}),
          std::string("with no player yet the command says so: ") + answer);
    Check(!ds2::BalanceCommand("balances", answer, sizeof answer) && !ds2::BalanceCommand("people", answer, sizeof answer),
          "and nothing else is its");
    std::puts("balance probe: all passed");
}
