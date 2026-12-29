// "Body still, and the blow counts." His own strokes with a blow that the game does not begin: no button, no attack of the game's, which would
// turn him and step up to the enemy, and he goes on walking as he was. In the headset session S019 each of 23 punches into the
// air was such an attack.
#include "practice_punch.h"

namespace {

constexpr std::array<std::array<int, 3>, 5> kTimings{{{30, 30, 0}, {30, 90, 11}, {72, 30, 11}, {72, 60, 5}, {120, 120, 0}}};

template <typename Each>
void All(const Trial& like, const Each& each) {
    for (const auto& punch : PracticePunches())
        for (const auto& [rate, updates, phase] : kTimings)
            for (const bool stick : {false, true}) {
                Trial trial = like;
                trial.rate = rate, trial.updates = updates, trial.phase = phase, trial.stick = stick;
                each(punch, trial, Throw(punch, trial));
            }
}

void Still() {
    for (const float turned : {0.f, 30.f, -30.f})
        All({.turned = turned, .lends = true}, [](const RecordedPunch& punch, const Trial&, const Outcome& o) {
            Check(o.punches == 1 && o.hits == 1 && o.touches[punch.side] == 1, "each of his strokes hits once, and the hand that struck feels it");
            Check(!o.moved && !o.other_move, "with nothing asked of the game, and nothing that stops him");
            Check(o.line.find("\"lent\": 1") != o.line.npos && o.line.find("\"move\"") == o.line.npos, "as the log says");
        });
    All({.lends = false}, [](const RecordedPunch&, const Trial&, const Outcome& o) { Check(o.hits == 1 && o.moved, "as it was: the game attacks for it"); });
}

void InTheAir() {
    int thrown = 0;
    All({.lends = true, .farther = 6, .reach = 90}, [&](const RecordedPunch&, const Trial&, const Outcome& o) {
        thrown += static_cast<int>(o.punches);
        Check(!o.moved && !o.other_move && !o.hits, "a punch at nobody moves nothing, and hits nobody");
    });
    Check(thrown >= 30, "and some of them are punches there too");
}

// Where none can be lent the button is still there, soon enough for the same fist.
void Refused() {
    All({.lends = true, .refuses = true}, [](const RecordedPunch&, const Trial&, const Outcome& o) {
        Check(o.hits == 1 && o.moved && !o.other_move, "a fist that has none lent has the game's own");
        Check(o.line.find("\"lent\"") == o.line.npos, "and the log does not say otherwise");
    });
    const std::atomic<double> lend{2};
    for (const bool hurt : {false, true}) {
        ds2::FistBlows blows;
        blows.HearLend(&lend);
        std::string line;
        const auto feel = [&](std::uint64_t now) { blows.Feel({.at = now, .player = 1, .knuckles = {core::Vec3{}, core::Vec3{}}, .listed = 1, .in_reach = true, .hurt = hurt}); };
        feel(5000);
        Check(blows.Answer(5000, 1, line).again && blows.Lends(5000), "no button for a fist that is to have one lent");
        blows.Refuse(5050);
        Check(blows.Lends(5050) && blows.Answer(5050, {}, line).again, "his hand may be drawn there a moment later");
        feel(5100);
        blows.Refuse(5100);
        const auto then = blows.Answer(5100, {}, line);
        Check(blows.Lends(5100) == hurt && then.again == hurt && !then.given, "then the button, but not while a hit holds him: it would be of no use");
    }
}

// The hand can be lost for a frame or two. That is no reason for the button, which would turn him and take him along.
void Lost() {
    const std::atomic<double> lend{2};
    for (const bool stale : {false, true})
        for (const std::uint64_t lost : {20u, 60u, 160u}) {
            ds2::FistBlows blows;
            blows.HearLend(&lend);
            std::string line;
            const auto feel = [&](std::uint64_t at, bool there) {
                const auto fist = there ? std::optional(core::Vec3{}) : std::nullopt;
                blows.Feel({.at = at, .player = 1, .knuckles = {fist, fist}, .listed = 1, .in_reach = true});
            };
            const std::uint64_t kThrown = 5000;
            const auto gone = [&] { stale ? feel(kThrown - 200, true) : feel(kThrown, false); };
            gone();
            Check(blows.Answer(kThrown, 1, line).again && !blows.Lends(kThrown), "a fist whose hand is lost waits for it, with no button");
            bool pressed = false;
            for (std::uint64_t after = 10; after < lost; after += 10) {
                const bool again = blows.Answer(kThrown + after, {}, line).again;
                Check(again == (after < 100), "but not for long");
                pressed |= !again;
            }
            feel(kThrown + lost, true);
            const bool again = blows.Answer(kThrown + lost, {}, line).again;
            Check(blows.Lends(kThrown + lost) == !pressed && again == !pressed, "it has the lent blow or the button, never both");
        }
}

// What the step of the game's own attack was good for. An enemy who stands a little farther than the arm goes is hit all the same.
void Reach() {
    int thrown = 0;
    for (const float farther : {.35f, .55f}) {
        All({.lends = true, .farther = farther, .reach = 90}, [&](const RecordedPunch& punch, const Trial&, const Outcome& o) {
            thrown += static_cast<int>(o.punches);
            Check(o.hits == o.punches && !o.moved, "who stands ahead of the fist is hit, once");
            if (o.hits) Check(o.touches[punch.side] == 1 && o.line.find("\"on_cm\": ") != o.line.npos, "by that hand, and the log says how far on he was");
        });
        All({.lends = true, .farther = farther}, [](const RecordedPunch&, const Trial&, const Outcome& o) { Check(!o.hits, "at 0 the fist hits only where it went"); });
    }
    Check(thrown >= 200, "nearly all of these are punches");
    All({.lends = true, .farther = 1, .reach = 90}, [](const RecordedPunch&, const Trial&, const Outcome& o) { Check(!o.hits, "but nobody who is out of it"); });
    All({.lends = false, .farther = .55f, .reach = 90}, [](const RecordedPunch&, const Trial&, const Outcome& o) { Check(!o.hits, "nor has the game's own attack any of it: that one steps up to him"); });
    // One who stands beside him is not ahead of a fist that goes straight on, nor one who is only beside the fist, however near.
    constexpr std::uint64_t kNow = 7000;
    const std::atomic<double> lend{2}, reach{90};
    struct Stands {
        core::Vec3 foe;
        bool hit;
        std::optional<core::Vec3> beside;  // somebody else, nearer to the fist
        bool first = false;                // who comes first in the game's list
    };
    constexpr core::Vec3 kBeside{.74f, .58f, 1.25f};
    for (const auto& [foe, hit, beside, first] : {Stands{{.1f, 1.3f, 1.25f}, true, {}}, Stands{{.9f, -.1f, 1.25f}, false, {}}, Stands{kBeside, false, {}},
                                                  Stands{{.12f, 1.39f, 1.25f}, true, kBeside, true}, Stands{{.12f, 1.39f, 1.25f}, true, kBeside, false}}) {
        Game game;
        ds2::FistBlows blows;
        blows.HearLend(&lend);
        blows.HearReach(&reach);
        game.foe = foe;
        std::string line;
        for (std::uint64_t now = kNow; now < kNow + 700; now += 10) {
            const float out = std::min(.3f + .003f * static_cast<float>(now - kNow), .6f);
            const core::Vec3 fist{.12f, out, 1.25f}, other{-.12f, .3f, 1.25f};
            game.Lend(blows, now);
            game.Pose(40, fist), game.Pose(20, other);
            ds2::FistBlows::Hands hands{now, game.player.at(), {other, fist}, 1, true, {}, game.body};
            const std::size_t his = beside && first ? 1 : 0;
            hands.enemies.count = beside ? 2 : 1, hands.enemies.who[his] = kFoe;
            hands.enemies.at[his] = {foe.x, foe.y, 0};
            if (beside) hands.enemies.who[1 - his] = kFoe + 1, hands.enemies.at[1 - his] = {beside->x, beside->y, 0};
            blows.Feel(hands);
            if (now == kNow + 50) blows.Answer(now, 1, line);
        }
        Check(game.hits.size() == (hit ? 1u : 0u), "whom the stroke goes at, and not who is beside it");
    }
}

}  // namespace

int main() {
    Still();
    InTheAir();
    Refused();
    Lost();
    Reach();
}
