// His own strokes, thrown while the player walks or runs at somebody: the fist leaves before the enemy is in reach, and the
// player's own way takes it there. The button stops him, so it has to wait for that.
#include "practice_punch.h"

namespace {

struct Row {
    int all = 0, counted = 0, hit = 0, other = 0;
    double after = 0;  // milliseconds from the touch to the hit, all together
};

Row Pace(float pace, float stops, int meets, bool table) {
    Row row;
    for (const auto& punch : PracticePunches())
        for (const float turned : {0.f, 30.f, -30.f})
            for (const auto& [rate, updates, phase] : {std::array{30, 60, 5}, std::array{72, 60, 0}, std::array{36, 36, 3}, std::array{90, 45, 7}})
                for (const int late : {0, 60}) {
                    if (!table && (turned || rate == 36 || rate == 90 || (late > 0) != (rate == 30))) continue;  // a sixteenth or so of them
                    const auto o = Throw(punch, {.turned = turned, .rate = rate, .updates = updates, .phase = phase, .stick = true,
                                                 .pace = pace, .stops = stops, .meets = meets, .late = late, .lags = 30});
                    if (!o.would) continue;
                    ++row.all;
                    row.counted += o.punches == 1;
                    row.hit += o.hits == 1;
                    row.other += o.other_move;
                    if (o.hit && o.touched) row.after += *o.hit - *o.touched;
                    if (!table && o.hits != 1 && stops)
                        std::fprintf(stderr, "stroke %td turned %.0f, %.1f m/s, stops in %.2f s, at him after %d ms, %d poses, %d updates, %d late: %zu punches %s\n",
                                     &punch - PracticePunches().data(), turned, pace, stops, meets, rate, updates, late, o.punches, o.line.c_str());
                }
    return row;
}

}  // namespace

// The player runs at a man who stands, and is stopped or begins. What was true a moment ago must not be told for long.
void Moments() {
    struct Told { std::optional<unsigned> meets; float apart; };
    // `way` gives the metres ahead at a moment; the answer is that of the last one.
    const auto told = [](int updates, int total, float man, const auto& way) {
        ds2::FistBlows blows;
        std::string line;
        Told out{};
        for (int i = 0; i * 1000 / updates <= total; ++i) {
            const int ms = i * 1000 / updates;
            const std::uint64_t now = 9'000'000 + ms;
            const float gone = way(ms);
            ds2::FistBlows::Hands hands{now, 1, {core::Vec3{-.1f, .5f, 1.3f}, core::Vec3{.1f, .5f, 1.3f}}, 1, false, {},
                                        {{100, 200 + double(gone), 50}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
            hands.enemies.count = 1;
            hands.enemies.who[0] = kFoe;
            hands.enemies.at[0] = {100, 200 + double(man), 50};
            blows.Feel(hands);
            out = {blows.Answer(now, {}, line).meets[1], man - gone - .5f};
        }
        return out;
    };
    for (const int updates : {20, 30, 45, 60, 90, 120}) {
        const auto runs = told(updates, 1000, 6.3f, [](int ms) { return .0048f * static_cast<float>(ms); });
        Check(runs.meets && std::abs(static_cast<float>(*runs.meets) - (runs.apart - .4f) / .0048f) <= 25, "how long until a runner is at him");
        const auto held = told(updates, 1150, 6.3f, [](int ms) { return .0048f * static_cast<float>(std::min(ms, 1000)); });
        Check(!held.meets, "one whom something has held up for a moment does not come any more");
        const auto off = told(updates, 1150, 1.9f, [](int ms) { return .0048f * static_cast<float>(std::max(ms - 1000, 0)); });
        Check(off.meets && *off.meets <= 100, "and one who has just run off is as fast as he is");
    }
}

// How fast the game stops him is not known. Where it stops him dead, one who runs fast may stand a little short of the man.
int main(int count, char**) {
    Moments();
    const bool table = count > 1;  // with any argument all of them are thrown, and told
    Row dead;
    for (const float pace : {1.5f, 3.4f, 4.8f, 5.3f})
        for (const float stops : {0.f, .1f, .3f})
            for (const int meets : {100, 160, 220, 280}) {
                const auto row = Pace(pace, stops, meets, table);
                if (table) std::printf("%.1f m/s, stops %.1f, meets %3d: of %d counted %d, hit %d, other move %d, %.0f ms after the touch\n", pace, stops,
                                       meets, row.all, row.counted, row.hit, row.other, row.hit ? row.after / row.hit : 0);
                Check(row.all >= 10 && !row.other, "the blow is the one that looks at the fist");
                Check(row.hit == row.all || !stops, "a punch at somebody whom the player runs at hits him");
                if (!stops) dead.all += row.all, dead.hit += row.hit;
            }
    Check(dead.hit * 100 >= dead.all * 99, "and nearly always where the game stops him dead");
}
