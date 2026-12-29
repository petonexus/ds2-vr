// Drinking from the canteen by the way a hand goes to the mouth: the left hand keeps its grip closed, comes to the lips twice, and the game
// drinks at once. The canteen is in no hand before that. What the game does for it is in ds2/drink_action.h.
//
// It took the place of the canteen at the hip: on 23 December 2026 his hand closed there 23 times in 30 seconds, and as nothing shows in the
// hand he saw none of it. This is his own idea, and he showed it as he said it (6:56 of the recording of that evening): the fist came up from
// 74 cm below the eyes to 10 cm from the mouth, went 48 cm away from it and 20 down, and was there again after 1.1 s, at 7 cm.
//
// In the 76 minutes of that day's four sessions no other closed left hand came to the mouth with the other one open and nothing else to do,
// not even once, and none in the three hours of the six sessions before. With both hands closed or busy it would have drunk 19 times,
// mostly in fights. What else a hand does there:
//   - The breath (core/mouth_breath.h) is a hand that closes at the mouth. This one has to come there closed, both times.
//   - The guard has two fists there. So the other hand stays open.
//   - The ear is beside the head, and this is before the face.
//   - A nod brings the mouth to the hand. So the hand itself has to come up, each time.
//   - A gun, a crate, a strap that is pulled or a punch keep the hands busy, which whoever asks here knows.
// Only the left hand, as the game puts the canteen into that one.
//
// The wheel of items gives it to him as well (Give). Then one way to the mouth is enough, of either hand and open or closed: the wheel keeps
// the hand that closed on the item until it opens. The hand with the watch is 29 cm from the mouth at the nearest as he reads the wheel
// (23 December 2026), so one that is there already drinks nothing.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "core/hand_signs.h"
#include "core/pose.h"

namespace core {

// What the game says of the canteen, once it has been asked for a moment.
struct CanteenWord {
    enum class Lack : std::uint8_t { None, Answer, Canteen, Feet, Water };  // what is missing, feet on the ground and water in it too
    Lack lack = Lack::Answer;
    bool drinks = false;  // he drinks now
    std::optional<float> gap{};  // metres from the left palm to it
};
CanteenWord ReadCanteenWord(std::string_view reply);

// Why a hand that came to the mouth drinks nothing, in words for the log.
struct CanteenMiss {
    enum class Why : std::uint8_t { None, Once, Open, OtherHand, Busy, Right, Drinks, Lacks } why = Why::None;
    CanteenWord word;
    float mouth = 0;            // how near the first of the two came, in metres
    std::optional<float> next;  // after a first one that stayed alone: how near the hand came again
    std::string Text() const;
};

// What the game's side reads in one evaluation of the player's model. The place takes a couple of dozen small reads, and the water the 12 KB
// of the inventory. Nobody asks before a hand has been at the mouth.
class CanteenReads {
public:
    static constexpr std::uint64_t kListensMs = 500, kIdleMs = 250, kWaterMs = 100;

    // Once for each request: `asked` counts them, and the last one came `at`. For somebody who asks seldom, now and then after it too.
    // `busy`: a wish or a drink runs, and is followed all along.
    bool Place(std::uint64_t now, unsigned asked, std::uint64_t at, bool busy) {
        const bool listens = at && (now <= at || now - at <= kListensMs);
        if (!busy && !(listens && (asked != asked_ || now - placed_ >= kIdleMs))) return false;
        asked_ = asked, placed_ = now;
        return true;
    }
    // Whether to read the water with the place.
    bool Water(std::uint64_t now) {
        if (watered_ && now - watered_ < kWaterMs) return false;
        watered_ = now;
        return true;
    }

private:
    unsigned asked_ = 0;
    std::uint64_t placed_ = 0, watered_ = 0;
};

class CanteenDrink {
public:
    using Why = CanteenMiss::Why;
    static constexpr std::uint64_t kGivenMs = 10000;  // from the wheel to the mouth
    static constexpr std::uint64_t kBothMs = 4000;    // from the first time at the mouth to the second
    static constexpr std::uint64_t kAskMs = 200, kLostMs = 250, kEveryMs = 100;

    // Whether to ask the game about the canteen before the next Follow: between the two, so that its word is there for the second.
    bool listens() const { return listens_; }
    // This frame's fist came to the mouth for the first of the two.
    bool counts() const { return counts_; }
    // The left fist has been at the mouth for it and has not opened since, so its trigger is no strap. Not once it is clear that he has none.
    bool drinks() const { return cup_; }
    // He chose it in the wheel of items.
    void Give() { gives_ = true; }
    bool given() const { return gives_ || given_; }
    // This frame's fist came to the mouth for the second time, and there is no water in the canteen.
    bool dry() const { return missed_ && missed_->why == Why::Lacks && missed_->word.lack == CanteenWord::Lack::Water; }
    // This frame it is clear that a hand which came to the mouth drinks nothing.
    const std::optional<CanteenMiss>& missed() const { return missed_; }

