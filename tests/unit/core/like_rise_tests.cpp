// The small thumb that rises from the hand whose like the game took.
#include "core/like_rise.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "like rise: %s\n", why);
    std::exit(1);
}

using core::LikeRise;
constexpr core::Pose kHead{{}, {0, 1.6f, 0}};
constexpr core::Vec3 kHand{.15f, 1.35f, -.4f};

}  // namespace

int main() {
    LikeRise rise;
    std::uint64_t now = 1000;
    Check(!rise.Follow(3, kHand, kHead, true, now), "what was given before this view began is no news");
    now += 11;
    const auto first = rise.Follow(4, kHand, kHead, true, now);
    Check(first && std::abs(first->pose.position.y - (kHand.y + LikeRise::kOverGrip)) < .01f && std::abs(first->pose.position.x - kHand.x) < .001f,
          "it starts over the thumb of that hand");
    const auto front = core::Rotate(first->pose.orientation, {0, 0, 1}), back = kHead.position - first->pose.position;
    Check(core::Dot(front, back) > .999f * core::Length(back), "and faces the eyes");
    Check(core::Rotate(first->pose.orientation, {0, 1, 0}).y > .5f, "the right way up");
    float height = first->pose.position.y, widest = first->width, last = 0;
    unsigned shown = 0;
    for (; now < 1011 + LikeRise::kLastsMs; now += 11) {
        const auto at = rise.Follow(4, core::Vec3{2, 0, 2}, kHead, true, now);
        Check(at && at->pose.position.y >= height - .0001f && at->pose.position.x == first->pose.position.x, "it goes up, and leaves the hand behind");
        Check(at->width == at->height && at->width <= LikeRise::kSize, "and keeps its shape");
        height = at->pose.position.y, widest = std::max(widest, at->width), last = at->width, ++shown;
    }
    Check(shown > 100 && std::abs(height - (kHand.y + LikeRise::kOverGrip + LikeRise::kRises)) < .01f, "by a hand's length and a half");
    Check(widest == LikeRise::kSize && last < .5f * LikeRise::kSize, "it comes and goes small");
    Check(!rise.Follow(4, kHand, kHead, true, now), "then it is gone");
    for (int i = 0; i < 50; ++i) Check(!rise.Follow(4, kHand, kHead, true, now += 11), "and does not come again by itself");

    Check(rise.Follow(5, kHand, kHead, true, now += 11).has_value(), "the next like has its own");
    Check(!rise.Follow(5, kHand, kHead, false, now += 11) && !rise.Follow(5, kHand, kHead, true, now += 11), "a menu ends it");
    Check(!rise.Follow(6, {}, kHead, true, now += 11) && !rise.Follow(6, kHand, kHead, true, now += 11), "a hand that nobody sees has none");
    std::puts("like rise: ok");
}
