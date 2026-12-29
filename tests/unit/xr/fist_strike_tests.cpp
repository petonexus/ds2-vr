// From the moving fist to the attack button, with a simulated game response.
#include "xr/fist_strike.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "fist strike: %s\n", why);
    std::exit(1);
}

// The game's side. It takes a closed index for a hand on a strap, frees the hands some time after the triggers are let go,
// and starts its blow some time after B goes down on two free hands.
struct Game {
    std::optional<bool> enemy = true;
    std::uint64_t frees_ms = 60, begins_ms = 30;
    bool fighting = false, knows = true;
    std::array<unsigned, 2> touches{};
    std::vector<std::string> asked;

    std::uint64_t now = 0;
    std::optional<std::uint64_t> pulled, let_go, pressed;
    std::vector<std::uint64_t> blows;
    std::uint64_t lets = 0;    // when the animation of the blow that is on lets the next one follow
    std::uint64_t thrown = 0;  // when the last fist was announced
    std::uint64_t there = 0;   // when the player's own way takes an enemy to his fists
    unsigned most = core::ThrownFist::kHurtMs;    // how long after the throw that may end for a punch to wait for it
    std::uint64_t hurt_from = 0, hurt_until = 0;  // a hit that he took holds him, and the game takes no button for a blow
    // The blow that is on can begin afresh for a new fist: the game's side says so at once, and one of its updates later it has, or not.
    bool again = false, begins_again = true;
    std::uint64_t slow = 33;
    std::optional<std::uint64_t> afresh;
    bool refuses = false; // a blow is to be lent to him who is hit, and the game's side has none to give: he wears the power glove
    bool single = false;  // every fist has a blow of its own, and each reply says whether one still waits for it

    xr::FistStrike::Ask Ask() {
        return [this](const std::string& request) -> std::string {
            asked.push_back(request);
            if (afresh && now >= *afresh) blows.push_back(now), afresh.reset();
            const bool striking = core::ParseFists(request)->striking.has_value();
            if (striking) thrown = now;
            if (striking && again && begins_again) afresh = now + slow;
            if (!knows) return R"({"ok": true})";
            core::FistReport report{enemy, fighting, touches, static_cast<unsigned>(blows.size())};
            if (there && there <= now + core::kMeetsMs) report.meets.fill(static_cast<unsigned>(there > now ? there - now : 0));
            report.again = (again && (striking || (single && afresh))) || (refuses && Hurt() && now - thrown <= core::ThrownFist::kLastsMs);
            report.given = single && !striking && !afresh && !blows.empty() && blows.back() >= thrown;
            report.hurt = Hurt() ? most : 0;
            return core::FistReply(report);
        };
    }
    bool Hurt() const { return now >= hurt_from && now < hurt_until; }
    bool Bare() const { return !fighting && !Hurt() && let_go && now - *let_go >= frees_ms; }
    void Take(const core::PadKeys& keys) {
        const bool pull = keys.left_trigger > 30 || keys.right_trigger > 30;
        if (pull) let_go.reset();
        else if (!let_go) let_go = now;
        const bool b = (keys.buttons & core::kPadB) != 0;
        if (b && !pressed && (Bare() || fighting)) pressed = now;
        if (!b) pressed.reset();
        if (pressed && fighting && (now < lets || now - *pressed >= 200)) return;
        if (pressed && now - *pressed >= begins_ms && (blows.empty() || now - blows.back() > 250)) blows.push_back(now);
    }
};

struct Player {
    Game game;
    core::PunchMotion motion;
    xr::FistStrike strike;
    std::uint64_t now = 444'313'000;
    int rate = 72;
    std::size_t side = 1;
    float grip = .9f, index = 1;
    bool lost = false, straps = false, walks = false;
    bool nobody = false;  // the hands do something else, so they strike nobody
    bool deaf = false;    // once a fist is thrown the game's side is not asked any more, as while the player turns
    std::uint64_t first_b = 0, stood = 0;  // since they were last set to 0: the first frame of B, and of the stick held
    int b_frames = 0, trigger_frames = 0;
    std::uint64_t down = 0, longest = 0, last_b = 0;  // B: since when it is down, its longest press, and its last frame
    std::array<int, 2> felt{};

