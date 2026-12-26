#include "core/hand_grab.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "hand grab: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    {
        core::HandGrab hand;
        hand.Feel(1000, 1, 0);
        hand.Asked(1000, 42);
        hand.Feel(1020, 0, 0);
        Check(hand.LetsGo(1020, true) && hand.Controls(42), "a shoulder opening asks once to stow");
        // Stow rejected. A partial pressure rebound while lowering the arm is not a fresh squeeze.
        hand.FinishRelease();
        hand.Feel(1040, .55f, 0);
        Check(!hand.LetsGo(1040, true, .55f, 0), "a partial squeeze cannot authorize a drop");
        hand.Feel(1060, 0, 0);
        Check(!(hand.LetsGo(1060, true) && hand.Controls(42)), "lowering the wrist after a refusal must keep the same piece");
        hand.Feel(1080, 1, 0);
        Check(!hand.LetsGo(1080, true, 1, 0) && hand.Controls(42), "a new squeeze can recover the held piece");
        hand.Feel(1100, 0, 0);
        Check(hand.LetsGo(1100, true) && hand.Controls(42), "a fresh deliberate opening can release again");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, 1, 0);
        Check(!hand.LetsGo(1000, true, 1) && hand.Controls(77), "observe the original closed grip");
        hand.Feel(1010, .98f, 0, true, 0, 0);
        Check(hand.LetsGo(1010, true, 0, 0, true), "the measured throw may open before the visual hand");
        hand.Feel(1020, .89f, 0, true, .45f, 0);
        Check(!hand.Controls(78), "a slight rebound while the fingers ease open cannot claim a replacement piece");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, 1, 0);
        Check(!hand.LetsGo(1000, true, 1) && hand.Controls(77), "the grip owns the piece before it opens");
        hand.Feel(1010, .98f, 0, true, 0, 0);
        Check(hand.LetsGo(1010, true, 0, 0) && hand.Controls(77),
              "a regular drop uses the physical opening before the drawn fingers catch up");
        Check(!hand.Controls(78), "the opening cannot release a replacement piece");
    }
    {
        core::HandGrab hand;
        constexpr auto a = 0x0300000000000001ULL, b = 0x0300000000000002ULL;
        hand.Feel(1000, 0, 0);
        hand.Feel(1010, 1, 0);
        Check(hand.Select(1010, a) && hand.Select(1020, a) && !hand.Select(1030, b),
              "a rejected request may retry the same piece, not redirect to its neighbour");
        Check(hand.selected(), "a selected floor case owns the squeeze until release");
        hand.Asked(1040, a);
        Check(!hand.Select(1050, a) && !hand.Select(1050, b), "an accepted squeeze cannot ask again");
        hand.Feel(1060, 0, 0);
        Check(hand.LetsGo(1060, true) && !hand.Controls(b) && hand.Controls(a),
              "an early release applies only to the piece that was requested");
        Check(!hand.Controls(b), "a replacement cannot inherit put-down, stow or throw retries");
        hand.Feel(1070, 1, 0);
        Check(!hand.LetsGo(1070, true) && hand.Controls(b), "a deliberate re-grip can take the replacement");
        hand.Feel(1080, 0, 0);
        Check(hand.LetsGo(1080, true) && hand.Controls(b) && !hand.Controls(a), "only the new ID can be put down");
        hand.Feel(1090, 0, 0, false);
        Check(!hand.Controls(b) && !hand.selected(), "tracking loss clears ownership");
        hand.Feel(1100, 1, 0);
        hand.Feel(1110, 0, 0);
        Check(!hand.Controls(b), "returning closed and then opening does not transfer ownership");
        hand.Feel(1120, 1, 0);
        Check(hand.Select(1120, b), "a new tracked press can select a new case");
    }
    {
        core::HandGrab hand;
        hand.Feel(2000, 0, 0);
        hand.Asked(2010, 42);
        Check(hand.LetsGo(2020, true) && hand.Controls(42) && !hand.Controls(12), "the backpack transfer keeps its own ID");
        Check(!hand.LetsGo(2030, false) && !hand.Controls(42), "an observed empty slot retires the release");
        hand.Feel(2040, 0, 1);
        Check(!hand.LetsGo(2040, true) && hand.Controls(13), "a trigger-only controller can own a held piece");
        hand.Feel(2050, 0, 0);
        Check(hand.LetsGo(2050, true) && !hand.Controls(14), "a trigger opening cannot drop a different piece");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, 0.65f, 0);
        Check(!hand.Reaching(1000), "most of the way is not yet a close");
        hand.Feel(1010, 0.75f, 0);
        Check(hand.Reaching(1010), "past most of the way the grip closes");
        hand.Feel(1200, 0.75f, 0);
        hand.Feel(1300, 0.75f, 0);
        Check(hand.Reaching(1310) && !hand.Reaching(1311), "a close waits for the game's next try only a moment");
        hand.Feel(1320, 0.5f, 0);
        hand.Feel(1330, 0.75f, 0);
        Check(!hand.Reaching(1330), "a grip that wavers above the opening does not close again");
        hand.Feel(1340, 0.3f, 0);
        hand.Feel(1350, 0.8f, 0);
        Check(hand.Reaching(1350), "an open and a close make a new close");
        hand.Asked(1360);
        Check(!hand.Reaching(1360), "a close asks for one piece only");
        hand.Feel(1370, std::nanf(""), 0);
        Check(!hand.Reaching(1370), "a grip that cannot be read is no reach");
        Check(!hand.LetsGo(1370, true), "an unreadable grip is not an open hand");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, 1, 0);
        Check(!hand.LetsGo(1000, true), "a hand holding a piece before tracking is lost");
        hand.Feel(1010, 0, 0, false);
        Check(!hand.Reaching(1010) && !hand.LetsGo(1010, true), "a lost palm neither picks up nor lets go");
        hand.Asked(1010);  // an in-flight pick-up answered after tracking was lost
        hand.Feel(1020, 1, 0);
        Check(!hand.Reaching(1020) && !hand.LetsGo(1020, true), "returning closed is no new squeeze");
        hand.Feel(1030, 0, 0);
        Check(!hand.LetsGo(1030, true), "the first tracked opening keeps the piece");
        hand.Feel(1040, 1, 0);
        Check(hand.Reaching(1040) && !hand.LetsGo(1040, true), "a fresh tracked close takes control again");
        hand.Feel(1050, 0, 0);
        Check(hand.LetsGo(1050, true), "a tracked close and open lets the piece go");
        hand.Feel(1060, 0, 0, false);
        hand.Feel(1070, 0, 0);
        Check(!hand.LetsGo(1070, true), "tracking loss cancels retries even when the palm returns open");
        hand.Feel(1080, 0, 1);
        Check(!hand.LetsGo(1080, true), "the trigger also takes control");
        hand.Feel(1090, 0, 0);
        Check(hand.LetsGo(1090, true), "the trigger can let go after reacquiring the piece");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, 1, 0);
        hand.Asked(1010);
        Check(!hand.LetsGo(1100, false), "nothing to let go while the piece is on its way");
        hand.Feel(1240, 1, 0);
        hand.Feel(1300, 1, 0);
        hand.Feel(1500, 1, 0);
        Check(!hand.LetsGo(1500, true), "a closed hand keeps the piece that came");
        hand.Feel(1600, 0, 0);
        Check(hand.LetsGo(1600, true), "an open hand lets it go");
        Check(hand.LetsGo(1616, true), "and asks again until the game has done it");
        Check(!hand.LetsGo(1632, false), "an empty hand has nothing to let go");
        Check(!hand.LetsGo(1700, true), "a piece that comes later to an open hand is not this hand's to drop");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, 1, 0);
        hand.Asked(1010);
        hand.Feel(1050, 0, 0);
        Check(!hand.LetsGo(1060, false), "a hand that opened before the piece came waits for it");
        Check(hand.LetsGo(2500, true), "and puts it down when it comes");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, .12f, 0);
        hand.Asked(1001);
        Check(!hand.LetsGo(1010, true, 1, 0), "a direct transfer keeps the piece while the grip is closed and the curl is still open");
        hand.Feel(1040, .85f, 0);
        Check(!hand.LetsGo(1040, true, 1, 0), "the held piece stays as the drawn fingers catch up");
        hand.Feel(1050, .68f, 0, true, 0, 0);
        Check(hand.LetsGo(1050, true, 0, 0), "a physical opening can request a normal drop while the drawn fingers follow");
        Check(!hand.LetsGo(1050, true, 0, .75f, true), "even with a swing a held physical trigger keeps cargo");
        Check(hand.LetsGo(1050, true, 0, 0, true), "a confirmed throw releases in the same sample while drawn fingers catch up");
        hand.Feel(1090, .2f, 0);
        Check(!hand.LetsGo(1090, true, 0, .75f), "a closed physical trigger also keeps the piece");
        Check(!hand.LetsGo(1090, true, std::nanf(""), 0), "an unavailable physical grip cannot release the piece");
        Check(hand.LetsGo(1100, true, 0, 0), "opening the tracked controller releases the piece once both inputs are open");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, .85f, 0, true, 1, 0);
        Check(!hand.LetsGo(1000, true, 1, 0), "the physical grip is holding cargo");
        hand.Feel(1020, 0, 0, false, 1, 0);
        Check(!hand.LetsGo(1020, true, 0, 0), "the cancellation is not a put-down or a throw");
        hand.Feel(1040, .10f, 0, true, 1, 0);
        hand.Feel(1060, .85f, 0, true, 1, 0);
        Check(!hand.Reaching(1060) && !hand.LetsGo(1060, true, 1, 0), "a returned closed grip cannot rearm while its visual curl catches up");
        hand.Feel(1100, .20f, 0, true, 0, 0);
        Check(!hand.LetsGo(1100, true, 0, 0), "the first real opening after tracking re-arms without releasing");
        hand.Feel(1140, .86f, 0, true, 1, 0);
        Check(hand.Reaching(1140) && !hand.LetsGo(1140, true, 1, 0), "a fresh squeeze takes control of the same piece");
        hand.Feel(1180, .23f, 0, true, 0, 0);
        Check(hand.LetsGo(1180, true, 0, 0), "the next deliberate opening can release the same piece");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, 1, 0);
        hand.Asked(1010);
        hand.Feel(1050, 0, 0);
        Check(!hand.LetsGo(4100, false), "a piece that never comes");
        Check(!hand.LetsGo(4200, true), "is not let go later");
    }
    {
        core::HandGrab hand;
        Check(!hand.LetsGo(1000, true), "a piece that was there before the hand was looked at stays");
        hand.Feel(1010, 1, 0);
        Check(!hand.LetsGo(1010, true), "while the hand closes on it");
        hand.Feel(1020, 0, 0);
        Check(hand.LetsGo(1020, true), "and goes when the hand opens");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, 0, 1);
        Check(!hand.Reaching(1000), "the trigger is the game's own way to pick up, not a reach");
        Check(!hand.LetsGo(1010, true), "a piece the trigger holds stays");
        hand.Feel(1020, 0, 0.5f);
        Check(!hand.LetsGo(1020, true), "while the trigger is still held");
        hand.Feel(1030, 0, 0.2f);
        Check(hand.LetsGo(1030, true), "and goes when it is let go");
    }

    {
        core::HandGrab hand;
        hand.Feel(1000, 1, 0);
        Check(!hand.LetsGo(1000, true), "a closed hand keeps its piece");
        hand.Feel(1010, 0, 0);
        Check(hand.LetsGo(1010, true), "and an open one lets it go");
        hand.Feel(2000, 0, 0);
        Check(!hand.LetsGo(2000, true), "after a gap, as when the arms stopped, the hand starts afresh and keeps what it holds");
        hand.Feel(2010, 1, 0);
        Check(hand.Reaching(2010) && !hand.LetsGo(2010, true), "a close after the gap is a close on the piece");
        hand.Feel(2020, 0, 0);
        Check(hand.LetsGo(2020, true), "and with an open the piece goes");
        hand.Feel(3000, 1, 0);
        Check(!hand.Reaching(3000), "a grip already closed when the hand comes back is no reach");
    }

    for (const bool trigger : {false, true}) {
        core::HandGrab hand;
        const auto feel = [&](std::uint64_t now, float curl, float input) {
            hand.Feel(now, trigger ? 0 : curl, trigger ? curl : 0, true, trigger ? 0 : input, trigger ? input : 0);
            return hand.LetsGo(now, true, trigger ? 0 : input, trigger ? input : 0);
        };
        Check(!feel(1000, .85f, 1), "a tracked squeeze takes control of the cargo");
        Check(!feel(1251, .85f, 1) && !hand.Reaching(1251), "a squeeze spanning the gap cannot request another piece");
        Check(!feel(1270, .2f, 0), "the first opening after the gap must keep the piece");
        Check(!feel(1290, .85f, 1), "a fresh squeeze takes control of the same piece");
        Check(hand.Reaching(1290) == !trigger, "only the grip starts a reach");
        Check(feel(1310, .2f, 0), "the next deliberate opening can release the piece");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, .85f, 0, true, 1, 0);
        Check(!hand.LetsGo(1000, true, 1, 0), "the physical grip holds cargo before the gap");
        hand.Feel(1251, .10f, 0, true, 1, 0);
        hand.Feel(1270, .85f, 0, true, 1, 0);
        Check(!hand.Reaching(1270), "an eased open curl with a physically closed grip cannot rearm after a gap");
        Check(!hand.LetsGo(1270, true, 1, 0), "the returned squeeze keeps the cargo");
        hand.Feel(1290, .2f, 0, true, 0, 0);
        Check(!hand.LetsGo(1290, true), "only the first physical opening rearms after a gap");
        hand.Feel(1310, .85f, 0, true, 1, 0);
        Check(hand.Reaching(1310) && !hand.LetsGo(1310, true, 1, 0), "the piece can be grasped again");
        hand.Feel(1330, .2f, 0, true, 0, 0);
        Check(hand.LetsGo(1330, true), "a deliberate release after the gap remains available");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, .85f, 0);
        Check(!hand.LetsGo(1000, true), "the piece is held before the gaps");
        hand.Feel(1300, 0, 0);
        hand.Asked(1300);  // a native request answered as sampling resumes
        Check(!hand.LetsGo(1300, true), "a pending request cannot let go on the first opening after a gap");
        hand.Feel(1600, .85f, 0);
        Check(!hand.Reaching(1600) && !hand.LetsGo(1600, true), "the second gap cancels the returned squeeze");
        hand.Feel(1620, 0, 0);
        Check(!hand.LetsGo(1620, true), "an opening from before another gap cannot rearm a later squeeze");
        hand.Feel(1640, .85f, 0);
        Check(hand.Reaching(1640) && !hand.LetsGo(1640, true), "a continuous squeeze retakes control");
        hand.Feel(1890, 0, 0);
        Check(hand.LetsGo(1890, true), "a release at the gap threshold still counts");
    }

    for (const bool lost : {false, true}) {
        core::HandGrab hand;
        hand.Feel(1000, 1, 0);
        hand.Asked(1000, 77);
        Check(!hand.LetsGo(1010, true) && hand.Controls(77), "the hand that took a piece has it");
        for (std::uint64_t t = 1020; lost && t < 1500; t += 14) hand.Feel(t, 0, 0, false);
        const auto back = [&](std::uint64_t from, std::uint64_t to) { for (auto t = from; t <= to; t += 10) hand.Feel(t, 1, 0); };
        back(1500, 1780);
        Check(!hand.Controls(77), "a hand just back does not count yet");
        back(1790, 1830);
        Check(!hand.Reaching(1830) && hand.Controls(77) && !hand.Controls(78), "closed all the while, it has its piece again and no other");
        Check(!hand.LetsGo(1830, true), "and keeps it");
        hand.Feel(1840, 0, 0);
        Check(hand.LetsGo(1840, true), "until it opens");
    }
    // A trigger-only hold survives a tracking gap. Releasing the trigger after recovery must release the crate.
    for (const bool lost : {false, true}) {
        core::HandGrab hand;
        hand.Feel(1000, 0, 1);
        Check(!hand.LetsGo(1000, true) && hand.Controls(77), "the trigger holds a piece");
        for (std::uint64_t t = 1020; lost && t < 2000; t += 14) hand.Feel(t, 0, 0, false);
        for (std::uint64_t t = 2000; t <= 2310; t += 10) hand.Feel(t, 0, 1);
        Check(!hand.LetsGo(2310, true) && hand.Controls(77) && !hand.Controls(78), "and still does after a gap that it stayed closed over");
        Check(!hand.closed() && !hand.Reaching(2310), "which is no grip and no reach");
        hand.Feel(2320, 0, 0);
        Check(hand.LetsGo(2320, true), "until it opens");
    }
    {
        core::HandGrab hand;
        hand.Feel(1000, 0, 1);
        Check(!hand.LetsGo(1000, true) && hand.Controls(77), "the trigger holds a piece");
        hand.Feel(1300, 0, 0);
        for (std::uint64_t t = 1310; t <= 1700; t += 10) hand.Feel(t, 0, 1), Check(!hand.LetsGo(t, true), "and keeps it");
        hand.Feel(1710, 0, 0);
        Check(hand.LetsGo(1710, true), "a trigger that opened in the gap closes on the piece anew");
    }

    const core::Vec3 floor{0.19f, 0.79f, 0};
    Check(core::CargoWithinReach({0.27f, 0.79f, 0.395f}, floor), "take a floor case without pushing the grip into the floor");
    Check(core::CargoWithinReach({0.16f, 0.76f, 0.44f}, floor), "reach the top with either hand");
    Check(!core::CargoWithinReach({0.39f, 0.79f, 0.33f}, floor), "no extra sideways reach toward a different stack");
    Check(!core::CargoWithinReach({0.19f, 0.79f, 0.46f}, floor), "a distant palm never draws the piece up");
    Check(!core::CargoWithinReach({0.19f, 0.79f, -0.35f}, floor), "do not reach through the floor");
    Check(!core::CargoWithinReach({0.19f, 0.79f, 0.82f}, {0.19f, 0.79f, 0.4f}), "no help for raised cargo");
    Check(core::CargoWithinReach({0.45f, 0.79f, 0.4f}, {0.19f, 0.79f, 0.4f}), "direct contact remains available at any height");
    Check(!core::CargoWithinReach({std::nanf(""), 0.79f, 0}, floor), "a corrupt palm cannot have a nearby piece");
    const core::Vec3 tracked{.56f, .79f, .25f}, glove{.39f, .79f, .21f};
    Check(!core::RankCargoContact(tracked, floor, {}), "the tracker is out of reach of the floor case");
    const auto contact = core::RankCargoContact(tracked, floor, glove);
    Check(contact.has_value(), "the solved glove can reach the floor case while the controller is farther away");
    const auto usual = core::RankCargoContact(tracked, {.56f, .495f, .25f}, glove);
    Check(usual && usual->second > contact->second && *usual < *contact,
          "a closer glove fallback cannot replace an existing tracker selection");
    const auto closer = core::RankCargoContact(tracked, {.56f, .65f, .25f}, glove);
    Check(closer && *closer < *usual, "eligible tracker choices still sort by distance");
    Check(!core::RankCargoContact(tracked, floor, core::Vec3{.52f, .79f, .21f}),
          "the fallback cannot take cargo beyond both the controller and the glove");

    // A large case: 60 x 90 x 40 cm, turned, with its origin at the bottom.
    const float s = .6f, c = .8f;
    const core::CargoBox box{{1, 2, .5f}, {c, s, 0}, {-s, c, 0}, {0, 0, 1}, {-.3f, -.45f, 0}, {.3f, .45f, .4f}};
    const auto in_box = [&](float x, float y, float z) { return box.at + box.right * x + box.forward * y + box.up * z; };
    for (const float gap : {.03f, .08f, .16f}) {
        for (const auto palm : {in_box(.3f + gap, .3f, .2f), in_box(-.3f - gap, .3f, .2f), in_box(.2f, .45f + gap, .2f),
                                in_box(.2f, -.45f - gap, .2f), in_box(.2f, .3f, .4f + gap)}) {
            Check(std::abs(core::CargoGap(palm, box) - gap) < .001f, "the distance is to the face, not to the middle");
            Check(!core::RankCargoContact(palm, box.at, {}), "the middle of this case is out of reach from outside");
            Check(core::RankCargoContact(palm, box.at, {}, box).has_value() == (gap < .1f),
                  "touching any face from outside is enough, and well away from it is not");
        }
    }
    Check(core::CargoGap(in_box(0, 0, .1f), box) == 0, "a hand inside the case touches it");
    Check(!core::RankCargoContact({std::nanf(""), 2, .5f}, box.at, {}, box), "a corrupt palm touches no case");
    auto behind = box;
    behind.at = in_box(.7f, 0, 0);
    const auto palm = in_box(.33f, .3f, .2f);
    Check(*core::RankCargoContact(palm, box.at, {}, box) < *core::RankCargoContact(palm, behind.at, {}, behind),
          "between two cases the hand takes the one whose face is nearer");
    // The palm is 9 cm behind the knuckles. A small case is within the old reach from its middle, and nothing touches it.
    const core::CargoBox touched{{0, .9f, 1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-.3f, -.4f, -.2f}, {.3f, .4f, .2f}};
    const core::CargoBox small{{.28f, .33f, 1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-.1f, -.1f, -.1f}, {.1f, .1f, .1f}};
    const core::Vec3 wrist{0, .38f, 1}, knuckles{0, .48f, 1};
    Check(core::CargoGap(wrist, small) > .15f && core::RankCargoContact(wrist, small.at, knuckles, small), "the small case is only in reach");
    Check(*core::RankCargoContact(wrist, touched.at, knuckles, touched) < *core::RankCargoContact(wrist, small.at, knuckles, small),
          "the case under the knuckles comes before one that nothing touches");
    auto beside = small;
    beside.at = {.195f, .38f, 1};
    Check(*core::RankCargoContact(wrist, touched.at, knuckles, touched) < *core::RankCargoContact(wrist, beside.at, knuckles, beside),
          "and before one that is nearer to the wrist than to the glove");

    const core::Vec3 shoulder{0.2f, 0, 1.4f}, forward{0, 1, 0}, up{0, 0, 1};
    Check(core::BehindTheShoulder({0.2f, -0.15f, 1.5f}, shoulder, forward, up), "over the shoulder to the back");
    Check(core::BehindTheShoulder({0.1f, -0.1f, 1.25f}, shoulder, forward, up), "or a little below it");
    Check(!core::BehindTheShoulder({0.2f, -0.02f, 1.5f}, shoulder, forward, up), "beside the shoulder is not behind it");
    Check(!core::BehindTheShoulder({0.2f, 0.4f, 1.4f}, shoulder, forward, up), "in front is not behind");
    Check(!core::BehindTheShoulder({0.25f, -0.15f, 1.0f}, shoulder, forward, up), "behind the hip is not the back");
    Check(core::BehindTheShoulder({0.15f, 0, 1.5f}, shoulder, {0, 0.6f, -0.8f}, {0, 0.8f, 0.6f}),
          "the chest bent forward puts the back higher");

    const auto at_back = [&](core::Vec3 palm) { return core::AtBackpackShoulder(palm, shoulder, forward, up); };
    const core::Vec3 strap{.23f, -.23f, 1.47f}, hip{.23f, -.15f, 1.19f};
    Check(at_back(strap), "the grip can find its own backpack shoulder");
    Check(!at_back({-.23f, -.23f, 1.47f}), "a crossed hand cannot grab the opposite backpack shoulder");
    Check(!at_back({.23f, -.50f, 1.47f}), "a distant hand cannot grab the backpack");
    Check(!at_back(hip), "a hand near the rear hip cannot grab the backpack");
    core::HandGrab backpack;
    backpack.Feel(1000, 0, 0, at_back(hip));
    backpack.Feel(1015, 1, 0, at_back(hip));
    backpack.Feel(1030, 1, 0, at_back(strap));
    Check(!backpack.Reaching(1030), "arriving behind the shoulder with a grip closed at the hip does not take cargo");
    backpack.Feel(1045, 0, 0, at_back(strap));
    backpack.Feel(1060, 1, 0, at_back(strap));
    Check(backpack.Reaching(1060), "opening and closing the grip at its own shoulder arms the backpack grab");
    backpack.Feel(1075, 0, 0, false);
    backpack.Feel(1090, 1, 0, at_back(strap));
    Check(!backpack.Reaching(1090), "losing and recovering tracking cannot repeat the grab");

    return 0;
}
