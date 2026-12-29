// The hand that strikes down plants what the game showed before the stroke, and a hand that only points plants nothing.
#include "core/plant_strike.h"

#include <cstdio>
#include <cstdlib>
#include <functional>

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_pointing.h"
#endif

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "plant strike: %s\n", what);
    std::exit(1);
}

core::Pose Aim(core::Vec3 palm, float pitch) { return {{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)}, palm}; }
float Pitch(const core::Pose& aim) { return 2 * std::asin(aim.orientation.x); }

constexpr core::Vec3 kEyes{0, 1.7f, 0}, kPoints{.2f, 1.15f, -.25f};  // where he holds it: 55 cm under the eyes
constexpr float kPitch = -.35f;

// The hand waits for 300 ms, then goes along `way` (metres, over `ms` with a smooth start and end) and waits again.
struct Move {
    core::Vec3 way;
    int ms;
    float turns = -1.f;          // radians that the wrist tips down meanwhile
    core::Vec3 eyes{};           // and how the head goes
};
struct Outcome {
    int planted = 0, at = 0;
    bool held = false, held_at_end = false;
    float furthest = 0, farthest_place = 0;  // how far the aim that the game got strayed from the one before, from the first hold on
};

Outcome Play(std::initializer_list<Move> moves, int step = 11, std::function<bool(int)> accepted = [](int) { return true; }) {
    core::PlantStrike strike;
    Outcome out;
    auto palm = kPoints, eyes = kEyes;
    float pitch = kPitch;
    int now = 1000;
    const auto sample = [&] {
        const bool landed = strike.Follow({static_cast<std::uint64_t>(now), palm, eyes, Aim(palm, pitch), accepted(now)});
        if (landed) ++out.planted, out.at = now;
        if (const auto& kept = strike.kept()) {
            out.held = true;
            out.furthest = std::max(out.furthest, std::abs(Pitch(*kept) - kPitch));
            out.farthest_place = std::max(out.farthest_place, core::Length(kept->position - kPoints));
        }
        now += step;
    };
    for (const int end = now + 300; now < end;) sample();
    for (const auto& move : moves) {
        const auto from = palm, head = eyes;
        const float tip = pitch;
        const int began = now;
        while (now < began + move.ms) {
            const float t = static_cast<float>(now - began) / static_cast<float>(move.ms), share = t * t * (3 - 2 * t);
            palm = from + move.way * share, eyes = head + move.eyes * share, pitch = tip + move.turns * share;
            sample();
        }
    }
    for (const int end = now + 400; now < end;) sample();
    out.held_at_end = strike.kept().has_value();
    return out;
}

}  // namespace

int main() {
    for (const int step : {8, 11, 14, 22, 33}) {  // milliseconds between poses
        const auto struck = Play({{{.02f, -.30f, -.08f}, 220}}, step);
        Check(struck.planted == 1, "a hand struck down plants once");
        Check(struck.furthest < .02f && struck.farthest_place < .01f, "the game keeps the aim from before the stroke");
        const auto wound = Play({{{0, .22f, .05f}, 180, .8f}, {{0, -.45f, -.10f}, 230, -1.6f}}, step);
        Check(wound.planted == 1, "a stroke may begin with the hand going up");
        Check(wound.furthest < .02f && wound.farthest_place < .01f, "and then the spot is the one from before it went up");
    }
    Check(Play({{{0, -.30f, 0}, 220}}, 11, [](int) { return false; }).held == false, "a spot that the game refuses is not kept, and not planted");
    Check(Play({{{0, -.30f, 0}, 220}}, 11, [](int now) { return now < 1100 || now > 1500; }).planted == 0, "nor one that it refused last");

    Check(!Play({{{0, -.30f, 0}, 1200, -.3f}}).held, "a hand that is lowered in peace goes on pointing");
    const auto brisk = Play({{{0, -.30f, 0}, 700, -.3f}});  // .64 m/s at most, more than he ever had with a preview up
    Check(brisk.planted == 0 && !brisk.held_at_end, "a brisker way down holds the aim for a moment, plants nothing and gives it back");
    Check(!Play({{{0, 0, 0}, 200, -.7f}}).held, "and so does a wrist that turns");
    Check(!Play({{{.45f, -.05f, 0}, 250}}).planted, "a hand swept to the side");
    const auto quick = Play({{{0, -.10f, 0}, 110}});
    Check(quick.planted == 0 && !quick.held_at_end, "a short twitch gives the aim back");
    Check(Play({{{0, .30f, 0}, 220, .4f}}).planted == 0, "a hand that goes up");
    Check(Play({{{0, -.30f, 0}, 220, 0, {0, -.28f, 0}}}).planted == 0, "a hand that goes down with a crouch");
    Check(Play({{{.40f, -.25f, 0}, 220}}).planted == 0, "a stroke that goes more to the side than down");

    core::PlantStrike lost;
    for (int now = 1000; now < 1300; now += 11) lost.Follow({static_cast<std::uint64_t>(now), kPoints, kEyes, Aim(kPoints, kPitch), true});
    const auto lower = kPoints - core::Vec3{0, .3f, 0};
    Check(!lost.Follow({1500, lower, kEyes, Aim(lower, kPitch), true}) && !lost.kept(), "a hand that was lost meanwhile has not struck");

#ifdef DS2VR_WITH_REPLAYS
    for (const auto& pointing : recorded::kPointing) {
        core::PlantStrike his;
        for (const auto& row : pointing) {
            const core::Vec3 palm{row.palm[0] * .001f, row.palm[1] * .001f, row.palm[2] * .001f}, eyes{0, row.eyes * .001f, 0};
            Check(!his.Follow({static_cast<std::uint64_t>(row.ms) + 1000, palm, eyes, Aim(palm, 0), true}), "his own hand, while he looked for a spot");
        }
    }
#endif
    std::puts("a stroke plants the spot from before it, and pointing plants nothing");
}