    void Frame(float out) {
        now += 1000 / rate;
        game.now = now;
        core::GripSample hands{now};
        hands.curls.fill({index, grip, 0});
        hands.grips = {core::Pose{{}, {-.21f, -.27f, -.17f}}, core::Pose{{}, {.21f, -.27f, -.17f}}};
        hands.grips[side]->position.z -= out;
        if (lost) hands.grips[side].reset();
        const bool bare_or_strap = !game.fighting;
        bool punch = false;
        if (deaf && game.thrown) motion.Cancel();
        else if (bare_or_strap || strike.Engaged(now)) punch = strike.Strike(game.Ask(), now, {}, hands, motion, walks, false, nobody);
        else {
            motion.Cancel();
            strike.Cancel();
        }
        core::PadKeys keys;
        keys.left_trigger = keys.right_trigger = static_cast<std::uint8_t>(255 * index);
        if (strike.Apply(now, punch, game.Bare(), straps, keys)) keys.buttons |= core::kPadB;
        const bool b = (keys.buttons & core::kPadB) != 0;
        b_frames += b;
        if (b && !first_b) first_b = now;
        if (strike.Holds(now) && !stood) stood = now;
        Check(!b || strike.Holds(now), "never B with the stick pushed");
        Check(!strike.RunsOn(now) || (!b && !strike.Holds(now) && !keys.left_trigger && !keys.right_trigger), "who runs on has the triggers let go, and nothing stops him");
        if (!(keys.buttons & core::kPadB)) down = 0;
        else {
            if (!down) down = now;
            last_b = now;
            longest = std::max(longest, now + 1000 / rate - down);
        }
        trigger_frames += keys.left_trigger || keys.right_trigger;
        Check(!(keys.buttons & core::kPadB) || !(keys.left_trigger || keys.right_trigger), "never B with a trigger");
        game.Take(keys);
        const auto ticks = strike.TakeTouches();
        for (std::size_t i = 0; i < 2; ++i) felt[i] += ticks[i].amplitude > 0;
    }
    void Rest(std::uint64_t ms) {
        for (const auto until = now + ms; now < until;) Frame(0);
    }
    // 45 cm out in 220 ms and back in 260, as in the recogniser's own tests. Gives how far out the fist was at the blow.
    std::optional<float> Punch(float reach = .45f) {
        const auto start = now, before = game.blows.size();
        std::optional<float> at;
        for (;;) {
            const float t = static_cast<float>(now - start) / 1000;
            if (t > .48f) return at;
            const float u = t < .22f ? t / .22f : 1 - (t - .22f) / .26f;
            const float v = std::clamp(u, 0.f, 1.f), out = reach * v * v * v * (10 + v * (6 * v - 15));
            Frame(out);
            if (!at && game.blows.size() > before) at = t < .22f ? out : -out;  // negative on the way back
        }
    }
};

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_strike_times.inl"

void HisSession() {
    for (const int rate : {30, 45, 72, 90, 120})
        for (const std::size_t side : {0u, 1u}) {
            Player him;
            him.rate = rate;
            him.side = side;
            him.Rest(300);
            int out = 0;
            for (const auto at : kHis) {
                if (him.now + 200 < at) him.Rest(at - 200 - him.now);
                const auto blow = him.Punch();
                Check(blow.has_value(), "each of his twelve punches begins a blow");
                out += *blow > 0;
            }
            Check(him.game.blows.size() == kHis.size(), "one blow for each punch");
            Check(rate < 72 || out == static_cast<int>(kHis.size()), "and it begins before the arm is all the way out");
            Check(him.trigger_frames > 0, "between them the closed index holds on, or shields");
        }
}
#endif

// The game's list leaves out some whom its blow can hit, and measures to the middle of a big one. So "nobody in reach" may
// keep a short stroke from counting, never a whole punch.
void Unlisted() {
    for (const int rate : {30, 45, 72, 90, 120})
        for (const std::size_t side : {0u, 1u}) {
            Player him;
            him.rate = rate;
            him.side = side;
            him.game.enemy = false;
            him.Rest(300);
            const int rest = him.trigger_frames;
            for (int i = 0; i < 3; ++i) {
                him.Punch(.22f);
                him.Rest(600);
            }
            Check(!him.b_frames && him.game.blows.empty(), "a short stroke with nobody in reach is only a moving hand");
            Check(rest > 0 && him.trigger_frames > 3 * rest, "and the triggers stay the player's");
            const char* mine = side ? "fists right" : "fists left";
            Check(!std::ranges::count(him.game.asked, mine), "nor is a blow announced");
            for (int i = 1; i <= 3; ++i) {
                Check(him.Punch().has_value(), "a whole punch is never swallowed, whatever the list says");
                Check(std::ranges::count(him.game.asked, mine) == i, "and the game is told once, and which hand");
                him.Rest(600);
            }
        }
}