    // Once per frame. `heard` is what the game said, when it was asked. `may` is whether empty hands have nothing else to do, and `may_given`
    // the same for the canteen from the wheel. True while the game is to be asked to drink, once each time.
    bool Follow(std::uint64_t now, const std::optional<Pose>& head, const SignHands& hands, const std::optional<CanteenWord>& heard, bool may,
                bool may_given) {
        if (now < last_) *this = {};
        last_ = now;
        counts_ = false;
        missed_.reset();
        if (heard) word_ = *heard, heard_ = now;
        if (head && may_given) FromWheel(now, *head, hands);
        for (std::size_t side = 0; side < hands.size(); ++side) Go(now, head, hands, side, may);
        cup_ = (cup_ || counts_) && ways_[0].shut && may && hands[1].curl.grip < kCloses;
        const auto& first = ways_[0];
        listens_ = first.came && first.wrong == Why::None && (word_.lack == CanteenWord::Lack::Answer || now - heard_ >= kEveryMs);
        if (asked_ && now - *asked_ >= kAskMs) asked_.reset();
        return asked_.has_value();
    }

private:
    static constexpr Vec3 kMouth{0, -.09f, -.09f};  // in the axes of the head, as core/mouth_breath.h has it
    static constexpr float kAtMouth = .22f, kAway = .25f;  // the canteen from the wheel: there, and no hand that drinks
    // The fist: there, and away between the two. He came to 7 and 10 cm and went 48 away, and up by 72 and 20 cm. A fist that he only looked
    // at beside his hip came up by 4 and 6 (20:59 and 21:09 of the other recording of that day).
    static constexpr float kFistThere = .25f, kFistAway = .32f, kRises = .08f;
    static constexpr float kBefore = -.08f;  // before the face. His fists were 15 cm and more, and the ear ends at 7 (core/ear_pad.cpp)
    static constexpr float kAtLips = .15f;  // an open hand passes the face now and then, and leaves a line only from here on
    static constexpr float kCloses = .6f, kOpens = .4f;  // of the grip's travel

    // One hand on its way to the mouth and back.
    struct Way {
        bool shut = false, away = false;       // it is closed, and it has been away since it was last there
        float low = 0, nearest = 9;            // since then: its lowest place in the room, and the nearest to the mouth
        Why off = Why::None;                   // what spoils this way, from the last frame away on
        std::optional<std::uint64_t> came;     // the first of the two
        Why wrong = Why::None;                 // what spoils the pair
        bool good = false;                     // nothing was wrong with the first
        float mouth = 0;                       // how near that one came
        std::uint64_t seen = 0;
    };

    void Go(std::uint64_t now, const std::optional<Pose>& head, const SignHands& hands, std::size_t side, bool may) {
        auto& way = ways_[side];
        const auto& hand = hands[side];
        if (!head || !hand.grip) {
            if (now - way.seen > kLostMs) way = {};
            return;
        }
        way.seen = now;
        way.shut = hand.curl.grip >= (way.shut ? kOpens : kCloses);
        const auto at = Rotate(Conjugate(head->orientation), hand.grip->position - head->position);
        const float apart = Length(at - kMouth), high = hand.grip->position.y;
        const auto off = !way.shut ? Why::Open : hands[1 - side].curl.grip >= kCloses ? Why::OtherHand : may && hand.free ? Why::None : Why::Busy;
        const bool away = apart >= kFistAway;
        if (away || way.off == Why::None) way.off = off;
        if (way.wrong == Why::None) way.wrong = off;
        if (way.came && now - *way.came > kBothMs) {
            const auto why = way.wrong == Why::None ? Why::Once : way.wrong;
            if (way.good && !side) missed_ = CanteenMiss{why, word_, way.mouth, way.away ? way.nearest : 9}, cup_ = false;
            way.came.reset();
        }
        if (away) {
            if (!std::exchange(way.away, true)) way.low = high, way.nearest = 9;
            way.low = std::min(way.low, high);
            return;
        }
        (way.away ? way.nearest : way.mouth) = std::min(way.away ? way.nearest : way.mouth, apart);
        if (!way.away || apart > kFistThere || at.z > kBefore || high - way.low < kRises) return;
        way.away = false;
        if (way.came) {
            const auto why = way.wrong != Why::None                        ? way.wrong
                             : side                                        ? Why::Right
                             : word_.lack != CanteenWord::Lack::None       ? Why::Lacks
                             : word_.drinks                                ? Why::Drinks
                                                                           : Why::None;
            if (!side) cup_ = why == Why::None;
            if (why == Why::None) asked_ = now, given_.reset(), gives_ = false;
            else if (side ? why == Why::Right : why != Why::Open || way.mouth <= kAtLips) missed_ = CanteenMiss{why, word_, way.mouth, {}};
            way.came.reset();
            if (way.wrong == Why::None || way.off != Why::None) return;  // this one may be the first of the next two
        }
        way.came = now, way.wrong = way.off, way.good = way.off == Why::None, way.mouth = apart;
        if (way.good && !side) counts_ = true, word_ = {};
    }
    void FromWheel(std::uint64_t now, const Pose& head, const SignHands& hands) {
        if (std::exchange(gives_, false)) given_ = now, away_ = {};
        if (given_ && (now < *given_ || now - *given_ > kGivenMs)) given_.reset();
        for (std::size_t side = 0; given_ && side < hands.size(); ++side) {
            if (!hands[side].grip) continue;
            const float apart = Length(Rotate(Conjugate(head.orientation), hands[side].grip->position - head.position) - kMouth);
            if (apart >= kAway) away_[side] = true;
            else if (away_[side] && apart <= kAtMouth) given_.reset(), asked_ = now, ways_ = {};
        }
    }

    bool listens_ = false, counts_ = false, cup_ = false, gives_ = false;
    std::array<Way, 2> ways_{};
    std::array<bool, 2> away_{};  // hands that were away from the mouth since the wheel gave it
    std::optional<std::uint64_t> given_, asked_;
    std::optional<CanteenMiss> missed_;
    std::uint64_t last_ = 0, heard_ = 0;
    CanteenWord word_;  // the last answer
};

}  // namespace core
