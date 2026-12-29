// The lines of the log for strokes that were no punch, and for swings with a crate.
#include "xr/strike_notes.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace {

int failures = 0;

struct Scene {
    float speed = 3.6f, way = .40f;  // of one stroke, in metres a second and metres
    float ahead = -1;                // the way it goes: away from the head, or 1 for home
    core::FistReport enemies{.reachable = true, .gaps = {.8f, .8f}};
    xr::StrikeNotes::Hand hand{.closed = true};
    bool opens = false;
    int strokes = 1;
    std::uint64_t asked_before = 0;  // a blow of this hand so many milliseconds earlier
};

struct Told {
    std::vector<std::string> lines;
    int asked = 0;  // how often the game was asked for its enemies
};

Told Play(const Scene& scene, std::size_t side = 1) {
    Told told;
    xr::StrikeNotes notes;
    std::uint64_t now = 10000;
    const auto step = [&](float out, bool closed, bool asked) {
        auto hand = scene.hand;
        hand.closed = closed && hand.closed;
        hand.asked = asked || (hand.asked && out > .2f && out < scene.way);
        hand.from_eyes = core::Vec3{.2f, -.3f, (scene.ahead > 0 ? -.6f : -.2f) + scene.ahead * out};
        if (const auto line = notes.Track(side, now, hand, [&] { return ++told.asked, scene.enemies; })) told.lines.push_back(*line);
        now += 11;
    };
    if (scene.asked_before) {
        step(0, true, true);
        for (std::uint64_t t = 11; t < scene.asked_before; t += 11) step(0, true, false);
    }
    for (int stroke = 0; stroke < scene.strokes; ++stroke) {
        for (int i = 0; i < (scene.asked_before ? 5 : 60); ++i) step(0, true, false);
        for (float out = 0; out < scene.way; out += .011f * scene.speed) step(out, true, false);
        for (int i = 0; i < 60; ++i) step(scene.way, !scene.opens, false);
        for (float out = scene.way; out > 0; out -= .005f) step(out, true, false);
    }
    return told;
}

void Says(const char* what, const Scene& scene, const std::string& end, std::size_t side = 1) {
    const auto told = Play(scene, side);
    const bool ok = end.empty() ? told.lines.empty() : told.lines.size() == 1 && told.lines[0].ends_with(end);
    if (ok) return;
    std::fprintf(stderr, "strike notes: %s: %zu lines%s%s\n", what, told.lines.size(), told.lines.empty() ? "" : ", ", told.lines.empty() ? "" : told.lines[0].c_str());
    ++failures;
}

}  // namespace

int main() {
    Scene fist;
    Says("a fist that was no punch", fist, "0.8 m from it: not the way of a punch");
    Says("of the left hand", fist, "0.8 m from it: not the way of a punch", 0);
    auto it = fist;
    it.hand.hindered = "the hands were not free";
    Says("the reason", it, ": the hands were not free");
    it = fist, it.asked_before = 200;
    Says("one right after a punch", it, ": too soon after the last one");
    it = fist, it.hand.asked = true;
    Says("a punch has its line from the game's side", it, "");
    it = fist, it.enemies.gaps = std::array<std::optional<float>, 2>{};
    Says("nobody there", it, "");
    it = fist, it.enemies.gaps = std::array<std::optional<float>, 2>{.5f, 2.0f};
    Says("nobody at this hand", it, "");
    it = fist, it.speed = 2;
    Says("a slow hand", it, "");
    it = fist, it.ahead = 1;
    Says("a fist that comes home", it, "");
    it = fist, it.hand.closed = false;
    Says("an open hand", it, "");

    Scene crate;
    crate.hand.crate = crate.hand.ready = true;
    crate.enemies.gaps = std::array<std::optional<float>, 2>{std::nullopt, 1.6f};
    Says("too slow", crate, "swung a crate 40 cm at 3.6 m/s, the nearest enemy 1.6 m from it: too short or too slow for a blow");
    it = crate, it.enemies.reachable = false;
    Says("nobody in reach", it, ": nobody in reach");
    it = crate, it.opens = true;
    Says("thrown", it, ": let go before it was a blow");
    it = crate, it.hand.asked = true;
    Says("the game refuses", it, ": asked for, and the game began no blow");
    it.hand.begun = true;
    Says("the game strikes", it, ": the game strikes with it");
    it = crate, it.hand.ready = false;
    Says("a closed hand beside a loose crate is a fist", it, "");

    it = fist, it.strokes = 400;
    if (const auto told = Play(it); told.lines.size() != 200) std::fprintf(stderr, "strike notes: %zu lines in a long fight\n", told.lines.size()), ++failures;
    it = fist, it.enemies.gaps = std::array<std::optional<float>, 2>{}, it.strokes = 1;
    if (const auto told = Play(it); told.asked != 1) std::fprintf(stderr, "strike notes: the game is asked %d times for one stroke\n", told.asked), ++failures;
    return failures ? 1 : 0;
}
