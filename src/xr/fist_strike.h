// A bare-handed blow, from the moving fist to the game's attack button. The game says whether an enemy is in reach. With
// one there, the button goes down while the fist still travels. Otherwise the whole stroke is asked for, and it always
// counts: the game's list leaves out some whom its blow can hit.
//
// A real fist closes the index too, and the game takes that for a hand on a strap and refuses to strike. So the triggers
// are let go for the blow, already as the fist begins to move before an enemy, and B waits until the hands are free. A fist
// that only stands on guard keeps its triggers: the player may be holding on, or shielding.
//
// Fists are faster than the game's row of blows. While the game is in it, its side has the blow that is on begin afresh for each new
// fist, and B stays up: it would only ask for one blow more. Where that cannot be, the fist waits for the end of the blow before, and
// one more behind it.
//
// While a hit that the player took holds him, the game asks for no blow. The fist waits for the end of that, and B with it.
//
// The game's side may give a fist its blow with no move of the player at all, see ds2::FistBlows::HearLend. While it says so, B stays up and
// he goes on walking as he was. Only where it cannot does B ask the game, with all that follows here.
//
// B stops a player who walks or runs, and the blow of one who runs at somebody leaves before he is there. So while the game says
// that somebody is about to be at the fist, the player runs on, with the triggers already let go, and B waits for him. Then the
// stick is let go a moment before B, as the game begins another move for a B that it gets with a stick still pushed. B may not come
// sooner for the arm that is still on its way out: the player then stops short, and strokes that he recorded hit nobody.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "core/fists.h"
#include "core/pad_lease.h"
#include "core/punch_motion.h"
#include "core/rumble.h"

namespace xr {

class FistStrike {
public:
    using Ask = std::function<std::string(const std::string& request)>;
    static constexpr std::uint64_t kWaitMs = 300, kPressMs = 90;
    // For the next blow of a row the game takes a B that has been down for less than 200 ms, and only once the animation of
    // this blow lets it. So B goes down and up until the game agrees, for as long as the fist can still hit.
    static constexpr std::uint64_t kNextMs = 150, kLetGoMs = 50;
    static constexpr std::uint64_t kAgainMs = 100;     // how long B waits for the blow that is to begin afresh: some updates of the game, and a reply after them
    static constexpr std::uint64_t kReadyMs = 150;     // how long a fist that left the chest may take to become a punch
    static constexpr std::uint64_t kRunsOnMs = 250;    // how long B waits at most for a player who runs at somebody
    static constexpr std::uint64_t kStandsMs = 40;     // from the stick let go to B, for one who walks: how soon the game sees it is not known
    static constexpr std::uint64_t kEngagedMs = 700;   // how long a blow keeps the fists live while the game's hands are busy
    static constexpr core::Tick kTouch{.8f, 45};

    void Cancel() {
        began_ = pressed_until_ = there_ = stands_ = spared_ = until_ = 0;
        given_ = false;
        stood_ = false;
        leaving_.reset();
        row_.reset();
    }
    bool Waiting(std::uint64_t now) const {
        const auto ran = (there_ ? there_ : now) - began_;
        return began_ && (now < until_ || now - began_ < (row_ && !row_->hurt ? core::ThrownFist::kRowMs : std::min(kWaitMs + ran, core::ThrownFist::kLastsMs)));
    }
    // A punch is under way and the player still runs at whom it is for. Nothing of it may stop him yet.
    bool RunsOn(std::uint64_t now) const { return began_ && !there_ && now - began_ < kRunsOnMs; }
    // A blow of this hand is under way, or the game is in its row of blows. Its own hands then count as busy.
    bool Engaged(std::uint64_t now) const {
        return (struck_ && now - *struck_ < kEngagedMs) || (fighting_ && now - *fighting_ < 250) || now < until_;
    }

    // The game is in its row of blows. It then takes a punch although its own hands are busy.
    bool InRow(std::uint64_t now) const { return fighting_ && now - *fighting_ < 250; }

