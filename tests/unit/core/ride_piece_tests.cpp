// A piece beside the ride that a hand is to feel: which hand, and how often.
#include "core/ride_piece.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <optional>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ride piece: %s\n", why);
    std::exit(1);
}

using core::Vec3;
constexpr Vec3 kFirst{100, 50, 3}, kSecond{101, 51, 3};

struct Ride {
    core::RidePiece feel;
    std::uint64_t now = 10000;
    int left = 0, right = 0;
    // `ms` with the offer looked at 25 times a second.
    void For(int ms, std::optional<Vec3> at, float to_right) {
        for (int t = 0; t < ms; t += 40) {
            now += 40;
            if (const auto side = feel.Follow(now, at, to_right)) ++(*side ? right : left);
        }
    }
    bool Told(int on_left, int on_right) const { return left == on_left && right == on_right; }
};

}  // namespace

int main() {
    Ride r;
    r.For(1000, {}, 0);
    Check(r.Told(0, 0), "nothing beside him is nothing to feel");
    r.For(3000, kFirst, .9f);
    Check(r.Told(0, 1), "a piece at his right is felt in the right hand, once while he stands there");
    r.For(120, {}, 0);
    r.For(1000, kFirst, .9f);
    Check(r.Told(0, 1), "a look that misses does not begin it anew");
    r.For(1000, kFirst, -.05f);
    Check(r.Told(0, 1), "nor does the bike that rocks with the piece ahead");
    r.For(1000, kFirst, -.6f);
    Check(r.Told(1, 1), "but on the other side it is the other hand's");
    r.For(1000, {}, 0);
    r.For(1000, kFirst, -.6f);
    Check(r.Told(2, 1), "he comes back to it");
    r.For(1000, kSecond, -.6f);
    Check(r.Told(3, 1), "the next piece is felt as well");

    Ride pile;
    for (int i = 0; i < 50; ++i) pile.For(40, i & 1 ? kFirst : kSecond, .8f);
    Check(pile.right >= 2 && pile.right <= 4, "two pieces that take turns in the offer do not buzz");

    Ride broken;
    broken.For(400, Vec3{std::numeric_limits<float>::quiet_NaN(), 0, 0}, 1);
    broken.For(400, kFirst, std::numeric_limits<float>::infinity());
    Check(broken.Told(0, 0), "a place that is no number is no piece");
    return 0;
}
