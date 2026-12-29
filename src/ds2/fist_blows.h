// What becomes of the player's punches: from the fist that is thrown to the hit the game counts. All times are passed in,
// and the game's own update of a blow is a call, so an offline test can stand in for the game.
//
// The game begins a blow some 100 ms after the fist has left, and looks only where the fist is then. The fist of a hook, or
// of a player who runs past, has touched somebody by that time and is away again. So its way is kept, and the first look of
// a blow goes along all of it, from where the stroke began to where the fist is now. Later looks go on from there. An enemy
// whom the fist touched may have run on since: that part of the way goes along with him.
//
// The game's sphere is 40 cm wide. So a sphere of the size of a fist goes first, and finds the place where the fist meets the
// body. Only once the fist has come to its end, with nobody touched, do wider ones go along its way.
//
// A blow is given where the fist lands, and not where it stood before: beside somebody the hands on guard touch him already. So
// the small sphere begins once the fist has gone out some way. In the headset session S017 four of 13 hits were given
// at the guard.
//
// Fists are faster than the game's row of blows, whose next one waits some 0.6 s for the animation. Nobody sees that animation here.
// So a fist that comes sooner has the blow that is on begin afresh. In the headset session S024 he threw five punches in
// 1.5 s, and three of them counted.
//
// And so does every other fist, for as long as the game is in its row: one blow for each punch, and never the game's next one, which
// may be a kick. In the headset session S014 three of 11 punches in 6 s hit, as the others waited for the animation of a next
// blow that B had asked for, up to 34 updates each. A blow that has begun afresh is young, and the game does not leave its row as the
// animation of a young one ends. So once the fist is done the blow gets its true age back, or is over if its animation was.
//
// One punch, one reaction. What an enemy carries is a target of its own, and he does not feel a blow at it. So a fist that met
// such a thing goes on for him, and he takes the blow from the side of the thing. Once he has it, the game's own sphere, at the
// limb of its animation, hits nobody more in that blow. In the headset session S011 seven of 15 punches ended at the
// thing, and the machine answered to the game's own hit 0.3 s later, straight from ahead.
//
// A crate in the hand is swung as a fist is thrown, and the game has a blow of its own for it that hits some 0.4 s after the button. It
// goes the same way: the first look goes along all of the swing, only with a sphere as wide as a crate.
//
// All of that leaves the player where the game's first blow has put him. As a blow of the game comes on, its animation turns him to his target
// and carries him up to it, and a blow that begins afresh has no new animation. In the headset sessions S008 and S010
// all 29 fists that the game began a blow for hit, and 7 of 15 that had one afresh: whoever is hit goes back, and the player stays. So, as
// an experiment (HearCombo), a fist that was thrown into a row has it go on once the fist is done, and the third punch is the game's kick.
//
// The game's own blow takes the player's arms, turns him and steps up to his target. He wants his body and his view to stay where they are
// (headset session S019: 23 punches into the air, and each was an attack of the game's). So every fist has a blow lent to it,
// see decima::LentBlow, with no move of the player at all. What the step was good for is lost with it, and in its place a fist that has met
// nobody looks on to an enemy ahead of it, see HearReach. Where none can be lent the button asks the game for its own, as before.
//
// While a hit that the player took holds him, the game does not even ask whether a blow may begin: of its actions the one that is hit
// comes first. A lent blow hits at once then too. Where that cannot be the fist waits, and has its blow as he is free again, along the way
// that it went. It does so only when that is soon, and with an enemy still in reach then.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/fists.h"
#include "core/pose.h"
#include "decima/arm_pose.h"
#include "decima/melee.h"
#include "ds2/fist_touch.h"