    // One frame with both hands free on foot. True while a punch counts, for as long as the recogniser holds it.
    bool Strike(const Ask& ask, std::uint64_t now, const core::Pose& eyes, const core::GripSample& hands, core::PunchMotion& motion, bool walks = false,
                bool swings = false, bool strikes_nobody = false) {
        core::FistReport report;
        if (hands.curls[0].grip >= .6f || hands.curls[1].grip >= .6f || Engaged(now)) report = Hear(ask(core::FistRequest()), now);
        walks_ = walks || (began_ && walks_);
        bool close = report.reachable == true;
        for (std::size_t side = 0; side < meets_.size(); ++side) {
            const auto in = walks ? report.meets[side] : std::nullopt;
            meets_[side] = in ? now + *in : 0;
            close |= in && *in < kRunsOnMs;
        }
        const bool punch = motion.Press(now, eyes, hands, close, report.gaps, walks, swings);
        if (report.reachable == true && motion.Leaving(now)) leaving_ = now;
        if (!punch || strikes_nobody) return counted_ = false;  // the game would begin a blow for one it is told of
        if (std::exchange(counted_, true)) return true;
        struck_ = now;
        side_ = motion.side();
        // The punch before this one has already stopped him. This one does not send him on, nor let go of the button.
        stood_ = there_ && Waiting(now);
        if (!Holds(now)) stands_ = 0;
        // One that still waits for the end of the blow before keeps its turn. The game then owes a blow to both.
        if (row_ && Waiting(now) && Owed()) {
            const unsigned owed = blows_ - row_->blows + 2;
            // Of two that wait the newer one gives its place to this one, and the older one stays the first.
            if (!row_->first || row_->owed != owed)
                row_->first = began_, row_->first_own = began_ + (row_->hurt ? core::ThrownFist::kLastsMs : core::ThrownFist::kRowMs), row_->first_until = std::max(until_, row_->first_own);
            row_->owed = owed;
            row_->first_hurt |= std::exchange(row_->hurt, false);  // this one waits its turn, as in any row
        } else row_.reset();
        began_ = pressed_until_ = there_ = until_ = 0;
        agreed_ = false;
        spared_ = 0;
        Hear(ask(core::FistRequest(motion.side())), now);
        before_ = blows_;
        return true;
    }

    // `punching` is the recogniser, `bare` the game's own report of two free hands. True while B must be down. `straps` when
    // the player needs the triggers to keep the balance.
    bool Apply(std::uint64_t now, bool punching, bool bare, bool straps, core::PadKeys& keys) {
        const bool row = fighting_ && now - *fighting_ < 250, hurt = hurt_ && now - *hurt_ < 250;
        if ((row_ && !Owed()) || (began_ && given_ && !pressed_until_)) agreed_ = true;
        // Whom it was for is gone as the hit ends. A blow into the air so long after the fist would be worse than none.
        const bool alone = !hurt && !near_;
        if (alone) until_ = 0;
        if (began_ && (agreed_ || !Waiting(now))) {
            began_ = pressed_until_ = there_ = until_ = 0;
            row_.reset();
        }
        if (punching && !began_ && !agreed_) began_ = now;
        if (row_ && row_->first) {
            // The one before it waits no longer and had no blow. The game owes one less, or there would be a blow without a fist.
            if (now > row_->first_until && blows_ + 2 == row_->blows + row_->owed) --row_->owed, row_->first = 0, row_->hurt = row_->first_hurt;
            else if (hurt || alone) row_->first_until = std::max(hurt ? core::ThrownFist::Waits(row_->first, now, most_) : 0, row_->first_own);
        }
        if (began_ && hurt) {
            until_ = core::ThrownFist::Waits(began_, now, most_);
            // B may have been down before the hit came. If the game had agreed to that, it owes nothing more.
            if (!row_) row_ = Next{now, before_, 1, true};
        }
        // Whoever is in a row of blows stands already.
        if (began_ && !there_ && (row || hurt || stood_ || now >= meets_[side_] || !RunsOn(now))) {
            there_ = now;
            if (!stands_) stands_ = now;
        }
        if (began_ || (leaving_ && now - *leaving_ <= kReadyMs && !straps)) keys.left_trigger = keys.right_trigger = 0;
        if (!there_) return false;
        if (Lent(now)) stands_ = 0;  // he walks on until B is needed after all
        else if (!stands_) stands_ = now;
        if (row && !pressed_until_ && !row_) row_ = Next{now, blows_, 1};
        if (row_ && row_->hurt && !bare) row_->since = now;  // B goes down as the hands get free, whole
        if (row_) return (row || bare) && now >= spared_ && heard_ >= spared_ && (now - std::max(row_->since, spared_)) % (kNextMs + kLetGoMs) < kNextMs;
        if (bare && !pressed_until_ && now >= spared_ && heard_ >= spared_ && (!walks_ || now - stands_ >= kStandsMs)) pressed_until_ = now + kPressMs;
        return pressed_until_ && now < pressed_until_;
    }