void Air() {
    Player near;
    near.Rest(300);
    Check(near.Punch(.22f).has_value(), "an enemy in reach is hit by the short stroke");
    // Nobody can say whether the game's list works: the whole stroke strikes, as before.
    for (const bool knows : {false, true}) {
        Player him;
        him.game.knows = knows;
        him.game.enemy.reset();
        him.Rest(300);
        Check(him.Punch().has_value(), "without an answer a punch still attacks");
        Check(him.trigger_frames > 0, "and the straps work until it");
    }
}

void Straps() {
    // A fist that jerks 7 cm before an enemy, and is no punch.
    const auto jerk = [](bool straps, float grip) {
        Player him;
        him.straps = straps;
        him.grip = grip;
        him.Rest(500);
        const int rest = him.trigger_frames;
        Check(rest >= 36, "a fist on guard keeps the triggers");
        him.trigger_frames = 0;
        for (const float out : {.02f, .045f, .07f, .07f, .07f, .07f, .07f, .07f}) him.Frame(out);
        Check(!him.b_frames, "and strikes nobody");
        const int kept = him.trigger_frames;
        him.Rest(400);
        him.trigger_frames = 0;
        for (int i = 0; i < 5; ++i) him.Frame(0);
        Check(him.trigger_frames == 5, "whatever it was, the triggers come back");
        return kept;
    };
    Check(jerk(false, .9f) <= 2, "the triggers are let go as the fist leaves");
    Check(jerk(true, .9f) == 8, "but not from a player who is falling");
    Check(jerk(false, .3f) == 8, "nor from an open hand");
}

void Touch() {
    Player him;
    him.game.touches = {4, 9};  // hits from before this lease
    him.Rest(300);
    Check(him.felt == std::array{0, 0}, "old hits are not felt");
    Check(him.Punch().has_value(), "a punch");
    him.game.fighting = true;
    him.Frame(.3f);
    ++him.game.touches[1];
    him.Frame(.3f);
    him.Frame(.3f);
    him.Frame(.3f);
    Check(him.felt == std::array{0, 1}, "the hand that hit feels it once, with the game's own hands busy");
    him.game.knows = false;
    him.Frame(.3f);
    him.game.knows = true;
    him.Frame(.3f);
    Check(him.felt == std::array{0, 1}, "a reply that says nothing is no new hit");
    him.game.touches = {5, 11};
    him.Frame(.2f);
    Check(him.felt == std::array{1, 2}, "both at once, one pulse each");
}

// A second blow while the game is still in the first. Its hands are busy then, and were what stopped the next punch.
void Row() {
    Player him;
    him.Rest(300);
    Check(him.Punch().has_value(), "the first");
    him.game.fighting = true;
    him.side = 0;
    him.b_frames = 0;
    Check(him.Punch().has_value() && him.b_frames > 0, "the other hand goes on with the game's row of blows");
    Check(him.b_frames * 1000 / him.rate <= 170, "in a press the game still accepts");
    him.game.fighting = false;
    him.Rest(800);
    him.game.fighting = true;  // a row of blows that no fist began, as with the button
    him.b_frames = 0;
    him.Punch();
    Check(!him.b_frames, "the button's own fight is not taken over");
}

// The next blow of a row waits for the animation, and one press is over before it. B comes back until the game has begun.
void Late() {
    for (const int rate : {45, 72, 90, 120})
        for (const int lets : {0, 200, 300, 350, 400, 700, -1}) {
            Player him;
            him.rate = rate;
            him.Rest(300);
            Check(him.Punch().has_value(), "the first");
            him.game.fighting = true;
            him.game.lets = lets < 0 ? ~0ull : him.now + lets;
            him.side = 0;
            him.longest = 0;
            const auto before = him.game.blows.size();
            him.Punch();
            him.Rest(900);
            Check(him.game.blows.size() == before + (lets < 0 ? 0 : 1), "the other fist gives one blow, however late the game lets it");
            Check(him.longest > 0 && him.longest < 200, "in presses that the game still accepts");
            Check(him.last_b <= him.game.thrown + core::ThrownFist::kRowMs, "and none once the fist is of no more use");
        }
}

