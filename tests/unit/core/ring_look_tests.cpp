// The words for the ring terminal of the player's room, which stand at the left wrist while he looks at it.
#include "core/ring_look.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ring look: %s\n", why);
    std::exit(1);
}

constexpr core::Vec3 kEyes{0, 1.2f, 0}, kRing{-.1f, .95f, -.35f};

core::Vec3 Unit(core::Vec3 v) { return v * (1 / core::Length(v)); }
// A pose at `at` with its -Z along `way`.
core::Pose Toward(core::Vec3 at, core::Vec3 way) {
    const auto z = Unit(way) * -1, x = Unit(core::Cross({0, 1, 0}, z));
    return {core::FromAxes(x, core::Cross(z, x), z), at};
}

// The back of the wrist faces the eyes, and he looks at it.
const auto kLooking = std::optional(Toward(kEyes, kRing - kEyes)), kFacing = std::optional(Toward(kRing, kRing - kEyes));

void Look() {
    core::RingLook look;
    Check(look.Follow(true, kLooking, kFacing), "a look at the wrist shows the words");
    // 40 degrees aside is too far to begin and near enough to go on.
    const auto way = kRing - kEyes, side = Unit(core::Cross(way, {0, 1, 0})) * core::Length(way);
    const auto aside = std::optional(Toward(kEyes, way * .766f + side * .643f));
    Check(look.Follow(true, aside, kFacing), "a look a little aside keeps them");
    Check(!look.Follow(true, Toward(kEyes, {1, 0, 0}), kFacing), "a look away ends them");
    Check(!look.Follow(true, aside, kFacing), "and they do not begin a little aside");
    look = {};
    Check(!look.Follow(true, Toward(kEyes, {0, 0, -1}), Toward({-.1f, .75f, -.3f}, core::Vec3{-.1f, .75f, -.3f} - kEyes)),
          "a level look over a hand in the lap is none, though its back faces the eyes");
    look = {};
    Check(!look.Follow(true, kLooking, Toward(kRing, kEyes - kRing)), "nor is one at the palm");
    look = {};
    Check(!look.Follow(false, kLooking, kFacing), "and where the game has no terminal there are no words");
    Check(!look.Follow(true, kLooking, std::nullopt) && !look.Follow(true, std::nullopt, kFacing), "nor with the left hand or the head lost");
}

void Card() {
    const auto head = Toward(kEyes, kRing - kEyes);
    const auto card = core::CardOverRing(head, kRing, 390.f / 88);
    Check(card.has_value(), "the words stand at the ring");
    const auto offset = card->pose.position - kRing;
    Check(std::abs(core::Length(offset) - .08f) < 1e-4f && offset.y > .04f, "a little over it");
    const auto front = core::Rotate(card->pose.orientation, {0, 0, 1}), eyes = Unit(kEyes - card->pose.position);
    Check(core::Dot(front, eyes) > .9999f, "facing the eyes");
    Check(core::Dot(core::Rotate(card->pose.orientation, {1, 0, 0}), core::Rotate(head.orientation, {1, 0, 0})) > .99f,
          "and they read from left to right");
    Check(card->height * 390 / 88 - card->width < 1e-4f && card->width < .2f, "as wide as a hand");
    const auto degrees = 2 * std::atan(card->width * 25 / 390 / 2 / core::Length(kEyes - card->pose.position)) * 180 / std::numbers::pi_v<float>;
    Check(degrees > .95f, "with letters as large as those of the other cards");
    Check(!core::CardOverRing(head, kEyes, 4) && !core::CardOverRing(head, kRing, 0), "none for a ring at the eyes or a card without a shape");
}

}  // namespace

int main() {
    Look();
    Card();
    return 0;
}