namespace ds2 {

class FistBlows {
public:
    static constexpr std::uint64_t kFreshMs = 100;  // posed fists and the enemy list are of this moment, or say nothing
    static constexpr std::uint64_t kButtonMs = 45;  // how old the button is that the game takes at most: one of its updates and a sample
    static constexpr std::uint64_t kStrokeMs = 250;  // how long before it is recognised a stroke may have begun
    static constexpr float kSteadyM = .15f;          // a way as long as this says where the fist went
    struct Size {
        float share, step;  // of the game's own sphere of 20 cm; metres between two looks, never more than its radius
    };
    static constexpr std::array<Size, 3> kSizes{{{.3f, .06f}, {.6f, .12f}, {1, .15f}}};
    // With a crate, whose first sphere is another than its later ones: metres in place of the share. A small case reaches some 30 cm
    // from the hand, and the last is the game's own first sphere.
    static constexpr std::array<Size, 2> kCrateSizes{{{.30f, .15f}, {.50f, .25f}}};
    static constexpr std::uint64_t kOutMs = 160;     // after it is recognised a stroke goes out for as long as this at most
    static constexpr float kGoesOut = .0012f;        // metres per millisecond: a fist slower than this has come to its end
    static constexpr float kLeavesM = .08f;          // how far out, from the body, before what it touches is hit
    static constexpr float kTouchM = .55f;           // level, from a fist to the middle of somebody it may be touching
    static constexpr float kRanM = .80f;             // farther than this he is out of it, whatever touched him
    static constexpr float kCarriesM = .90f;         // level, from a thing that a fist met to the middle of whoever carries it

    using Place = std::array<double, 3>;  // in the world

    // The posed hands of one update, and who is near.
    struct Hands {
        std::uint64_t at = 0;
        std::uintptr_t player = 0;
        std::array<std::optional<core::Vec3>, 2> knuckles{};  // in the model's space
        std::optional<std::size_t> listed;                    // enemies in the game's list, wherever they are
        bool in_reach = false;
        std::array<std::optional<float>, 2> gaps{};  // from each fist to the nearest of them
        decima::BodyFrame body{};                    // of the same update
        decima::MeleeTargets enemies{};              // the list itself
        bool hurt = false;                           // a hit holds the player
    };
    void Feel(const Hands& hands);
    // At 0 a blow with a crate stays the game's own, as if nobody had told of the swing. Without a value it does not.
    void HearCrates(const std::atomic<double>* on) { crates_ = on; }
    // How long after the throw the end of a hit may come for the punch to wait for it, in milliseconds. 0: it waits for none. Without a
    // value it is core::ThrownFist::kHurtMs.
    void HearWait(const std::atomic<double>* ms) { wait_ = ms; }
    // At 0 only a fist that comes too soon for the game's next blow has the one that is on begin afresh, and others ask for that next one.
    // Without a value every fist does.
    void HearSingle(const std::atomic<double>* on) { single_ = on; }
    // At 1 the row goes on after a fist that was thrown into it, and the third of left, right and one more is the game's kick, with an enemy
    // in its list. At 2 also with nobody there, for a trial. At 0, and without a value, neither.
    void HearCombo(const std::atomic<double>* how) { combo_ = how; }
    // The game asks whether the blow that it is about to begin is one of the power glove, whose row has no kick. True while it is to be a kick.
    bool Kicks(std::uint64_t now) const;
    // Whether a fist may have a blow that the game itself does not begin: at 1 while a hit holds the player, at 2 always. At 0, and without
    // a value, never.
    void HearLend(const std::atomic<double>* how) { lend_ = how; }
    // How far, in level centimetres, a fist with such a blow may have ended from the middle of an enemy ahead of it and still hit him. At 0,
    // and without a value, only where it went.
    void HearReach(const std::atomic<double>* cm) { reach_ = cm; }
    // On the game's thread, once in each update of the player: now a blow is to be lent to the fist, or the one that it has goes on. Then
    // Update comes with `lent`. If it does not, the fist waits for the game as any other.
    bool Lends(std::uint64_t now);
    // It could not be lent. Unless a hit holds the player, the fist does not wait for it long: the button is still there.
    void Refuse(std::uint64_t now);
    unsigned HitWait() const {
        constexpr double kMostMs = 1200;  // later than this a blow has nothing to do with the fist
        const auto* ms = wait_.load();
        const double wait = ms ? ms->load() : static_cast<double>(core::ThrownFist::kHurtMs);
        return wait > 0 ? static_cast<unsigned>(std::min(wait, kMostMs)) : 0;
    }

