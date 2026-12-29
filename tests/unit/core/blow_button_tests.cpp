// Right B begins a blow only where he has chosen that, for a blow that the mod asks for, or to get free.
#include "core/blow_button.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "blow button: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    using core::BlowButton;
    BlowButton button;
    for (const std::uint64_t now : {0ull, 100ull, 90'000ull}) {
        Check(!button.May(now, false), "as every opening starts it strikes nobody");
        Check(button.May(now, true), "and with the setting it always does");
    }
    button.Tell(5000);
    Check(button.May(5000, false) && button.May(5000 + BlowButton::kToldMs, false), "the mod's own press for a fist or a box counts");
    Check(!button.May(5001 + BlowButton::kToldMs, false) && !button.May(4999, false), "and none after it");
    Check(button.May(9000, false, true), "his press counts while something holds him");
    Check(!button.May(9000, false) && !button.May(9001, false), "no grace period after he is free");
    button.Tell(20'000);
    button.Forget();
    Check(!button.May(20'000, false), "nothing is left of a request after a stop");
}
