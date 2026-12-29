// What of the player's own body the eyes could see while he walks, for the option of one eye.
#include <algorithm>
#include <utility>

#include "decima/hand_state.h"
#include "ds2/drawn_body.h"
#include "ds2/hand_cargo.h"
#include "ds2/one_eye.h"

namespace ds2::one_eye {
namespace {

// How fast a point went over the last 50 to 100 ms, in metres a second.
struct Pace {
    std::array<core::Vec3, 2> at{};
    std::array<std::uint64_t, 2> when{};  // the older one first
    float Of(std::uint64_t now, core::Vec3 place) {
        if (now - when[1] >= 50) at[0] = at[1], when[0] = when[1], at[1] = place, when[1] = now;
        const auto since = now - when[0];
        return since >= 30 && since < 200 ? core::Length(place - at[0]) * 1000 / static_cast<float>(since) : 0;
    }
};

// How fast an arm comes in over the edge of the picture: the place of it that is at the edge now, against where that was 50 to 100 ms ago, in parts of its
// distance a second. The made eye has never seen what comes in there and fills it with the sleeve beside it, mirrored: a band at the lower edge
// (SEEN, S020, the right eye 25 to 32). MEASURED against the eye that the game drew, S059: with .7 to .8 a second 1.2 to 1.6 %
// of the arm were wrong, below .1 or on the way out .1 to .2 %. A walk alone, with hands at rest, came to .2.
struct Entry {
    static constexpr float kMost = .4f;
    using Arm = std::array<core::Vec3, 3>;  // elbow, wrist and the end of the fingers, in the axes of his head
    std::array<Arm, 2> at{};
    std::array<std::uint64_t, 2> when{};  // the older one first
    bool Fast(std::uint64_t now, const Arm& arm) {
        if (now - when[1] >= 50) at[0] = at[1], when[0] = when[1], at[1] = arm, when[1] = now;
        const auto since = now - when[0];
        if (since < 30 || since >= 200) return false;
        const auto out = [](core::Vec3 p) { return Beside(std::array<Line, 1>{Line{p, p}}); };
        const auto came = [&](std::size_t i, float part) {
            const auto is = arm[i] + (arm[i + 1] - arm[i]) * part, was = at[0][i] + (at[0][i + 1] - at[0][i]) * part;
            return (out(was) - out(is)) / std::max(core::Length(is), .1f) * 1000 / static_cast<float>(since) > kMost;
        };
        if (out(arm[0]) < 0) return came(0, 0);  // the upper arm comes in behind it
        for (std::size_t i = 0; i + 1 < arm.size(); ++i) {
            const float from = out(arm[i]), to = out(arm[i + 1]);
            if ((from < 0) != (to < 0) && came(i, from / (from - to))) return true;
        }
        return false;
    }
};

}  // namespace

void TellArms(std::uint64_t now, const HandsNow& hands) {
    const auto held = hands.held ? decima::HoldingHands(*hands.held) : std::array{true, true};
    bool unknown = held[0] || held[1] || hands.elsewhere || !hands.head || (hands.held && decima::WeaponOut(*hands.held));
    std::array<Line, 7> lines{};
    std::size_t count = 0;
    static std::array<Pace, 2> paces;  // the thread that poses the arms
    static std::array<bool, 2> were_empty{};
    static std::array<Entry, 2> entries;
    const bool armed = !hands.held || decima::WeaponOut(*hands.held);
    std::array<ArmNow, 2> arms{ArmNow{-1, false}, ArmNow{-1, false}};  // what a hand holds may reach into view from anywhere
    bool more = true;
    float quick = 0, any = 0;  // of a hand that is in view itself, and of one that anything in view speaks for
    if (hands.head) {
        // In directions that turn with neither his body nor his head: those of the room, which all of this was posed from. `body` is one update newer.
        // In his log of 26 December (14:49) it turned up to 8 degrees in one, and a hand that went at .2 m/s counted as 1.1 (CALCULATED from it).
        const bool by_room = hands.room && MeasuresInRoom();
        static bool was_by_room = by_room;
        if (std::exchange(was_by_room, by_room) != by_room) paces = {};  // a place in the other axes is no way that a hand went
        const auto level = [&](core::Vec3 v) {
            return by_room ? core::Rotate(core::Conjugate(hands.room->orientation), v)
                           : hands.body.right * v.x + hands.body.forward * v.y + hands.body.up * v.z;
        };
        const auto seen = [&, back = core::Conjugate(hands.head->orientation)](core::Vec3 at) { return core::Rotate(back, at - hands.head->position); };
        for (std::size_t side = 0; side < 2; ++side) {
            const auto& limb = hands.limbs[side];
            const auto& palm = hands.drawn_palms[side];
            const auto& fingers = hands.glove_knuckles[side];
            if (!limb || !(palm || fingers)) {
                unknown = true;
                continue;
            }
            lines[count++] = {seen(limb->from), seen(limb->to)};
            const auto hand = fingers ? *fingers : palm->at;
            lines[count++] = {seen(limb->to), seen(hand)};
            // A little ahead of the fingers, where a gun turns faster than the hand. An empty hand ends at its fingertips, a third of a forearm on: 70 cm
            // before them nothing is that could tear.
            const bool empty = !armed && !held[side] && !(hands.elsewhere >> side & 1) && EndsAtFingers();
            if (std::exchange(were_empty[side], empty) != empty) paces[side] = {};  // another point is no way that the hand went
            const auto ahead = hand + (hand - limb->to) * (empty ? .3f : 2.f);
            const float pace = paces[side].Of(now, level(ahead - hands.head->position));
            // Nothing but an empty hand itself tears as it goes fast. What it held may reach into view from anywhere.
            const std::array<Line, 2> itself{Line{seen(limb->from), seen(limb->to)}, Line{seen(limb->to), seen(ahead)}};
            if (!empty || !EachHandForItself()) any = std::max(any, pace);
            else if (InView(itself)) quick = std::max(quick, pace);
            if (!armed && !held[side] && !(hands.elsewhere >> side & 1)) arms[side] = {Beside(itself), !entries[side].Fast(now, {itself[0][0], itself[0][1], itself[1][1]}) && LimbIsKnown(hands, side)};
        }
        // The frame on his back and what it holds, on both sides: seen over the shoulder.
        const auto& eyes = hands.head->position;
        const std::size_t before = count;
        for (const float side : {-.25f, .25f}) {
            const auto beside = eyes + hands.body.right * side;
            lines[count++] = {seen(beside - hands.forward * .15f - hands.up * .35f), seen(beside - hands.forward * .3f + hands.up * .1f)};
        }
        // The straps on his chest, and a foot in the middle of a step.
        lines[count++] = {seen(eyes + hands.forward * .1f - hands.up * .45f), seen(eyes + core::Vec3{hands.forward.x * .4f, hands.forward.y * .4f, -1.5f})};
        more = InView(std::span{lines}.subspan(before, count - before));
    }
    const std::span<const Line> all{lines.data(), count};
    Arms(now, all, unknown, InView(all) ? std::max(quick, any) : quick, hands.head ? 1 : 0);
    ArmsKnown(now, arms, more);
}

}  // namespace ds2::one_eye