    // The headset's side asks, and may say that a hand strikes, or the crate in it. `line` gets what became of a punch, once it is over.
    core::FistReport Answer(std::uint64_t now, std::optional<std::size_t> striking, std::string& line, bool crate = false);

    // Around the game's own update of a row of blows. `update` always runs exactly once. But with `lent` the game is in none, and it runs
    // only for a fist that can have it.
    void Update(std::uint64_t now, void* state, std::uintptr_t player, const decima::MeleeTables& tables,
                const std::function<void()>& update, bool lent = false);
    // On the game's update thread, inside the native update to which the glove effect belongs.
    std::optional<std::size_t> LentGloveHand() const { return following_.glove_hand; }
    // One look of the game at one place.
    struct Glance {
        Place at{};
        core::Vec3 way{};  // where the fist went there, or nothing for the push of the game's own blow
        float size = 1;    // of the sphere, as a share of the game's own
        FistAim aim{};
        bool hits = true;  // or it only sees who is there
    };
    // Inside that update, when the game is about to look for somebody within `radius` of `own` on behalf of `asker`. Calls `look` along the
    // way of the fist instead, until somebody is hit. True when the game's own look is not wanted any more. `look` may say
    // what it hit.
    using Look = std::function<std::optional<FistTouch>(const Glance& glance)>;
    bool Follow(const void* asker, const Place& own, float radius, const Look& look);
    // The move that the game last chose for the button, by its own number. For the log.
    void Began(std::uint64_t at, std::uint8_t move);
    // The game is about to say whether a blow may begin. True while a fist is out, which it should not refuse for the lean.
    bool Thrown(std::uint64_t now) const;
    void Leans(float lean);  // how far the player leaned then. For the log

    void Forget();  // the hands and the punch, never the counts of touches and blows
    std::string Status(std::uint64_t now) const;

private:
    // For the log and a trial. Nothing in the mod depends on it.
    struct Outcome {
        unsigned thrown = 0, sweeps = 0, by_fist = 0, by_game = 0;
        std::array<unsigned, 5> refused{};      // updates of a blow that the fist could not use, by reason
        std::optional<std::uint64_t> after_ms;  // from the throw to the hit at the fist
        unsigned looks = 0;                     // places along the way
        std::optional<std::uint64_t> past_ms;   // how long ago the fist was where it hit
        float size = 0;                         // of the sphere that hit
        std::optional<core::Vec3> at{};         // the fist there, from the player's own body: right, ahead, up
        std::optional<FistTouch> touch{};       // and what it met there
        std::optional<unsigned> move;           // what the game began for it: 1 is its row of blows
        std::optional<float> gap;               // from the fist to the nearest enemy as it was thrown
        std::optional<unsigned> meets;          // and how long until he would be at it
        float lean = 0;                         // the farthest that the player leaned while the game was asked, 1 is the limit
        std::optional<FistTouch> thing{};       // what the fist met before any body
        std::optional<float> behind;            // and how far from the way of the fist the body was then hit
        std::optional<float> on;                // or how far on from it, with nothing met before
        unsigned again = 0;                     // the blow before began afresh for it
        unsigned lent = 0;                      // it had one that the game did not begin
        std::optional<unsigned> row;            // the blow that the game's row was to go on to for it: 2 and more is a kick
        std::optional<std::uint64_t> row_ms;    // and how long the animation took to come on, if it did
        unsigned unasked = 0;                   // the game went on to one more blow after its own, with no fist for it
        std::uint64_t unasked_ms = 0;           // so long after the throw
        std::optional<float> button{};          // and for how many seconds B had been down then, if it was
        bool crate = false;                     // not a fist, but the crate in that hand
        bool hurt = false;                      // it had to wait for the end of a hit that the player took
        bool turned = false;                    // or no body was found, and the game's own hit came from that side
        std::optional<FistTouch> spared{};      // whom the game's own sphere would have hit after the fist
        std::optional<FistTouch> denied{};      // who was there, and the game did not agree to a hit
        const char* missed = nullptr;           // why it hit nobody
        std::string Text() const;
    };
    // One that was thrown while the one before still waits for its blow. The game's row takes them in turn.
    struct Punch {
        std::uint64_t at = 0;
        std::size_t side = 0;
        std::uint64_t until = 0;  // how long it waits for the end of a hit that the player took
        Outcome outcome;
        bool third = false;       // it is to be the kick
    };
    void Take(const Punch& punch, bool row);  // from now on `thrown_` is this one
    void TakeNext();
    void Close();                             // the line of `thrown_`, which is over
    const char* Missed() const;               // why that one hit nobody
    void Tell(const Punch& punch);

