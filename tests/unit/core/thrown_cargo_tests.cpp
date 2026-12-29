// One throw of a piece of cargo as the log tells it.
#include "core/thrown_cargo.h"

#include <cstdio>
#include <string>
#include <string_view>

namespace {

using core::ThrownCargo;
int failures = 0;

void Check(bool ok, const char* what, const std::optional<std::string>& line = {}) {
    if (ok) return;
    std::printf("FAIL: %s%s%s\n", what, line ? "\n      " : "", line ? line->c_str() : "");
    ++failures;
}
bool Is(const std::optional<std::string>& line, std::string_view text) { return line && *line == text; }

ThrownCargo Thrown(ThrownCargo::Kind kind = ThrownCargo::Kind::Strikes) {
    ThrownCargo piece;
    Check(!piece.Open(1000, 1, 8.2f) && !piece.flies(), "a throw begins without a line");
    piece.Gone(1040, 77, kind);
    Check(piece.flies() == 77u, "and the piece flies once the game has let it go");
    return piece;
}

void Struck() {
    auto piece = Thrown();
    for (int i = 0; i < 20; ++i) Check(!piece.See(1050 + 16 * i, {{10.0, 20.0 + .13 * i, 1.5}, true, false, 3.f - .13f * i}), "nothing to tell while it flies");
    const auto line = piece.See(1380, {{10, 22.6, 1.5}, true, true, .4f});
    Check(Is(line, "throw: the right hand threw a piece at 8.2 m/s: struck somebody, after 340 ms and 2.6 m, at its nearest 0.4 m from an enemy"), "it struck", line);
    Check(!piece.flies() && !piece.See(1400, {{10, 22.6, 1}, false, true, {}}) && !piece.Over(9000), "one line for each throw");
}

void CameDown() {
    auto piece = Thrown();
    Check(!piece.See(1050, {{0, 0, 1}, true, false, {}}) && !piece.See(1500, {{0, 4, 0}, true, false, {}}) && !piece.See(1900, {{0, 4, 0}, true, false, {}}),
          "it lies, but the game still looks");
    auto line = piece.See(1940, {{0, 4, 0}, false, false, {}});
    Check(Is(line, "throw: the right hand threw a piece at 8.2 m/s: struck nobody and came down, after 900 ms and 4.1 m"), "it came down", line);

    piece = Thrown(ThrownCargo::Kind::Off);
    Check(!piece.See(1050, {{0, 0, 1}, false, false, 1.f}) && !piece.See(1500, {{0, 3, 0}, false, true, 2.f}) && !piece.See(1790, {{0, 3, .01}, false, false, 2.f}),
          "a mere piece is followed as well, and what the game had hit with it before does not count");
    line = piece.See(1840, {{0, 3, 0}, false, false, 2.f});
    Check(line && line->find("came down, after 800 ms") != std::string::npos && line->ends_with("1.0 m from an enemy; it could strike nobody, by the switch"), "and says why it struck nobody", line);

    piece = Thrown();
    piece.See(1050, {{0, 0, 1}, false, false, {}});
    line = piece.See(1500, {{0, 0, 1}, false, false, {}});
    Check(line && line->ends_with("; the game did not take it for a blow"), "asked for and not taken is told too", line);
}

void NeverCameAbout() {
    ThrownCargo piece;
    piece.Open(1000, 0, 6);
    Check(!piece.See(1100, {}) && !piece.Over(1500), "the game has its time to let go");
    auto line = piece.Over(1501);
    Check(Is(line, "throw: the left hand threw a piece at 6.0 m/s: the game kept the piece"), "a throw that never came about", line);
    piece.Gone(1600, 5, ThrownCargo::Kind::Strikes);
    Check(!piece.flies(), "what the game lets go later is no throw");
    piece = Thrown();
    piece.See(1050, {{0, 0, 1}, true, false, {}});
    Check(!piece.Over(2050) && !piece.Over(1049), "it may be between two steps, or seen since this frame began");
    line = piece.Over(2051);
    Check(line && line->find("somebody took it in flight") != std::string::npos && !piece.flies(), "one that was caught", line);
    piece = Thrown();
    for (std::uint64_t now = 1050; now < 7060; now += 100) piece.See(now, {{0, 0, .01 * static_cast<double>(now)}, true, false, {}});
    line = piece.Over(7050);
    Check(line && line->find("lost from sight") != std::string::npos && !piece.flies(), "one that never came down", line);
    piece = Thrown();
    line = piece.Open(1200, 1, 5);
    Check(line && line->find("another throw came") != std::string::npos, "and one that the next throw overtook", line);
}

}  // namespace

int main() {
    Struck();
    CameDown();
    NeverCameAbout();
    if (failures) std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
