// Simulate alternating fists arriving faster than the previous animated blow can finish.
#include <cstring>
#include <string>

#include "blow_game.h"
#include "xr/fist_strike.h"

namespace {

struct Series {
    int rate = 30, phase = 0;
    std::vector<int> thrown;  // milliseconds from the first
    float next = .5f, comes = .15f;  // how old a blow is when the next may follow, and how long that one takes to come on
    std::size_t first = 1;
    bool glove = false, jumps = true;  // he wears the power glove; the animations can leave out the second blow
};
struct Result {
    std::vector<std::uint64_t> began, hits;  // from the first motion
    std::array<unsigned, 2> touches{};
    unsigned counted = 0;
    std::uint64_t last_b = 0;  // the last sample with B down
    std::uint64_t left = 0;    // when the game was last in its row of blows
    bool combo = false;        // and it went on to a next blow of it
    std::vector<std::string> lines;
    std::vector<int> limbs;  // what hit
};
constexpr int kFoot = 0x1A;

std::atomic<double> g_single = 1, g_combo = 0;

Result Throw(const Series& series) {
    constexpr std::uint64_t kStart = 9'000'000, kFirst = 400;
    Game game;
    game.next = series.next, game.comes = series.comes;
    game.foe = {0, .85f, 1.33f};
    game.jumps = series.jumps, game.kicks = kFoot;
    game.player.In<int>(0x774 + kFoot * 4) = 50;
    game.Pose(50, game.foe);
    ds2::FistBlows blows;
    blows.HearSingle(&g_single);
    blows.HearCombo(&g_combo);
    core::PunchMotion motion;
    xr::FistStrike strike;
    core::PadKeys keys;
    Result result;
    std::array<core::Vec3, 2> fists{};
    std::uint64_t now = 0, free = 0;
    const auto ask = [&](const std::string& request) {
        std::string line;
        const auto report = blows.Answer(now, core::ParseFists(request)->striking, line);
        if (!line.empty()) result.lines.push_back(line);
        return core::FistReply(report);
    };
    int poses = 0, updates = 0;
    // The last line comes a second after its punch, that of a kick two.
    const auto end = static_cast<std::uint64_t>(series.thrown.back()) + (g_combo > 0 ? 2800 : 2200);
    for (std::uint64_t ms = 0; ms < end; ++ms) {
        now = kStart + ms;
        if (ms * 90 / 1000 >= static_cast<std::uint64_t>(poses)) {
            ++poses;
            core::GripSample hands{now};
            hands.curls.fill({1, .9f, 0});
            for (std::size_t side = 0; side < 2; ++side) {
                float out = 0;
                for (std::size_t i = 0; i < series.thrown.size(); ++i) {
                    if ((i % 2 ? 1 - series.first : series.first) != side) continue;
                    const float t = (static_cast<float>(ms) - static_cast<float>(kFirst) - static_cast<float>(series.thrown[i])) / 1000;
                    const float u = std::clamp(t < .20f ? t / .20f : 1 - (t - .20f) / .24f, 0.f, 1.f);
                    out = std::max(out, .5f * u * u * u * (10 + u * (6 * u - 15)));
                }
                const float x = side ? .21f : -.21f;
                hands.grips[side] = core::Pose{{}, {x, -.27f, -.17f - out}};
                fists[side] = {x, .17f + out, 1.33f};
            }
            const bool punch = strike.Strike(ask, now, {}, hands, motion);
            keys = {};
            keys.left_trigger = keys.right_trigger = 255;
            if (strike.Apply(now, punch, !game.blow && free && now - free >= 40, false, keys)) keys.buttons |= core::kPadB, result.last_b = ms - kFirst;
            if (keys.left_trigger) free = 0;
            else if (!free) free = now;
        }
        if ((ms + static_cast<std::uint64_t>(series.phase)) * static_cast<std::uint64_t>(series.rate) / 1000 < static_cast<std::uint64_t>(updates)) continue;
        ++updates;
        const bool fresh = !std::exchange(game.button, (keys.buttons & core::kPadB) != 0) && game.button;
        if (!game.blow && fresh) {
            game.state.In<Address>(0) = series.glove && !blows.Kicks(now) ? kTables.glove : kTables.combo;
            game.Begin(), game.began.push_back(now);
        }
        else game.Frame(&blows, now, 1.f / static_cast<float>(series.rate));
        if (game.blow) result.left = ms - kFirst, result.combo |= game.plugin.In<std::uint8_t>(0x1D0) > 0;
        for (std::size_t side = 0; side < 2; ++side) game.Pose(side ? 40 : 20, fists[side] - core::Vec3{0, .08f, 0});
        ds2::FistBlows::Hands felt{now, game.player.at(), {fists[0], fists[1]}, 1, true, {}, game.body};
        for (std::size_t side = 0; side < 2; ++side) felt.gaps[side] = core::FistGap(game.foe, fists[side]);
        blows.Feel(felt);
    }
    for (const auto at : game.began) result.began.push_back(at - kStart - kFirst);
    for (const auto at : game.hits) result.hits.push_back(at - kStart - kFirst);
    std::string line;
    const auto report = blows.Answer(now, {}, line);
    if (!line.empty()) result.lines.push_back(line);
    result.touches = report.touches, result.counted = report.blows;
    result.limbs = game.limbs;
    return result;
}

std::string Told(const Series& s, const Result& r) {
    std::string text = std::to_string(s.rate) + " updates, phase " + std::to_string(s.phase) + ", next after " + std::to_string(s.next) + " s, on after " + std::to_string(s.comes) + ", thrown";
    for (const int at : s.thrown) text += " " + std::to_string(at);
    text += ", blows";
    for (const auto at : r.began) text += " " + std::to_string(at);
    text += ", hits";
    for (const auto at : r.hits) text += " " + std::to_string(at);
    for (const auto& line : r.lines) text += "\n  " + line;
    return text;
}

// How many of the punches hit, for all rates and phases.
struct Share { int all = 0, hit = 0, whole = 0, series = 0, combos = 0; std::uint64_t longest = 0, stays = 0; std::string worst; };
Share Count(const std::vector<int>& thrown, float next, float comes) {
    Share share;
    for (const int rate : {30, 45, 60})
        for (const std::size_t first : {0u, 1u})
            for (int phase = 0; phase < 1000 / rate; phase += 5) {
                const Series series{rate, phase, thrown, next, comes, first};
                const auto r = Throw(series);
                const auto hit = r.touches[0] + r.touches[1];
                share.all += static_cast<int>(thrown.size()), share.hit += static_cast<int>(hit);
                ++share.series;
                const bool whole = hit == thrown.size() && r.hits.size() == hit && r.lines.size() == thrown.size() && r.counted == thrown.size() &&  // and no blow without a fist
                                   std::ranges::none_of(r.lines, [](const std::string& line) { return line.find("unasked") != line.npos; });
                share.whole += whole;
                share.combos += r.combo;
                share.stays = std::max(share.stays, r.left - static_cast<std::uint64_t>(thrown.back()));
                if (whole) for (std::size_t i = 0; i < hit; ++i) share.longest = std::max(share.longest, r.hits[i] - static_cast<std::uint64_t>(thrown[i]));
                if (!whole && share.worst.empty()) share.worst = Told(series, r);
            }
    return share;
}

// The third of left, right and one more is the game's kick, and each of the three still has one blow and one line.
bool Thirds(int count) {
    bool ok = true;
    const auto each = [&](Series series, double combo, bool kicks) {
        g_combo = combo;
        for (const int rate : {30, 45, 60})
            for (const std::size_t first : {0u, 1u})
                for (int phase = 0; phase < 1000 / rate; phase += 5) {
                    series.rate = rate, series.first = first, series.phase = phase;
                    const auto r = Throw(series);
                    const auto feet = std::ranges::count(r.limbs, kFoot);
                    const bool good = r.hits.size() == 3 && r.counted == 3 && r.lines.size() == 3 && feet == (kicks ? 1 : 0) && (!kicks || r.limbs.back() == kFoot) &&
                                      r.touches[0] + r.touches[1] == (kicks ? 2u : 3u) && (r.lines.back().find("\"row\": 2") != std::string::npos) == kicks &&
                                      std::ranges::none_of(r.lines, [](const std::string& line) { return line.find("missed\": \"") != line.npos; });
                    if (!good && (ok || count > 1)) std::fprintf(stderr, "%s, combo %.0f%s: %s\n", kicks ? "a kick" : "no kick", combo, series.glove ? ", glove" : "", Told(series, r).c_str());
                    ok &= good;
                }
        g_combo = 0;
    };
    for (const auto& thrown : std::vector<std::vector<int>>{{0, 300, 600}, {0, 700, 1400}, {0, 1000, 2000}})
        for (const bool glove : {false, true}) {
            each({.thrown = thrown, .glove = glove}, 2, true);
            each({.thrown = thrown, .glove = glove}, 1, false);  // nobody is in the game's list
            each({.thrown = thrown, .glove = glove}, 0, false);
        }
    each({.thrown = {0, 700, 1400}, .jumps = false}, 2, true);  // from one blow to the next
    return ok;
}

}  // namespace