    struct Step {
        std::uint64_t at = 0;
        Place place{};
        std::uint64_t who = 0;  // an enemy so near that the fist may touch him, and where he was
        Place him{};
        core::Vec3 way{};       // where the stroke went there
        core::Vec3 own{};       // the same place as the player's own body has it
    };
    // The way of one fist through the world, a point for every 5 cm or so.
    struct Way {
        std::array<Step, 48> steps;
        std::size_t count = 0;
        void Add(const Step& step);
        core::Vec3 Heading(std::size_t from) const;
        bool GoesOut(std::uint64_t since) const;  // the fist still travels, and not back to where it was then
        std::uint64_t Leaves(std::uint64_t thrown) const;  // when the fist of that stroke had left the place where it began
        core::Vec3 Stroke(std::uint64_t thrown) const;     // from there to where it was farthest out on the level, as his own body has it
    };
    Step WithHim(Step step) const;
    std::optional<std::size_t> Beside(const Place& at, float within) const;  // the nearest enemy of the list, on the level
    std::optional<unsigned> Meets(std::size_t side, std::uint64_t now) const;

    // Where the player and the enemies stood in the last moments: how fast they come together.
    struct Stood {
        std::uint64_t at = 0;
        Place player{};
        decima::MeleeTargets enemies{};
    };
    void Stand(const Hands& hands);
    // Whom or what the tracked fist has hit in the present blow, and where it was then.
    struct Met {
        std::uintptr_t plugin = 0;
        std::uint64_t who = 0;
        bool body = false;
        Step at{};
    };
    // Belongs to the thread that runs the game's update, from its beginning to its end.
    struct Following {
        const void* state = nullptr;
        std::uintptr_t player = 0, plugin = 0;
        const decima::MeleeTables* tables = nullptr;
        core::Vec3 out{};  // the whole stroke so far, turned as he stands and without his own way
        std::array<Step, 48> steps;
        std::size_t count = 0;
        std::array<std::uint64_t, 2> from{};  // the way before this has been looked along: with a fist's size, and with wider ones
        bool ended = false;                   // the fist has come to its end
        bool crate = false;                   // and it has a crate
        bool quiet = false;                   // this blow only brings the player along: its fist has hit already
        bool lent = false;                    // and this one leaves him where he is
        std::optional<std::size_t> glove_hand;
        std::uint64_t now = 0;
        unsigned looks = 0;
        std::optional<std::uint64_t> past;
        float size = 0;
        Place hit{};
        std::optional<FistTouch> touch;
        decima::BlowHits before{};            // whom the blow has hit
        std::optional<Met> met;
        std::optional<FistTouch> thing, spared, denied;
        std::optional<float> behind, on;
        bool landed = false, turned = false;  // the fist hit a body, or the game's own sphere did from the side of the thing
    };
    bool Strikes(Following& f, Glance glance, const Step& step, const Look& look) const;
    bool LookAlong(Following& f, std::uint64_t from, const Size& size, const Look& look) const;
    bool LookBehind(Following& f, const Look& look) const;
    bool LookOn(Following& f, const Look& look) const;
    // Level from that point to the middle of this enemy, and at him alone. How far it went until he was hit.
    std::optional<float> LookTo(Following& f, Step step, std::size_t him, const Look& look) const;

