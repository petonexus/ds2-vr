// What the headset's side of the mod asks about bare fists, and what the game's side answers.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/pose.h"

namespace core {

struct FistReport {
    std::optional<bool> reachable{};         // an enemy that a blow can reach, or nothing while the game's list proves nothing
    bool fighting = false;                   // the game is in its own row of blows
    std::array<unsigned, 2> touches{};       // left, right: the hits the game counted, since the mod started
    unsigned blows = 0;                      // the blows the game has agreed to, since the mod started
    std::array<std::optional<float>, 2> gaps{};  // level metres from each fist to the nearest enemy in that list
    std::array<std::optional<unsigned>, 2> meets{};  // milliseconds until one of them is at the fist, as he and the player go now
    bool again = false;                      // the punch just told of gets the blow that is on, begun afresh, and needs no button
    bool given = false;                      // every punch told of has its blow, and none needs the button any more
    // A hit that the player took holds him, and the game asks for no blow until that is over. A punch waits for its end, for as long as
    // this after the throw. 0: no hit, or no punch is to wait.
    unsigned hurt = 0;
};

// "fists", or "fists left" and "fists right" as one of them begins a blow, with "crate" behind it as the crate in that hand does.
std::string FistRequest(std::optional<std::size_t> striking = {}, bool crate = false);
struct FistOrder {
    std::optional<std::size_t> striking;
    bool crate = false;
};
std::optional<FistOrder> ParseFists(std::string_view request);
// In each frame in which the mod itself holds B for a blow. The game takes no other B for one, see core/blow_button.h.
inline constexpr std::string_view kFistButton = "fists button";

std::string FistReply(const FistReport& report);
FistReport ReadFists(std::string_view reply);  // nothing known from a refusal or another shape

// `enemy` and `fists` from the player's own body: right, forward, up. True where the game itself would let a bare hand hit
// somebody, or where a fist already is close: the player may lean or step away from the body the game knows.
bool InPunchingReach(Vec3 enemy, const std::array<std::optional<Vec3>, 2>& fists = {});
// How far an enemy is from this fist, whichever way it is, in the same space. Nothing for one on another floor.
std::optional<float> FistGap(Vec3 enemy, Vec3 fist);
// How long until somebody is at a fist, in milliseconds: he is `to` away from it and comes nearer by `comes` metres a second, both
// level. One who only goes past it is there when he is nearest, as the arm can still reach for him. Nothing for one who does not
// come, or not within kMeetsMs.
inline constexpr unsigned kMeetsMs = 600;
std::optional<unsigned> MeetsIn(Vec3 to, Vec3 comes);

// An empty list says "nobody" only after it has shown somebody once. Until then nobody knows whether it works.
class EnemyWatch {
public:
    std::optional<bool> Near(std::optional<std::size_t> listed, bool in_reach) {
        if (!listed) return {};
        seen_ |= *listed > 0;
        return seen_ ? std::optional(in_reach) : std::nullopt;
    }

private:
    bool seen_ = false;
};

// One recognised punch, for as long as its fist can still be what hits.
class ThrownFist {
public:
    // Out, and part of the way back. The game needs some of it to begin its own blow.
    static constexpr std::uint64_t kLastsMs = 450;
    // Once the game has taken it as the next blow of a row, its animation may still have to wait for the end of the last one.
    // The third blow of one row of the headset session S006 did not come on within 450 ms, and hit nobody.
    static constexpr std::uint64_t kAgreedMs = 900;
    // Thrown while the game is in its row of blows it waits for the end of the one before, and the game takes most of a second
    // for each. In S015 three of five punches in 3.6 s hit nobody. This long until the game agrees, and at the most.
    static constexpr std::uint64_t kRowMs = 900, kLongestMs = 1300;
    // Thrown while a hit that the player took holds him it waits until he has stood that out. In S016 two of ten fell into a
    // hit of a rod. One that he took on his guard let go of him 0.54 s after the throw, one without it 1.19 s after. He wants a punch to
    // count, but not a blow long after his hand: so the end of the hit may come this long after the throw at the most.
    static constexpr std::uint64_t kHurtMs = 600;
    static constexpr std::uint64_t kAfterMs = 250;  // and from there the hands get free, B goes down and the game sees it

    // Until when one thrown at `at` waits while a hit holds the player at `now`, with `most` for kHurtMs. 0: not for that hit.
    static std::uint64_t Waits(std::uint64_t at, std::uint64_t now, std::uint64_t most) { return most && now <= at + most ? now + kAfterMs : 0; }

    // `until`: how long it waits already.
    void Throw(std::uint64_t now, std::size_t side, bool row = false, std::uint64_t until = 0) {
        at_ = now;
        until_ = until;
        side_ = side;
        lands_ = true;
        agreed_ = false;
        row_ = row;
    }
    // The game begins a blow, for this punch. After a wait it has as long as any other from here on.
    void Agree(std::uint64_t now) {
        if (agreed_ || !Side(now)) return;
        agreed_ = true;
        if (until_) until_ = now + kLastsMs;
    }
    // A hit holds the player now. True while this punch waits for the end of that.
    bool Hurt(std::uint64_t now, std::uint64_t most) {
        if (agreed_ || !Side(now)) return false;
        until_ = Waits(at_, now, most);
        return until_ != 0;
    }
    // The hit is over, and nobody is there any more. It has only the time that it would have had without the hit.
    void Alone() {
        if (!agreed_) until_ = 0;
    }
    bool agreed() const { return agreed_; }
    bool row() const { return row_; }

    // The hand that may hit now, or nothing: a punch hits once.
    std::optional<std::size_t> Side(std::uint64_t now) const {
        const auto lasts = row_ ? (agreed_ ? kLongestMs : kRowMs) : agreed_ ? kAgreedMs : kLastsMs;
        return lands_ && now >= at_ && (now - at_ <= lasts || now <= until_) ? std::optional(side_) : std::nullopt;
    }
    std::uint64_t at() const { return at_; }
    // The hit that ends it. Gives how long the player waited for it.
    std::uint64_t Land(std::uint64_t now) {
        lands_ = false;
        return now - at_;
    }

private:
    std::uint64_t at_ = 0, until_ = 0;
    std::size_t side_ = 0;
    bool lands_ = false, agreed_ = false, row_ = false;
};

// The punches as the player throws them: left, right and a third, or right, left and a third.
class PunchRow {
public:
    // From one to the next. In his three sessions of 25 and 26 December 2026 that made 20 thirds of 93 punches, all of them in a fight.
    static constexpr std::uint64_t kApartMs = 1500;
    // True for the third.
    bool Throw(std::uint64_t now, std::size_t side) {
        const bool goes_on = count_ && count_ < 3 && now - at_ <= kApartMs && (count_ == 2 || side != side_);
        count_ = goes_on ? count_ + 1 : 1, at_ = now, side_ = side;
        return count_ == 3;
    }
    void Wait() { count_ = 2; }  // that one could not be it, so the next is
    void Forget() { count_ = 0; }

private:
    std::uint64_t at_ = 0;
    std::size_t side_ = 0;
    unsigned count_ = 0;
};

}  // namespace core