    // A punch waits for the game to begin it, or its button is down. With the stick pushed the game would begin another move
    // for the same button: a ram with both fists up, or, from a run, a swing of the arm at whoever is ahead. Neither looks
    // for anybody at the fist, and both keep the hands for a second. So the player stands still for that moment.
    bool Holds(std::uint64_t now) const { return there_ && !Lent(now) && (row_ || !pressed_until_ || now < pressed_until_); }

    // A reply that came while a hand had a crate: only whether it has touched somebody.
    void Feels(const core::FistReport& report) {
        if (!report.reachable && !report.fighting && !report.hurt) return;  // a reply that knows nothing must not look like a count of zero
        for (std::size_t side = 0; side < 2 && felt_; ++side)
            if (report.touches[side] > (*felt_)[side]) ticks_[side] = kTouch;
        felt_ = report.touches;
        blows_ = report.blows;
    }

    // What each hand felt since the last call: once for each hit the game counted.
    std::array<core::Tick, 2> TakeTouches() { return std::exchange(ticks_, {}); }

private:
    core::FistReport Hear(const std::string& reply, std::uint64_t now) {
        const auto report = core::ReadFists(reply);
        heard_ = now;
        given_ = report.given;
        if (report.again) spared_ = now + kAgainMs;  // for a punch that waits, also as long as the reply goes on to say so
        else if (!report.fighting) spared_ = std::min(spared_, now);
        if (report.fighting) fighting_ = now;
        else fighting_.reset();
        near_ = report.reachable == true;
        most_ = report.hurt;
        if (report.hurt) hurt_ = now;
        else hurt_.reset();
        Feels(report);
        return report;
    }

    struct Next {
        std::uint64_t since;
        unsigned blows;  // the game's count when B first went down for this punch
        unsigned owed;   // and how many it is to agree to since
        bool hurt = false;  // it is no row: B waits for the end of a hit alone
        std::uint64_t first = 0, first_until = 0;  // the punch before this one, while the game owes a blow to both
        std::uint64_t first_own = 0;               // and how long that one waits without a hit
        bool first_hurt = false;                   // it had no row before it
    };
    bool Owed() const { return blows_ - row_->blows < row_->owed; }
    // The game's side has a blow for this fist, and the game is in none that would need the player to stand.
    bool Lent(std::uint64_t now) const { return now < spared_ && !row_ && !pressed_until_ && !InRow(now) && !(hurt_ && now - *hurt_ < 250); }

    std::uint64_t began_ = 0, pressed_until_ = 0;
    std::uint64_t there_ = 0;  // when B need not wait any more for the player's own way
    std::uint64_t stands_ = 0;  // since when the stick has been let go for it, and for the one before
    std::uint64_t spared_ = 0;  // until when B stays up, as the game's side needs none
    std::uint64_t heard_ = 0;   // the last reply of the game's side
    std::uint64_t until_ = 0;   // how long it waits for the end of a hit that the player took
    unsigned most_ = 0;         // how long after the throw that may come, by the last reply
    bool near_ = false;         // and whether an enemy is in reach
    bool stood_ = false;        // the one before had already stopped him
    bool walks_ = false;        // he walked or ran as it was thrown
    std::size_t side_ = 0;
    std::array<std::uint64_t, 2> meets_{};  // when somebody is at each fist, or 0
    std::optional<Next> row_;
    unsigned blows_ = 0, before_ = 0;  // the game's count, and what it was as this fist was thrown
    bool agreed_ = false;  // the game has taken this punch as the next blow
    bool given_ = false;   // by the last reply every punch has its blow
    std::optional<std::uint64_t> struck_, fighting_, hurt_, leaving_;
    bool counted_ = false;
    std::optional<std::array<unsigned, 2>> felt_;
    std::array<core::Tick, 2> ticks_{};
};

}  // namespace xr