    bool Crates() const {
        const auto* on = crates_.load();
        return !on || *on != 0;
    }

    bool Single() const {
        const auto* on = single_.load();
        return !on || *on != 0;
    }
    double Combo() const {
        const auto* how = combo_.load();
        return how ? how->load() : 0;
    }
    bool ForSomebody() const { return Combo() >= 2 || (Combo() > 0 && hands_.enemies.count); }
    bool RowGoesOn(std::uint64_t now, const void* state, std::uintptr_t player, const decima::MeleeTables& tables, const decima::Blow& blow);
    bool Afresh() const;  // the blow that is on can begin afresh for a fist
    static constexpr std::uint64_t kTriesMs = 100;  // how long a fist waits for a lent blow: the hand may be posed there a moment later
    bool Lendable(std::uint64_t now) const;  // the present punch can have a blow that the game does not begin
    bool MayYet(std::uint64_t now) const;    // it cannot now, as when the hand is lost for a frame, but B is not to go down for that
    void GiveUp(std::uint64_t now);          // it has waited that long: from now on it is B's alone, also with the hand back

    std::atomic<const std::atomic<double>*> crates_ = nullptr, wait_ = nullptr, single_ = nullptr, lend_ = nullptr, combo_ = nullptr, reach_ = nullptr;
    mutable std::mutex lock_;
    Hands hands_;
    core::EnemyWatch watch_;
    core::ThrownFist thrown_;
    std::optional<Punch> next_;
    bool on_ = false;  // the blow that the game agreed to for `thrown_` has come on
    std::array<Way, 2> ways_;
    std::array<Stood, 12> stood_;  // oldest first
    std::size_t stands_ = 0;
    std::array<std::uint64_t, 2> followed_{};  // the way of the present punch has been looked along up to here: as in Following
    Following following_;
    std::optional<Met> met_;
    std::optional<std::uint64_t> fighting_;
    std::optional<decima::Blow> blow_;  // as the last update found it
    std::uint64_t in_vain_ = 0;         // the punch for which it did not begin afresh
    std::uint64_t lent_ = 0;            // the punch that has a blow which the game did not begin
    std::uint64_t refused_ = 0;         // and the one that could not have it
    core::PunchRow row_;
    std::uint64_t third_ = 0, kicked_ = 0, stepped_ = 0;  // the punch that is to be a kick, and those for which the row was asked to go on
    std::uint64_t cut_ = 0;                                // and the one for which the row of the glove ended
    // The game's row is to go on to another blow, whose animation has not come on yet.
    struct Asked {
        std::uint64_t at, fist;
        std::uint8_t to;
        bool quiet;
    };
    std::optional<Asked> asked_;
    bool quiet_ = false;                             // see Following
    std::array<unsigned, 2> row_asked_{}, row_came_{};  // the second blow and the kick, for a trial
    float lost_ = 0;                    // seconds of age that it has lost by beginning afresh
    bool ended_ = false;                // and its animation has ended since
    unsigned blows_ = 0;
    std::array<unsigned, 2> touches_{};
    Outcome all_, last_;
    std::optional<std::size_t> told_;  // the hand of `thrown_`, until its line is given
    std::vector<std::string> lines_;
};

}  // namespace ds2
