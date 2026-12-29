// A left hand that carries, or that closes beside a free case, is not a hand that shows its wrist.
#include "vehicle_player.h"

namespace {

void Expect(const char* arms, float squeeze, bool full, const char* why) {
    Player player(walking);
    player.hands.input.left.squeeze = squeeze;
    player.Send(arms);
    player.Send(arms);
    if (player.feed.left_hand_full() == full) return;
    std::fprintf(stderr, "full hand: %s\n", why);
    ++failures;
}

}  // namespace

int main() {
    constexpr auto beside = R"({"ok": true, "near": [true, false], "weapon": false, "vehicle": false, "hands": ["free", "free"]})";
    constexpr auto other = R"({"ok": true, "near": [false, true], "weapon": false, "vehicle": false, "hands": ["free", "cargo"]})";
    constexpr auto carrying = R"({"ok": true, "near": [false, false], "weapon": false, "vehicle": false, "hands": ["cargo", "free"]})";
    Expect(carrying, 1, true, "a carried case fills it");
    Expect(carrying, .3f, true, "also while the grip loosens and the game still holds the case");
    Expect(beside, 1, true, "a grip closed beside a free case fills it");
    Expect(beside, 0, false, "an open hand that passes a case is free");
    Expect(other, 1, false, "the right hand's cargo is not the left hand's");
    Expect(walking, 1, false, "a fist away from cargo is free");
    return failures ? 1 : 0;
}