// He is hit as he punches, or just before. The game takes no blow of his until he has stood that out, and he wants the punch to count.
void Hurt() {
    std::uint64_t latest = 0;
    for (const int rate : {30, 45, 72, 90, 120})
        for (const std::size_t side : {0u, 1u})
            for (const std::uint64_t comes : {0, 90, 130, 170, 220, 300})
                for (const std::uint64_t holds : {100, 101, 300, 301, 540, 541, 700, 701, 870, 1190}) {
                    Player him;
                    him.game.refuses = holds % 2;  // it changes nothing: he waits, and has his blow as soon
                    him.rate = rate;
                    him.side = side;
                    him.Rest(300);
                    him.game.hurt_from = him.now + comes, him.game.hurt_until = him.now + comes + holds;
                    him.Punch();
                    him.Rest(1500);
                    Check(him.game.blows.size() <= 1, "a punch of somebody who is hit has one blow only");
                    const bool before = !him.game.blows.empty() && him.game.blows[0] < him.game.hurt_from;
                    const auto lets = him.game.hurt_until - std::min(him.game.hurt_until, him.game.thrown), frame = 1000ull / static_cast<unsigned>(rate) + 1;
                    if (before) continue;
                    if (lets > him.game.most + frame) {
                        Check(him.game.blows.empty(), "none that comes long after his hand");
                        continue;
                    }
                    if (lets + frame > him.game.most) continue;
                    Check(!him.game.blows.empty(), "and has it when the hit lets go of him soon");
                    const auto at = him.game.blows[0];
                    Check(at >= him.game.hurt_until, "not while the hit holds him");
                    latest = std::max(latest, at - him.game.hurt_until);
                }
    std::printf("a punch that waited begins its blow %llu ms after the hit at the latest\n", static_cast<unsigned long long>(latest));
    Check(latest <= 130, "but as soon as he is free");
    for (const bool comes_back : {false, true})
        for (const bool off : {false, true}) {
            Player him;
            him.Rest(300);
            if (off) him.game.most = 0;
            him.game.hurt_from = him.now, him.game.hurt_until = him.now + 600;
            him.Punch();
            him.game.enemy = false;
            him.Rest(60);
            him.game.enemy = comes_back;
            him.b_frames = 0;
            him.Rest(1000);
            Check(him.game.blows.size() == (comes_back && !off) && (him.b_frames != 0) == (comes_back && !off), "it needs somebody in reach as the hit ends, and the number that is not 0");
        }
    for (const std::uint64_t holds : {870, 3000}) {
        Player him;
        him.Rest(300);
        him.game.hurt_from = him.now, him.game.hurt_until = him.now + holds;
        him.Punch();
        him.b_frames = 0;
        him.Rest(holds + 1000);
        Check(him.game.blows.empty() && !him.b_frames, "a fist does not wait for whoever is down");
        Check(him.Punch().has_value(), "and the next one is a new one");
    }
    Player him;
    him.Rest(300);
    him.game.hurt_from = him.now, him.game.hurt_until = him.now + 620;
    him.Punch();
    him.side = 0;
    him.Punch();
    him.Rest(1500);
    Check(him.game.blows.size() == 2, "two fists of that time, two blows");
}

int pairs = 0;

