// A punch against a stand-in for the game's own row of blows, see blow_game.h.
#include "ds2/fist_blows.h"

#include "blow_game.h"
#include "xr/fist_strike.h"

namespace {

struct Result {
    std::optional<std::uint64_t> touched, hit, back;  // from the first motion: fist at the body, hit counted, fist home again
    unsigned hits = 0;
    std::array<unsigned, 2> touches{};
    bool lent = false;  // the fist had a blow before the game could begin one
};

// 60 cm out in 240 ms and back in 260. The mod is told after 110 ms of it, and the game's blow begins `lag` after that.
// `held`: a hit that the player took holds him until then, and the blow comes long after the fist, which is home by that time.
enum class Held { No, Told, Untold };
// A crate swung in that hand and told as one, told as a fist, or in the game's other hand.
enum class Crate { None, Told, AsFist, Other };
std::atomic<double> g_crates = 1, g_wait = core::ThrownFist::kHurtMs, g_lend = 0;
bool g_gone = false;  // nobody is in reach any more as the hit that held him is over
Result Throw(int rate, std::size_t side, std::uint64_t lag, bool with, bool toward = true, bool mine = true, bool glove = false, Held held = Held::No,
             Crate crate = Crate::None) {
    Game game;
    if (glove) game.state.In<Address>(0) = kTables.glove;
    if (crate != Crate::None) {
        game.state.In<Address>(0) = kTables.crate;
        game.state.In<std::uint8_t>(0x1B6) = (side == 1) != (crate == Crate::Other);
        game.opens = .40f, game.shuts = .50f;
        if (!toward) game.foe.y = 1.2f;  // farther than a crate is wide
    }
    ds2::FistBlows blows;
    blows.HearCrates(&g_crates);
    blows.HearWait(&g_wait);
    blows.HearLend(&g_lend);
    Result result;
    std::string line;
    const core::Vec3 rest{side ? .12f : -.12f, .30f, 1.25f};
    bool told = false, begun = false, given = false;
    for (int i = 0; i * 1000 / rate < 1400; ++i) {
        const auto passed = static_cast<std::uint64_t>(i) * 1000 / rate, now = 7'000'000 + passed;
        const float t = static_cast<float>(passed) / 1000;
        const float u = std::clamp(t < .24f ? t / .24f : 1 - (t - .24f) / .26f, 0.f, 1.f);
        const float out = .60f * u * u * u * (10 + u * (6 * u - 15));
        const core::Vec3 fist = rest + core::Vec3{toward ? 0.f : (side ? .5f : -.5f) * u, toward ? out : -.1f * u, 0};
        // The state's update comes before this frame's pose, so it sees the hands of the last one.
        if (passed >= 110 + lag && !game.blow && !given && (held == Held::No ? !result.back : !std::exchange(begun, true))) game.Begin();
        if (held == Held::No && result.back && passed > 1000) game.blow = false;
        if (g_lend != 0) game.Lend(blows, now), given |= told && blows.Answer(now, {}, line).given, result.lent |= given && passed < 110 + lag;
        game.Frame(with ? &blows : nullptr, now, 1.f / rate);
        for (const auto joint : {20, 40}) {
            const bool punching = (joint == 40) == (side == 1);
            const core::Vec3 other{joint == 40 ? .12f : -.12f, .30f, 1.25f};
            game.Pose(joint, mine ? (punching ? fist : other) - core::Vec3{0, .08f, 0} : game.foe + core::Vec3{0, 0, g_lend != 0 ? -1.f : 0.f});  // or far from both
        }
        ds2::FistBlows::Hands hands{now, game.player.at(), {}, 1, true, {}, game.body};
        hands.knuckles = {side ? core::Vec3{-.12f, .30f, 1.25f} : fist, side ? fist : core::Vec3{.12f, .30f, 1.25f}};
        hands.hurt = held == Held::Told && passed < 110 + lag - (g_gone ? 60 : 0);  // the hands get free, and B takes its time
        hands.in_reach = hands.hurt || !g_gone;
        blows.Feel(hands);
        if (!told && passed >= 110) told = blows.Answer(now, side, line, crate == Crate::Told || crate == Crate::Other).reachable == true;
        if (!result.touched && core::Length(fist - game.foe) <= .45f) result.touched = passed;
        if (!result.hit && !game.hits.empty()) result.hit = game.hits.front() - 7'000'000;
        if (!result.back && t > .5f) result.back = passed;
    }
    result.hits = static_cast<unsigned>(game.hits.size());
    result.touches = blows.Answer(7'002'000, {}, line).touches;
    Check(game.updates > 0, "the game's own update ran");
    return result;
}

void Lands() {
    for (const int rate : {30, 45, 60, 72, 90, 120})
        for (const std::size_t side : {0u, 1u}) {
            const auto now = Throw(rate, side, 40, true), before = Throw(rate, side, 40, false);
            Check(now.hits == 1 && now.hit && now.touched, "one punch, one hit");
            Check(*now.hit <= *now.touched + 80, "while the fist is at the body, not after it");
            Check(now.touches == (side ? std::array{0u, 1u} : std::array{1u, 0u}), "and it is the hand that punched that feels it");
            Check(!before.hit || *before.hit > *now.hit + 100, "the game alone hits long after the fist, if at all");
        }
    for (const std::uint64_t lag : {0u, 60u, 110u, 160u}) {
        const auto late = Throw(72, 1, lag, true);
        Check(late.hits == 1 && *late.hit < 500, "a blow that the game begins late still finds the fist there");
    }
}

// A power glove uses a different combo for the same button.
void Gloved() {
    for (const int rate : {30, 60, 90})
        for (const std::size_t side : {0u, 1u}) {
            const auto r = Throw(rate, side, 40, true, true, true, true);
            Check(r.hits == 1 && r.hit && r.touched && *r.hit <= *r.touched + 80, "a punch with a power glove hits where the fist is");
            Check(r.touches == (side ? std::array{0u, 1u} : std::array{1u, 0u}), "and is felt");
        }
}

// A blow with a crate should trigger feedback as soon as it makes contact.
void Crates() {
    for (const int rate : {30, 45, 60, 90})
        for (const std::size_t side : {0u, 1u}) {
            const auto swing = [&](Crate crate, bool with = true, bool toward = true) { return Throw(rate, side, 40, with, toward, true, false, Held::No, crate); };
            const auto now = swing(Crate::Told), fist = Throw(rate, side, 40, true);
            Check(now.hits == 1 && now.hit && now.touched && *now.hit <= *now.touched + 80, "a crate hits as it touches somebody, once");
            Check(now.touches == (side ? std::array{0u, 1u} : std::array{1u, 0u}), "and the hand that has it feels that");
            for (const auto late : {swing(Crate::Told, false), swing(Crate::AsFist), swing(Crate::Other)})
                Check(!late.hit || *late.hit >= 500, "without a swing of that hand it is the game's own blow, in its own time");
            Check(!swing(Crate::Told, true, false).hits, "a crate that touches nobody hits nobody");
            g_crates = 0;
            const auto off = swing(Crate::Told), alone = swing(Crate::Told, false);
            Check(off.hit == alone.hit && off.hits == alone.hits && off.touches == std::array{0u, 0u}, "switched off, a blow with a crate is the game's own");
            Check(Throw(rate, side, 40, true).hit == fist.hit, "and a fist is none of that");
            g_crates = 1;
        }
}

// The sphere finds a crate, and the game does not agree to a hit.
void Denied() {
    Game game;
    ds2::FistBlows blows;
    std::string line, told;
    game.query = [](const auto&, std::uint64_t) { return ds2::FistTouch{.who = 3ull << 56, .denied = true}; };
    for (std::uint64_t passed = 0; passed < 1600; passed += 16) {
        const auto now = 7000 + passed;
        const core::Vec3 fist{.12f, .30f + .60f * std::min(1.f, static_cast<float>(passed) / 240), 1.25f};
        if (passed == 160) game.Begin();
        game.Frame(&blows, now, .016f);
        for (const auto joint : {20, 40}) game.Pose(joint, joint == 40 ? fist - core::Vec3{0, .08f, 0} : core::Vec3{-.12f, .22f, 1.25f});
        blows.Feel({now, game.player.at(), {core::Vec3{-.12f, .30f, 1.25f}, fist}, 1, true, {}, game.body});
        blows.Answer(now, passed == 112 ? std::optional<std::size_t>{1} : std::nullopt, line);
        told += line;
    }
    Check(told.find("\"denied_kind\": 3") != std::string::npos && told.find("touched nobody") != std::string::npos &&
              blows.Status(9000).find("\"denied_kind\": 3") != std::string::npos, ("the log says who was there and was not hit: " + told).c_str());
}

// What a trial reads that goes up to somebody.
void Nearest() {
    ds2::FistBlows blows;
    ds2::FistBlows::Hands hands{7000, 0x1000, {}, 2};
    hands.hurt = true;
    hands.body.position = {-2700, -1200, 110};
    hands.enemies.count = 2;
    hands.enemies.at[0] = {-2690, -1200, 110}, hands.enemies.at[1] = {-2703.5, -1201, 110.25};
    blows.Feel(hands);
    Check(blows.Status(7050).find("\"hurt\": true, \"nearest\": [-2703.50, -1201.00, 110.25]") != std::string::npos, "the nearest one's place, and that a hit holds the player");
    Check(blows.Status(7200).find("nearest") == std::string::npos, "but not from an old list");
}

void Hurt() {
    for (const int rate : {30, 60, 90})
        for (const std::size_t side : {0u, 1u})
            for (const std::uint64_t holds : {300u, 540u, 600u}) {
                const auto r = Throw(rate, side, holds, true, true, true, false, Held::Told);
                Check(r.hits == 1 && r.hit && *r.hit >= 110 + holds && *r.hit <= 110 + holds + 150, "a punch of somebody who is hit counts as he is free again");
                Check(r.touches == (side ? std::array{0u, 1u} : std::array{1u, 0u}), "and his hand feels it");
                Check(!Throw(rate, side, holds, true, false, true, false, Held::Told).hits, "where the fist went, and nowhere else");
            }
    const auto counts = [](std::uint64_t holds) { return Throw(60, 1, holds, true, true, true, false, Held::Told).hits != 0; };
    for (const auto holds : {700u, 870u, 1190u}) Check(!counts(holds), "a hit that holds him longer has no blow come after it");
    g_wait = 1200;
    Check(counts(870) && counts(1190), "the number says how long");
    g_wait = 0;
    Check(!counts(500), "and 0 that none waits");
    g_wait = core::ThrownFist::kHurtMs, g_gone = true;
    Check(!counts(500), "nor does one hit where nobody is in reach any more");
    g_gone = false;
    Check(!Throw(60, 1, 870, true, true, true, false, Held::Untold).hits, "a blow that begins as late for another reason is not for that fist");
}

void Misses() {
    for (const std::size_t side : {0u, 1u}) {
        const auto wide = Throw(72, side, 40, true, false);
        Check(!wide.hits && wide.touches == std::array{0u, 0u}, "a fist that touches nobody hits nobody");
        // The animation has the hands, and one is at the body long before the game would count it.
        const auto theirs = Throw(72, side, 40, true, false, false);
        Check(theirs.hit && *theirs.hit >= 430, "then the player's fist opens nothing, and the hit comes in the game's time");
    }
}

// The hit part of the game's own animation is still there, for the button and for a fist the mod could not follow.
void Native() {
    Game game;
    ds2::FistBlows blows;
    game.Pose(20, {0, .8f, 1.25f});
    game.Begin();
    for (int i = 0; i < 60; ++i) game.Frame(&blows, 5000 + i * 16, .016f);
    Check(game.hits.size() == 1 && game.hits[0] >= 5000 + 290 - 16, "the button's blow hits in its own time");
    std::string line;
    Check(blows.Answer(6000, {}, line).touches == std::array{1u, 0u}, "and the hand it used feels it");
    Check(blows.Answer(6000, {}, line).blows == 1, "one blow");
    game.Begin();
    for (int i = 0; i < 60; ++i) game.Frame(&blows, 6000 + i * 16, .016f);
    Check(blows.Answer(7000, {}, line).blows == 2, "a new row begins with a blow of its own");
}

// One hand and then the other, `gap` ms later, through everything between the tracked fists and the game: poses at 90 Hz,
// the game's updates at a rate of their own, and its next blow only once the animation of this one is `next` old.
struct Pair {
    std::vector<std::uint64_t> began, hits;  // from the first motion; a blow that begins afresh is one more
    std::uint64_t touched = 0, left = 0;     // the second fist, at the body for the first and the last time
    std::array<unsigned, 2> touches{};
    unsigned counted = 0;  // the blows, as the headset hears of them
    int late = 0;  // samples with B down when the second fist was no longer of use
    std::array<std::uint64_t, 2> told{};  // when the game's side heard of the first fist and of the second
};
// `held`: a hit that the player took holds him until then, and the game begins nothing.
Pair OneTwo(int rate, int phase, std::size_t first, float next, std::uint64_t gap = 330, bool second = true,
            float comes = 0, std::uint64_t held = 0) {
    constexpr std::uint64_t kStart = 9'000'000;
    Game game;
    game.next = next;
    game.comes = comes;
    game.foe = {0, .85f, 1.33f};
    ds2::FistBlows blows;
    blows.HearLend(&g_lend);
    core::PunchMotion motion;
    xr::FistStrike strike;
    core::PadKeys keys;
    Pair pair;
    std::string line;
    std::array<core::Vec3, 2> fists{};
    std::uint64_t now = 0, free = 0, thrown = 0;
    const auto ask = [&](const std::string& request) {
        const auto order = core::ParseFists(request);
        if (order->striking && *order->striking != first) thrown = now;
        if (order->striking) pair.told[*order->striking != first] = now - kStart - 400;
        return core::FistReply(blows.Answer(now, order->striking, line));
    };
    int poses = 0, updates = 0;
    for (std::uint64_t ms = 0; ms < 2600; ++ms) {
        now = kStart + ms;
        const bool hurt = held && ms < 400 + held;
        if (ms * 90 / 1000 >= static_cast<std::uint64_t>(poses)) {
            ++poses;
            core::GripSample hands{now};
            hands.curls.fill({1, .9f, 0});
            for (std::size_t side = 0; side < 2; ++side) {
                const float t = (static_cast<float>(ms) - 400 - (side == first ? 0 : static_cast<float>(gap))) / 1000;
                const float u = side != first && !second ? 0 : std::clamp(t < .22f ? t / .22f : 1 - (t - .22f) / .26f, 0.f, 1.f);
                const float out = .5f * u * u * u * (10 + u * (6 * u - 15)), x = side ? .21f : -.21f;
                hands.grips[side] = core::Pose{{}, {x, -.27f, -.17f - out}};
                fists[side] = {x, .17f + out, 1.33f};
            }
            const bool punch = strike.Strike(ask, now, {}, hands, motion);
            keys = {};
            keys.left_trigger = keys.right_trigger = 255;
            if (strike.Apply(now, punch, !hurt && !game.blow && free && now - free >= 40, false, keys)) keys.buttons |= core::kPadB;
            if (keys.left_trigger) free = 0;
            else if (!free) free = now;
            pair.late += thrown && now - thrown > core::ThrownFist::kRowMs && (keys.buttons & core::kPadB);
            if (core::Length(fists[1 - first] - game.foe) <= .25f + .06f) {
                pair.left = ms - 400;
                if (!pair.touched) pair.touched = pair.left;
            }
        }
        if ((ms + phase) * rate / 1000 < static_cast<std::uint64_t>(updates)) continue;
        ++updates;
        const bool fresh = !std::exchange(game.button, (keys.buttons & core::kPadB) != 0) && game.button;
        if (!game.blow && fresh && !hurt) {
            game.Begin();
            game.began.push_back(now);
        } else {
            game.Lend(blows, now);
            game.Frame(&blows, now, 1.f / rate);
        }
        game.Pose(20, fists[0] - core::Vec3{0, .08f, 0});
        game.Pose(40, fists[1] - core::Vec3{0, .08f, 0});
        ds2::FistBlows::Hands felt{now, game.player.at(), {fists[0], fists[1]}, 1, true, {}, game.body};
        felt.hurt = hurt;
        blows.Feel(felt);
    }
    for (const auto& begun : {game.began, game.again})
        for (const auto at : begun) pair.began.push_back(at - kStart - 400);
    std::ranges::sort(pair.began);
    for (const auto at : game.hits) pair.hits.push_back(at - kStart - 400);
    const auto report = blows.Answer(now, {}, line);
    pair.touches = report.touches, pair.counted = report.blows;
    return pair;
}

void Row() {
    for (const int rate : {30, 45, 60})
        for (const std::size_t first : {0u, 1u})
            for (int phase = 0; phase < 1000 / rate; phase += 3) {
                for (const std::uint64_t gap : {200u, 250u, 330u, 400u})
                    for (const float next : {.20f, .30f, .40f, .45f, .50f, .55f, .60f}) {
                        const auto two = OneTwo(rate, phase, first, next, gap);
                        Check(two.began.size() == 2, "two fists, two blows, however late the animation lets the second begin");
                        Check(two.counted == 2, "and the headset hears of each once");
                        Check(!two.late, "no press for a fist that is of no more use");
                        // The game names the limb in the first sweep, so the fist counts from the second. And an update sees
                        // the hands as the one before it posed them.
                        const std::uint64_t updates = 2 * (1000 / rate + 1), soon = two.began[1] + updates;
                        // It may have been at the body while the first blow was still on, and home again when its own began.
                        char at[160];
                        std::snprintf(at, sizeof at, "each hand hits once, the same body: %zu hits, %u and %u, %llu ms apart, the next after %.2f s, %d updates, phase %d",
                                      two.hits.size(), two.touches[0], two.touches[1], static_cast<unsigned long long>(gap), next, rate, phase);
                        Check(two.hits.size() == 2 && two.touches == std::array{1u, 1u}, at);
                        Check(two.hits[1] <= std::max(soon, two.touched + updates + 12), "the second as soon as its blow is on");
                    }
                // The game took the second one while the first was still at its end, and its animation came half a second later.
                const auto waits = OneTwo(rate, phase, first, .30f, 330, true, .45f);
                Check(waits.began.size() == 2 && waits.hits.size() == 2 && waits.touches == std::array{1u, 1u}, "a blow that has to wait still hits");
                const auto one = OneTwo(rate, phase, first, .10f, 330, false);
                Check(one.began.size() == 1 && one.counted == 1 && one.hits.size() == 1, "one fist never gives two blows");
            }
}

// "The punch hits at once, also while the blow holds me." The game begins none then, so the fist has one lent to it.
void Lent() {
    g_lend = 1;
    for (const int rate : {30, 45, 60, 90}) {
        for (const std::size_t side : {0u, 1u}) {
            for (const std::uint64_t holds : {300u, 870u, 1190u}) {
                const auto r = Throw(rate, side, holds, true, true, true, false, Held::Told);
                Check(r.lent && r.hits == 1 && r.hit && r.touched && *r.hit <= *r.touched + 80, "a punch of somebody who is hit hits as it touches, and once");
                Check(r.touches == (side ? std::array{0u, 1u} : std::array{1u, 0u}), "and his hand feels it");
            }
            Check(!Throw(rate, side, 870, true, false, true, false, Held::Told).hits, "where the fist went, and nowhere else");
            const auto away = Throw(rate, side, 540, true, true, false, false, Held::Told);
            Check(!away.lent && !away.hit, "a hand that is not drawn at the fist has none lent, and waits as before");
            Check(Throw(rate, side, 40, true).hits == 1, "and nobody lends one to a player whom nothing holds");
            for (const std::uint64_t holds : {300u, 540u}) {
                const auto gloved = Throw(rate, side, holds, true, true, true, true, Held::Told);
                Check(gloved.lent && gloved.hits == 1 && *gloved.hit <= *gloved.touched + 80, "so does one with the power glove on");
            }
        }
        for (const std::uint64_t gap : {200u, 280u, 400u}) {
            const auto two = OneTwo(rate, 0, 1, .5f, gap, true, 0, 2000);
            Check(two.hits.size() == 2 && two.touches == std::array{1u, 1u} && two.counted == 2 && two.began.size() == 2, "two punches of that time, two hits");
            Check(two.hits[1] <= two.touched + 80 && two.hits[1] < 2000, "each at once");
        }
        // Thrown just before he is free: the game's own row begins after it, and is a new one.
        for (std::uint64_t held = 300; held <= 1000; held += 50) {
            const auto two = OneTwo(rate, 0, 1, .5f, 280, true, 0, held);
            Check(two.hits.size() == 2 && two.touches == std::array{1u, 1u} && two.counted == 2, "also around the moment in which the hit lets go of him");
        }
    }
    // Always, as every opening starts: with nothing that holds him the game does not begin one either.
    g_lend = 2;
    for (const std::size_t side : {0u, 1u})
        for (const bool glove : {false, true}) {
            const auto r = Throw(72, side, 200, true, true, true, glove);
            Check(r.lent && r.hits == 1 && *r.hit <= *r.touched + 80, "at 2 a punch has one before the game could begin its own");
        }
    for (const int rate : {30, 60, 90}) {
        const auto two = OneTwo(rate, 0, 1, .5f, 330);
        Check(two.hits.size() == 2 && two.counted == 2 && two.touches == std::array{1u, 1u}, "at 2 every punch has one");
    }
    g_lend = 0;
}

// Both thrown while a hit holds him: each waits for itself. In the end every blow has its fist, and none is without one.
void HurtRow() {
    for (const int rate : {30, 60, 90})
        for (const std::size_t first : {0u, 1u})
            for (const float next : {.20f, .30f, .45f})
                for (std::uint64_t held = 300; held <= 1500; held += 40) {
                    const auto two = OneTwo(rate, 0, first, next, 280, true, 0, held);
                    const bool each = two.began.size() == two.hits.size() && two.touches[0] + two.touches[1] == two.hits.size();
                    // How many of the two the hit lets go of soon enough after their throw, a few frames more or less.
                    const auto soon = [&](std::uint64_t most) { return (held <= two.told[0] + most) + (held <= two.told[1] + most); };
                    const std::size_t least = soon(core::ThrownFist::kHurtMs - 40), most = soon(core::ThrownFist::kHurtMs + 40);
                    const auto late = [&](std::size_t i) { return two.began.size() == 1 && two.began[0] > std::max<std::uint64_t>(two.told[i], held) + 130; };
                    Check(!late(0) || !late(1), "the only blow comes as the hit lets go of him, and no later");
                    const bool enough = two.hits.size() <= most && (two.hits.size() >= least || (next <= .20f && two.hits.size() + 1 == least));
                    if (!each || !enough)
                        std::fprintf(stderr, "held %llu ms, %d updates, the next after %.2f s: %zu blows, %zu hits, %u and %u, told at %llu and %llu\n", static_cast<unsigned long long>(held), rate,
                                     next, two.began.size(), two.hits.size(), two.touches[0], two.touches[1], static_cast<unsigned long long>(two.told[0]), static_cast<unsigned long long>(two.told[1]));
                    Check(each, "two punches of somebody who is hit give no blow without a fist");
                    Check(enough, "and they count as he is free again, if that is soon");
                }
}

// The headset's side hears of a blow some frames late, so its button is still down as the animation of that blow comes on. That gives
// no blow more: in the simulator (S094) two fists had three. With punch.single at 0, where the second fist needs the button.
void Spent() {
    const std::atomic<double> row = 0;
    for (const float late : {0.f, .1f}) for (const bool counts_after : {false, true}) {
        Game game;
        game.next = .3f, game.counts_after = counts_after;
        ds2::FistBlows blows;
        blows.HearSingle(&row);
        std::string line;
        blows.Feel({5000, game.player.at(), {core::Vec3{}, core::Vec3{}}, 1, true, {}, game.body});
        blows.Answer(5000, 1, line);
        game.Begin();
        for (std::uint64_t now = 5016; now < 8000; now += 16) {
            if (now == 5320) blows.Answer(now, 0, line), game.late = late;
            game.button = now < 5144 || (now >= 5400 && now < 5560);
            game.Frame(&blows, now, .016f);
        }
        const auto count = blows.Answer(8000, {}, line).blows;
        if (count != 2) std::fprintf(stderr, "%u blows, the animation %.1f s late, the button counted %s\n", count, late, counts_after ? "after it" : "before it");
        Check(count == 2, "a button that is down for one blow gives one");
    }
}

// Pressed once more by nobody's fist, it does give one, and the log of the punch says so.
void Unasked() {
    for (const bool more : {false, true}) {
        Game game;
        game.next = .3f;
        ds2::FistBlows blows;
        std::string line, told;
        blows.Feel({5000, game.player.at(), {core::Vec3{}, core::Vec3{}}, 1, true, {}, game.body});
        blows.Answer(5000, 1, line);
        game.Begin();
        for (std::uint64_t now = 5016; now < 8000; now += 16) {
            game.button = more && now >= 5400 && now < 5416;
            game.Frame(&blows, now, .016f);
            if (blows.Answer(now, {}, line); !line.empty()) told = line;
        }
        Check(!told.empty() && (told.find("\"unasked\": 1") != told.npos) == more, "the line says whether a blow came that no fist asked for");
        Check((told.find("\"unasked_ms\": 400, \"button_ms\": 16") != told.npos) == more, "and when, and how long the button had been down");
    }
}

// With punch.single at 0. Where each punch has a blow of its own one that waits keeps its turn, as punch_row_tests.cpp has it.
void Talk() {
    const std::atomic<double> row = 0;
    Game game;
    ds2::FistBlows blows;
    blows.HearSingle(&row);
    std::string line;
    Check(!blows.Answer(5000, {}, line).reachable && line.empty(), "nothing is known before the hands are posed");
    ds2::FistBlows::Hands hands{5000, game.player.at(), {core::Vec3{}, core::Vec3{}}, 1, true, {}, game.body};
    blows.Feel(hands);
    Check(blows.Answer(5100, {}, line).reachable == true, "an enemy in reach");
    Check(!blows.Answer(5101, {}, line).reachable, "an old list says nothing");
    hands.at = 5200, hands.listed = 0, hands.in_reach = false;
    blows.Feel(hands);
    Check(blows.Answer(5200, 1, line).reachable == false && line.empty(), "nobody left");
    game.Begin();
    Check(!blows.Answer(5210, {}, line).fighting, "no fight yet");
    game.Frame(&blows, 5220, .016f);
    Check(blows.Answer(5230, {}, line).fighting && !blows.Answer(5330, {}, line).fighting, "a fight lasts as long as its updates");
    Check(blows.Answer(5900, {}, line).touches == std::array{0u, 0u} && line.empty(), "the punch may still be under way");
    blows.Answer(6200, {}, line);
    Check(line.starts_with("fists: right {\"missed\": \"the fist touched nobody\", \"sweeps\": 1, \"by_fist\": 0, \"by_game\": 0"), "one line tells what became of it");
    blows.Answer(6300, {}, line);
    Check(line.empty(), "once");
    blows.Answer(6400, 0, line);
    blows.Answer(6700, 1, line);
    Check(line.starts_with("fists: left {\"missed\": \"another punch took its place\""), "the next punch closes the last");
    blows.Answer(8000, {}, line);
    Check(line.starts_with("fists: right {\"missed\": \"the game began no blow\""), "and a punch that the game does nothing with says so");
    // Three quick ones in a row of blows whose animation goes on. The one that is on begins afresh for each.
    hands.listed = 1, hands.in_reach = true;
    const auto quick = [&](std::uint64_t from) {
        std::vector<std::string> told;
        hands.at = from;
        blows.Feel(hands);
        for (std::uint64_t now = from; now < from + 3000; now += 16) {
            game.Frame(&blows, now, .016f);
            const auto at = now - from;
            blows.Answer(now, at == 16 || at == 512 ? std::optional<std::size_t>(1) : at == 256 ? std::optional<std::size_t>(0) : std::nullopt, line);
            if (!line.empty()) told.push_back(line);
        }
        Check(told.size() == 3, "a line for each of three");
        return told;
    };
    for (const auto& one : quick(9000))
        Check(one.find("another punch took its place") == one.npos && one.find("\"again\": 1") != one.npos, "none of them has to go");
    // Where the animation is none of the row any more, the first waits, and the last has the place behind it.
    game.Begin();
    game.plugin.In<std::uint8_t>(0x1D0) = game.plugin.In<std::uint8_t>(0x1D3) = 1;
    game.tags = false;
    Check(quick(15000)[0].starts_with("fists: left {\"missed\": \"another punch took its place\""), "the one in the middle had to go");
    blows.Forget();
    Check(!blows.Answer(6710, {}, line).reachable && !blows.Answer(6710, {}, line).fighting, "a mod that stopped knows nobody");

    // Somebody else's blow, or a state of another kind, passes through.
    int calls = 0;
    game.state.In<Address>(0) = 7;
    blows.Update(6800, game.state.bytes.data(), game.player.at(), kTables, [&] { ++calls; });
    blows.Update(6800, nullptr, 0, kTables, [&] { ++calls; });
    Check(calls == 2 && !blows.Answer(6800, {}, line).fighting, "the game's update always runs, and only the player's blow counts");
}

// The fist goes past somebody, 40 cm beside its way, and is a long arm further when the game begins to look. The player
// runs `runs` metres a second to the right meanwhile, and the model's space goes with him.
struct Past {
    bool along = true, lost = false, known = false;
    double runs = 0;
    float foe_runs = 0;
    std::size_t side = 1;
};
struct Passed {
    std::size_t hits = 0;
    core::Vec3 push{};
    bool stranger = false;  // whether a look on behalf of somebody else was sent along the fist
    std::string line;
};
Passed GoPast(const Past& p) {
    constexpr std::uint64_t kStart = 8'000'000;
    Game game;
    game.along = p.along;
    game.opens = 0;
    game.body = {{4000, -3000, 70}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};  // he looks along -x of the world
    const auto from = game.body.position;
    const core::Vec3 start{.2f, .2f, 1.3f}, reach{0, .9f, 0}, foe{.55f, .65f, 1.2f};
    const auto world = [&](core::Vec3 v) { return game.body.right * v.x + game.body.forward * v.y + game.body.up * v.z; };
    ds2::FistBlows blows;
    std::string line;
    Passed out;
    int calls = 0;
    for (int i = 0; i <= 60; ++i) {
        const auto now = kStart + i * 11;
        const float t = static_cast<float>(i) * .011f, u = std::clamp((t - .05f) / .15f, 0.f, 1.f);
        const auto moved = game.body.right * static_cast<float>(p.runs * t);
        game.body.position = {from[0] + moved.x, from[1] + moved.y, from[2]};
        const core::Vec3 carried{static_cast<float>(p.runs) * t, 0, 0};
        const auto fist = start + reach * u - carried;                                // of the room, in his moving space
        game.foe = foe + core::Vec3{p.foe_runs * std::max(0.f, t - .10f), 0, 0} - carried;
        game.Pose(p.side ? 40 : 20, fist - core::Vec3{0, .08f, 0});
        game.Pose(p.side ? 20 : 40, {0, .2f, 1.0f});
        ds2::FistBlows::Hands hands{now, game.player.at(), {}, 1, true, {}, game.body};
        if (!(p.lost && i >= 10 && i <= 16)) hands.knuckles[p.side] = fist;
        if (p.known) {
            const auto at = world(game.foe);
            hands.enemies.count = 1, hands.enemies.who[0] = kFoe;
            hands.enemies.at[0] = {game.body.position[0] + at.x, game.body.position[1] + at.y, game.body.position[2] + at.z};
        }
        blows.Feel(hands);
        const ds2::FistBlows::Look look = [&](const auto&) { return ++calls, std::optional<ds2::FistTouch>{}; };
        Check(!blows.Follow(game.plugin.bytes.data(), {}, .2f, look), "outside of a blow nothing goes along the fist");
        if (i == 14) blows.Answer(now, p.side, line);
        if (i == 16) game.Begin();
        if (game.blow && i > 16)
            blows.Update(now, game.state.bytes.data(), game.player.at(), kTables, [&] {
                out.stranger |= blows.Follow(&game, {}, .2f, look) || blows.Follow(nullptr, {}, .2f, look);
                auto& age = game.plugin.In<float>(0x208);
                age += .011f;
                game.Update(&blows, now);
            });
    }
    Check(!calls, "and nobody else's look does");
    out.hits = game.hits.size();
    if (out.hits) out.push = game.body.Direction(game.pushes[0]);
    blows.Answer(kStart + 5000, {}, line);
    out.line = line;
    return out;
}

void Along() {
    for (const std::size_t side : {0u, 1u}) {
        const auto hit = GoPast({.side = side});
        Check(hit.hits == 1 && !hit.stranger, "somebody whom the fist only passed is hit, once");
        Check(hit.push.y > .1f && std::abs(hit.push.x) < .02f, "and pushed the way it went");
        Check(hit.line.find("\"by_fist\": 1") != hit.line.npos && hit.line.find("\"looks\": 1,") == hit.line.npos, "the log knows it was the fist, on its way");
    }
    Check(!GoPast({.along = false}).hits, "the game alone looks where the fist is by now");
    for (const double runs : {-5., 5.}) Check(GoPast({.runs = runs}).hits == 1, "the way is one through the world, however fast he runs");
    Check(!GoPast({.lost = true}).hits, "a hand that was lost on the way has no way");
    Check(!GoPast({.foe_runs = 6}).hits && GoPast({.known = true, .foe_runs = 6}).hits == 1, "it goes along with an enemy who ran on");
    Check(!GoPast({.known = true, .foe_runs = 14}).hits, "but not to one who is out of it");
}

}  // namespace

int main() {
    Lands();
    Gloved();
    Crates();
    Denied();
    Nearest();
    Hurt();
    Lent();
    Misses();
    Along();
    Native();
    Row();
    HurtRow();
    Spent();
    Unasked();
    Talk();
}
