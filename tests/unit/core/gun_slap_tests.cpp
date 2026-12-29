// The slap of the open hand on what the other one holds: what counts as one, and all that comes close to one in play.
#include "core/gun_slap.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "gun slap: %s\n", why);
    std::exit(1);
}

// A piece whose surface is 15 cm from the hand that holds it, and the other hand on the line to it.
struct Player {
    unsigned ms;
    std::uint64_t now = 1000, piece = 7;
    float away = .60f;  // metres from the one hand to the other
    bool open = true, near = true;
    core::GunSlap slap;
    int slaps = 0;

    explicit Player(unsigned frame) : ms(frame) { For(600); }
    // Goes on for so long while the hand comes nearer by that much, evenly.
    void For(unsigned total, float nearer = 0) {
        const float from = away;
        const unsigned frames = std::max(1u, total / ms);
        for (unsigned i = 1; i <= frames; ++i) {
            now += ms;
            away = from - nearer * static_cast<float>(i) / static_cast<float>(frames);
            const core::GunSlap::Near at{{-away, 0, 0}, std::max(0.f, away - .15f), open};
            slaps += slap.Follow(now, piece, near ? std::optional(at) : std::nullopt);
        }
    }
};

void Slaps(unsigned ms) {
    Player p(ms);
    p.For(200, .45f);  // 2.25 metres a second, as his were
    p.For(200);
    Check(p.slaps == 1 && p.slap.speed() > 1.8f, "a stroke of the open hand that ends on the piece is one");
    p.For(1000);
    Check(p.slaps == 1, "and only one, for as long as the hand lies there");
    p.For(300, -.45f);
    Check(p.slaps == 1, "the way back is none");
    p.For(200, .45f);
    p.For(200);
    Check(p.slaps == 2, "but the next stroke is");
    Player back(ms);
    back.For(200, .45f);
    back.For(200, -.45f);
    Check(back.slaps == 1, "one that bounces off at once counts too");
}

void NotOne(unsigned ms) {
    const auto quiet = [&](const char* why, auto change) {
        Player p(ms);
        change(p);
        p.For(400);
        Check(!p.slaps, why);
    };
    quiet("a hand that is laid on it", [](Player& p) { p.For(600, .45f); });
    quiet("a hand that closes on it, to take it too", [](Player& p) { p.For(200, .45f), p.open = false; });
    quiet("a fist", [](Player& p) { p.open = false, p.For(200, .45f); });
    quiet("a stroke that stops 15 cm before it", [](Player& p) { p.For(150, .30f); });
    quiet("a pat from 10 cm away", [](Player& p) {
        p.For(600, .40f);
        p.For(300, -.10f);
        p.For(66, .13f);
    });
    quiet("a piece that has just come into the hand", [](Player& p) { p.piece = 8, p.For(200, .45f); });
    quiet("a controller that was lost on the way", [](Player& p) {
        p.For(100, .20f);
        p.near = false, p.For(60), p.near = true;
        p.For(100, .25f);
    });
    quiet("a time without samples", [](Player& p) { p.For(100, .10f), p.now += 300, p.away = .20f; });
}

}  // namespace

int main() {
    for (const unsigned ms : {11u, 33u}) {
        Slaps(ms);
        NotOne(ms);
    }
}