// While the next blow of the row has to wait, the one that is on begins afresh for a new fist. B would only ask for one blow more, with
// no fist for it.
void Again() {
    for (const int rate : {30, 45, 72, 90, 120})
        for (const bool begins : {true, false}) {
            Player him;
            him.rate = rate;
            him.Rest(300);
            Check(him.Punch().has_value(), "the first");
            him.game.fighting = him.game.again = true;
            him.game.begins_again = begins;
            him.game.lets = ~0ull;
            him.side = 0;
            him.first_b = him.game.thrown = 0;
            him.Punch();
            him.Rest(200);
            Check(him.game.thrown > 0, "the other hand goes on in the row of blows");
            if (begins) Check(!him.first_b && him.game.blows.size() == 2, "and has its blow without the button");
            else Check(him.first_b >= him.game.thrown + xr::FistStrike::kAgainMs && him.first_b <= him.game.thrown + 200, "or else B goes down a moment later");
            him.Rest(1000);
            him.first_b = him.game.thrown = 0;
            him.side = 1;
            him.game.begins_again = him.deaf = true;
            him.Punch();
            him.Rest(300);
            Check(him.game.thrown > 0 && !him.first_b, "no B on an old count: whether the blow has begun is not known");
        }
    // One of the game's updates may be late. The reply goes on to say that the fist waits, and B stays up for all of that time. And the
    // blow of the fist before may be counted together with this one's.
    for (const int rate : {30, 72, 120}) {
        Player him;
        him.rate = rate;
        him.game.single = true;
        him.Rest(300);
        Check(him.Punch().has_value() && him.b_frames > 0, "the first needs the button");
        him.game.fighting = him.game.again = true;
        him.game.lets = 0;  // the game would take a button for its next blow at once
        for (int more = 0; more < 4; ++more) {
            him.side = him.side ? 0 : 1;
            him.game.slow = more == 2 ? 250 : 33;
            him.b_frames = 0;
            const auto before = him.game.blows.size();
            him.Punch();
            him.Rest(100);
            Check(him.game.blows.size() == before + 1 && !him.b_frames, "each fist after it has one blow, and never the button");
        }
        him.game.fighting = him.game.again = false;
        him.Rest(700);
        him.b_frames = 0;
        Check(him.Punch().has_value() && him.b_frames > 0, "out of the row it needs the button again");
    }
    Player him;
    him.nobody = true;
    him.Rest(300);
    him.Punch();
    Check(!him.game.thrown && !him.b_frames && him.game.blows.empty(), "the game is not told of a hand that strikes nobody");
}

// Every fist has a blow with no move of the player: no button at all, and he walks on. Only where the game's side cannot give it does B ask
// the game for its own, with the stick let go before it as ever.
void NoMove() {
    for (const int rate : {30, 45, 72, 90, 120})
        for (const bool walks : {false, true})
            for (const bool gives : {true, false}) {
                Player him;
                him.rate = rate, him.walks = walks;
                him.game.again = him.game.single = true, him.game.begins_again = gives;
                him.Rest(300);
                for (int more = 0; more < 3; ++more) {
                    him.side = more % 2 ? 1 : 0;
                    him.first_b = him.stood = 0;
                    const auto before = him.game.blows.size();
                    him.Punch();
                    him.Rest(600);
                    Check(him.game.blows.size() == before + 1, "each fist has one blow");
                    if (gives) Check(!him.first_b && !him.stood, "with no button, and nothing that stops him");
                    else Check(him.first_b && him.stood && (!walks || him.first_b >= him.stood + xr::FistStrike::kStandsMs), "or the button, once he stands");
                }
            }
}