int main(int count, char**) {
    bool ok = true;
    const double* single = nullptr;
    Check(Thirds(count), "the third punch is the game's kick, where that is on");
    const auto series = [&](const std::vector<int>& thrown, std::uint64_t within) {
        for (const float next : {.35f, .5f, .6f})
            for (const float comes : {0.f, .15f, .2f}) {
                if (*single && (next == .5f || comes == .15f)) continue;  // they wait for neither, so the ends are enough
                const auto share = Count(thrown, next, comes);
                const bool good = share.whole == share.series && share.longest <= within && (!*single || (!share.combos && share.stays <= 1050));
                ok &= good;
                if (count > 1 || !good)
                    std::fprintf(stderr, "%s, %zu punches, the last at %d ms, next %.2f, on %.2f: %d of %d hit, %d of %d series whole, %d with a next blow, the latest after %llu ms, the row left after %llu ms%s%s\n",
                                 *single ? "each its own" : "in a row", thrown.size(), thrown.back(), next, comes, share.hit, share.all, share.whole, share.series, share.combos,
                                 static_cast<unsigned long long>(share.longest), static_cast<unsigned long long>(share.stays),
                                 share.worst.empty() ? "" : "\n ", share.worst.c_str());
            }
    };
    // A punch should land immediately, regardless of the animation.
    constexpr double kOwn = 1, kRow = 0;
    single = &kOwn, g_single = kOwn;
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_punch_intervals.inl"
    series(longSeries, 260);
    series(firstRun, 260);
#endif
    for (const int gap : {200, 330, 500, 700, 1000}) series({0, gap, 2 * gap}, 260);
    single = &kRow, g_single = kRow;
#ifdef DS2VR_WITH_REPLAYS
    series(firstRun, 600);
    series(secondRun, 600);
#endif
    series({0, 260}, 250);
    series({0, 330}, 250);
    series({0, 330, 660}, 600);
    series({0, 500, 1000}, 900);
#ifdef DS2VR_WITH_REPLAYS
    series(lateRun, 1200);
    series(slowRun, 450);
#endif
    Check(ok, "every punch of a quick series hits, and has a line of its own");
}