// He walks or runs at somebody and strikes on the way. B stops him, so it waits until the man is at the fist.
void OnTheWay() {
    for (const int rate : {30, 45, 72, 90, 120})
        for (const std::uint64_t comes : {0, 60, 120, 200, 260, 400}) {
            const std::uint64_t frame = 1000 / rate + 1;
            Player him;
            him.rate = rate;
            him.walks = true;
            him.game.enemy = false;
            him.Rest(300);
            him.game.there = him.now + 120 + comes;
            him.first_b = him.stood = 0;
            him.Punch();
            him.Rest(300);
            const auto thrown = him.game.thrown, waits = std::min(std::max(him.game.there, thrown), thrown + 250);
            Check(him.game.blows.size() == 1 && thrown, "one blow");
            Check(him.stood + frame >= waits && him.stood <= waits + frame, "he goes on until the man is there, or a quarter of a second");
            Check(him.first_b >= him.stood && him.first_b <= std::max(waits + 40, thrown + him.game.frees_ms) + 2 * frame, "and strikes at once then, with the hands long free");
        }
    const auto at_once = [](Player& him, const char* why) {
        him.first_b = 0;
        him.game.there = him.now + 400;
        him.Punch();
        Check(him.first_b && him.first_b <= him.game.thrown + him.game.frees_ms + 2 * (1000 / him.rate + 1), why);
    };
    Player stands;
    stands.Rest(300);
    at_once(stands, "a player who stands does not wait for somebody who comes");
    Player row;
    row.walks = true;
    row.Rest(300);
    Check(row.Punch().has_value(), "the first");
    row.game.fighting = true;
    row.side = 0;
    at_once(row, "nor does the next blow of a row, where he stands already");
    // One hand and then the other, while the first still has B down or has just had it, and the man is not there yet. The game
    // did not take the first.
    for (const int rate : {45, 72, 90, 120}) for (const std::uint64_t after : {300, 320, 340, 380}) {
        core::PunchMotion motion;
        xr::FistStrike strike;
        std::uint64_t now = 50'000, thrown[2]{}, last = 0, longest = 0, down = 0, up = 0;
        int count = 0;
        const auto ask = [&](const std::string& request) {
            if (core::ParseFists(request)->striking && count < 2) thrown[count++] = now;
            core::FistReport report{false, false, {}, 0};
            report.meets.fill(240);  // he keeps out of reach
            report.gaps.fill(.9f);
            return core::FistReply(report);
        };
        const auto began = now + 400;
        while (now < began + 1000) {
            now += 1000 / rate;
            core::GripSample hands{now};
            hands.curls.fill({1, .9f, 0});
            for (std::size_t side = 0; side < 2; ++side) {
                const float t = static_cast<float>(now) - static_cast<float>(began + (side ? after : 0));
                const float u = std::clamp(t < 160 ? t / 160 : 1 - (t - 160) / 120, 0.f, 1.f);
                hands.grips[side] = core::Pose{{}, {side ? .20f : -.20f, -.27f, -.17f - .45f * u * u * (3 - 2 * u)}};
            }
            const bool punch = strike.Strike(ask, now, {}, hands, motion, true);
            core::PadKeys keys;
            const bool b = strike.Apply(now, punch, true, false, keys);
            Check(!b || strike.Holds(now), "never B with the stick pushed, in a row either");
            if (count == 2) {
                Check(!strike.RunsOn(now), "the second of two does not run on, where the first has stopped him");
                if (b && !up) up = now;
            }
            if (!b) down = 0;
            else {
                if (!down) down = now;
                longest = std::max(longest, now - down);
                last = now;
            }
        }
        if (count < 2 || thrown[1] < thrown[0] + 250 || thrown[1] >= thrown[0] + 450) continue;
        ++pairs;
        Check(longest + 1000 / rate + 1 >= xr::FistStrike::kPressMs, "no press is cut short");
        Check(up && up <= thrown[1] + 80 && last <= thrown[1] + 200, "and the second has its own B at once");
    }
    Check(pairs >= 8, "two in a row on the run");
    Player alone;
    alone.walks = true;
    alone.Rest(300);
    alone.first_b = 0;
    alone.Punch();
    Check(alone.first_b && alone.first_b <= alone.game.thrown + alone.game.frees_ms + 30, "nor a punch at nobody");
}

void Lost() {
    Player him;
    him.Rest(300);
    for (int i = 1; i <= 3; ++i) him.Frame(.03f * i);
    him.lost = true;
    for (int i = 0; i < 5; ++i) him.Frame(.1f);
    him.lost = false;
    for (int i = 0; i < 5; ++i) him.Frame(.4f);
    Check(!him.b_frames && him.game.blows.empty(), "a stroke with the hand lost in it does not strike");
    him.Rest(400);
    Check(him.Punch().has_value(), "the next one does");
    him.Rest(700);
    Player busy;
    busy.game.frees_ms = 1000;  // the game never frees the hands in time
    busy.Rest(300);
    busy.game.let_go.reset();
    busy.straps = true;
    busy.Punch();
    Check(!busy.b_frames, "no late blow once the wait is over");
    busy.game.frees_ms = 60;
    busy.Rest(500);
    Check(!busy.b_frames, "and none left over");
}

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
    HisSession();
#endif
    Unlisted();
    Air();
    Straps();
    Touch();
    Row();
    Again();
    NoMove();
    Late();
    Hurt();
    OnTheWay();
    Lost();
}
