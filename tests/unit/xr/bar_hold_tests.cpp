// The hands take the motorcycle's handlebar each for itself, steer it together, and never keep it against the player's will.
#include "vehicle_player.h"
#include "xr/hand_steer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <utility>
#include <vector>

namespace {

constexpr int kLock = 32767;
constexpr auto bike = R"({"ok": true, "weapon": false, "vehicle": true, "board": false, "motorcycle": true, "left_handle": [-0.3,-0.45,-0.35], "right_handle": [0.3,-0.45,-0.35], "bare": false})";
constexpr auto armed_bike = R"({"ok": true, "weapon": false, "vehicle": true, "board": false, "motorcycle": true, "left_handle": [-0.3,-0.45,-0.35], "right_handle": null, "bare": false})";
constexpr auto stale = R"({"ok": false, "stale": true})";

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "handlebar: %s\n", why.c_str());
    ++failures;
}

struct Rider : Player {
    std::array<core::Pose*, 2> hand{&hands.pose.left.grip.pose, &hands.pose.right.grip.pose};
    std::array<xr::HandInput*, 2> input{&hands.input.left, &hands.input.right};
    int ms = 16;

    explicit Rider(bool holds = true) : Player(motorcycle) {
        Turn(0);
        Send(bike);
        if (!holds) return;
        input[0]->squeeze = input[1]->squeeze = 1;
        Send(bike);
        Send(bike);
        Check(On() == 3, "both hands take the bar");
        feed.TakeTicks();
    }

    // The controllers as a bar turned by this angle to the right carries them.
    void Turn(float angle) {
        for (int side = 0; side < 2; ++side) {
            const float out = side ? .30f : -.30f;
            hand[side]->position = {out * std::cos(angle), 1.25f, -.35f + out * std::sin(angle)};
        }
    }
    void Send(const char* reply) {
        tick += ms - 16;
        Player::Send(reply);
    }
    std::vector<int> For(int passed, const char* reply = bike, const std::function<void()>& moves = {}) {
        std::vector<int> all;
        for (int at = 0; at < passed; at += ms) {
            if (moves) moves();
            Send(reply);
            all.push_back(Pad(0));
        }
        return all;
    }
    int Pad(int field) const {
        std::istringstream fields(pad);
        std::string word;
        int value = 0;
        for (int i = 0; i < 5; ++i) fields >> word;  // pad xr sample 3 <tick>
        for (int i = 0; i <= field; ++i) if (!(fields >> value)) return 0;
        return value;
    }
    int Throttle() const { return Pad(6); }
    // The hands that the mod is told to draw on the bar.
    unsigned On() const {
        const auto at = arms.find(" bars ");
        return at == std::string::npos ? 0 : static_cast<unsigned>(arms[at + 6] - '0');
    }
    bool Lost(unsigned side) const {
        const auto at = arms.find(" pause ");
        return at != std::string::npos && (arms[at + 7] - '0') >> side & 1;
    }
    std::string LetGo() const { return feed.handlebar().let_go; }
};

void EachHandTakesItsOwnHandle() {
    for (const std::size_t side : {0u, 1u}) {
        Rider rider(false);
        rider.input[side]->squeeze = 1;
        rider.Send(bike);
        const auto ticks = rider.feed.TakeTicks();
        Check((side ? ticks.right : ticks.left).ms > 0 && (side ? ticks.left : ticks.right).ms == 0, "the hand feels it, and only that one");
        rider.Send(bike);
        Check(rider.On() == 1u << side, "one closed hand is on the bar");
        rider.input[1 - side]->squeeze = 1;
        rider.For(48);
        Check(rider.On() == 3, "and the other one when it closes");
        rider.input[side]->squeeze = 0;
        rider.For(48);
        Check(rider.On() == 2u >> side, "an open hand lets go for itself");
        Check(rider.LetGo() == "open_hand", "and says why");
        rider.input[side]->squeeze = 1;
        rider.For(48);
        Check(rider.On() == 3, "it takes the bar again");
    }
}

// In S015 his right hand closed between these places. His left one never closed on any ride, and would hold in the same ones.
void EitherHandHoldsWhereHisRightOneClosed() {
    constexpr auto his = R"({"ok": true, "weapon": false, "vehicle": true, "board": false, "motorcycle": true, "left_handle": [-0.145,-0.565,-0.375], "right_handle": [0.145,-0.565,-0.375], "bare": false})";
    for (const std::size_t side : {0u, 1u}) for (const float out : {.10f, .19f}) for (const float down : {.53f, .60f}) for (const float ahead : {.33f, .42f}) {
        Rider rider(false);
        rider.hand[side]->position = {side ? out : -out, 1.7f - down, -ahead};
        rider.Send(his);
        rider.input[side]->squeeze = 1;
        rider.For(64, his);
        Check(rider.On() == 1u << side, "the left hand takes its handle where the right one takes its own");
    }
}

void OnlyAHandThatClosesThereTakesIt() {
    for (const std::size_t side : {0u, 1u}) {
        const auto take = [&](const std::function<void(Rider&)>& way) {
            Rider rider(false);
            way(rider);
            rider.For(64);
            return (rider.On() >> side & 1) != 0;
        };
        const auto at = [&](float off) {
            return take([&, off](Rider& rider) {
                rider.hand[side]->position.y += off;
                rider.Send(bike);
                rider.input[side]->squeeze = 1;
            });
        };
        Check(at(.19f) && at(-.19f) && !at(.21f) && !at(-.21f), "within 20 cm of the handle");
        Check(!take([&](Rider& rider) {
            rider.hand[side]->position.y += .4f;
            rider.Send(bike);
            rider.input[side]->squeeze = 1;
            rider.For(48);
            rider.hand[side]->position.y -= .4f;
        }), "a fist that passes the bar does not catch it");
        Check(!take([&](Rider& rider) { rider.input[side]->squeeze = .6f; }), "a hand that is half closed is not on it");
        Check(take([&](Rider& rider) {
            rider.input[side]->squeeze = .5f;
            rider.For(160);
            rider.input[side]->squeeze = .8f;
        }), "a hand that closes slowly is");
        Check(!take([&](Rider& rider) {
            rider.hands.pose.left.grip.tracked = rider.hands.pose.right.grip.tracked = false;
            rider.input[side]->squeeze = 1;
            rider.For(48);
            rider.hands.pose.left.grip.tracked = rider.hands.pose.right.grip.tracked = true;
        }), "a hand that closed out of sight is not");
        // Without a word of the handles, nothing of the ride changes.
        Rider rider(false);
        rider.input[side]->squeeze = 1;
        rider.For(400, motorcycle);
        Check(rider.On() == 0, "a bar whose place is not known is not there");
        rider.For(64);
        Check(rider.On() == 0, "and the close is spent");
        // The place came one frame late.
        Rider late(false);
        late.input[side]->squeeze = 1;
        late.For(80, motorcycle);
        late.For(48);
        Check(late.On() == 1u << side, "a place that is a moment late still counts");
    }
}

void AHalfOpenHandHolds() {
    Rider rider;
    rider.input[0]->squeeze = rider.input[1]->squeeze = .22f;
    rider.For(400);
    Check(rider.On() == 3, "a loose grip, as with a finger on the trigger, holds");
    rider.input[1]->squeeze = .20f;
    rider.For(48);
    Check(rider.On() == 1, "an open one does not");
    rider.input[1]->squeeze = .5f;
    rider.For(48);
    Check(rider.On() == 1, "and half a grip does not take it back");
}

void ALostHandStays() {
    for (const std::size_t side : {0u, 1u}) {
        auto lose = [&](Rider& rider, bool seen) { (side ? rider.hands.pose.right : rider.hands.pose.left).grip.tracked = seen; };
        Rider rider;
        lose(rider, false);
        rider.For(900);
        Check(rider.On() == 3 && rider.Lost(static_cast<unsigned>(side)), "a hand out of sight is still drawn on the bar");
        lose(rider, true);
        rider.For(48);
        Check(rider.On() == 3 && !rider.Lost(static_cast<unsigned>(side)), "and goes on when it is seen again");
        lose(rider, false);
        rider.For(1100);
        Check(rider.On() == 2u >> side && rider.LetGo() == "hand_lost", "not for good");
        lose(rider, true);
        rider.For(200);
        Check(rider.On() == 2u >> side, "a fist that comes back does not take it by itself");
        rider.input[side]->squeeze = 0;
        rider.For(32);
        rider.input[side]->squeeze = 1;
        rider.For(48);
        Check(rider.On() == 3, "a hand that opens and closes does");
        // A hand opened while the cameras do not see it.
        lose(rider, false);
        rider.For(48);
        rider.input[side]->squeeze = 0;
        rider.For(48);
        Check(rider.On() == 2u >> side, "opening counts out of sight too");
    }
}

void ThePlayersOtherBusinessComesFirst() {
    // A weapon in the right hand.
    Rider rider;
    rider.For(100, armed_bike);
    Check(rider.On() == 3, "one odd reply is not a weapon");
    rider.For(100);
    Check(rider.On() == 3, "and leaves no trace");
    rider.For(300, armed_bike);
    Check(rider.On() == 1 && rider.LetGo() == "hand_full", "the weapon has the hand, and the other one rides on");
    rider.input[1]->squeeze = 0;
    rider.For(48, armed_bike);
    rider.input[1]->squeeze = 1;
    rider.For(300, armed_bike);
    Check(rider.On() == 1, "a weapon in the hand does not take the bar");
    rider.For(300);
    Check(rider.On() == 1, "nor does the fist that is left when it is put away");
    rider.input[1]->squeeze = 0;
    rider.For(48);
    rider.input[1]->squeeze = 1;
    rider.For(48);
    Check(rider.On() == 3, "a new grip does");

    // A fist that goes from the bar to the ear.
    for (const std::size_t side : {0u, 1u}) {
        Rider caller;
        caller.hand[side]->position = {side ? .16f : -.16f, 1.66f, .07f};
        caller.For(48);
        Check(caller.On() == 2u >> side && caller.LetGo() == "at_ear", "the ear is not the bar");
        caller.hand[side]->position = {side ? .30f : -.30f, 1.25f, -.35f};
        caller.For(200);
        Check(caller.On() == 2u >> side, "the way back takes nothing with a closed fist");
        caller.input[side]->squeeze = 0;
        caller.For(32);
        caller.input[side]->squeeze = 1;
        caller.For(48);
        Check(caller.On() == 3, "an open hand is free to take it again");
    }
}

void EverythingThatEndsTheRideLetsGo() {
    struct End { const char* why; std::function<void(Rider&)> does, undoes; };
    const auto nothing = [](Rider&) {};
    const std::vector<End> ends{
        {"panel", [](Rider& r) { r.feed.Hold(true); }, [](Rider& r) { r.feed.Hold(false); }},
        {"menu", [](Rider& r) { r.feed.OnMenu(core::MenuStick::List); }, [](Rider& r) { r.feed.OnMenu(core::MenuStick::Analog); }},
        {"exit_button", [](Rider& r) { r.hands.input.left.primary = true; }, [](Rider& r) { r.hands.input.left.primary = false; }},
        {"no_focus", [](Rider& r) { r.hands.focused = false; }, [](Rider& r) { r.hands.focused = true; }},
        {"scene", [](Rider& r) { r.feed.Return(r.tick); }, nothing},
    };
    for (const auto& end : ends) {
        Rider rider;
        end.does(rider);
        rider.For(48);
        Check(rider.On() == 0 && rider.LetGo() == end.why, std::string(end.why) + " lets go, not " + rider.LetGo());
        end.undoes(rider);
        rider.For(200);
        Check(rider.On() == 0, std::string(end.why) + ": two fists alone do not take the bar again");
        rider.input[0]->squeeze = rider.input[1]->squeeze = 0;
        rider.For(48);
        rider.input[0]->squeeze = rider.input[1]->squeeze = 1;
        rider.For(64);
        Check(rider.On() == 3, std::string(end.why) + ": two hands that open and close do");
    }
    // A panel that opens and closes between two samples ends it too.
    Rider quick;
    quick.feed.Hold(true);
    quick.feed.Hold(false);
    quick.For(200);
    Check(quick.On() == 0 && quick.LetGo() == "panel", "a panel that was open for a moment lets go");
    for (const char* elsewhere : {walking, truck, riding, coffin}) {
        Rider rider;
        rider.For(48, elsewhere);
        Check(rider.On() == 0 || elsewhere == riding || elsewhere == coffin, "another ride, or none, has no handlebar");
        rider.For(1200, elsewhere);
        Check(rider.On() == 0, "nor has the board");
    }
}

void TheHandsTurnTheBar() {
    for (const int ms : {8, 11, 16, 33}) {
        Rider rider;
        rider.ms = ms;
        Check(std::ranges::all_of(rider.For(200), [](int x) { return x == 0; }), "hands at rest steer nothing");
        rider.Turn(.05f);
        rider.For(100);
        Check(rider.Pad(0) == 0, "three degrees are nothing");
        for (const float way : {1.f, -1.f}) {
            rider.Turn(way * .30f);
            rider.For(100);
            const int half = rider.Pad(0);
            Check(half * way > .60f * kLock && half * way < .72f * kLock, "half the way of the bar is half the steering, past the rest of the stick");
            rider.Turn(way * .70f);
            rider.For(100);
            Check(std::abs(rider.Pad(0)) >= kLock && rider.Pad(0) * way > 0, "and past the lock all of it");
            Check(rider.Pad(1) == 0, "nothing goes to the other axis");
            rider.Turn(0);
            rider.For(100);
            Check(std::abs(rider.Pad(0)) < 400, "straight hands ride straight");
        }
        rider.Turn(.30f);
        const auto held = rider.For(20000);
        Check(std::abs(held.front() - held.back()) < 400, "a long bend keeps its steering");
    }
}

void NeitherLeaningNorTurningOnTheSeatSteers() {
    Rider rider;
    float turned = 0;
    const auto all = rider.For(40000, bike, [&] { rider.Turn(turned += .008f * .016f); });
    Check(std::ranges::all_of(all, [](int x) { return std::abs(x) < 400; }), "a rider who slowly turns on the seat goes straight on");
    // Both hands up, down, near, far and aside, and one of them higher than the other.
    Rider lean;
    for (const auto by : {core::Vec3{0, .15f, 0}, {0, -.2f, 0}, {.2f, 0, 0}, {-.2f, 0, .15f}, {0, 0, -.2f}}) {
        lean.Turn(0);
        for (auto* hand : lean.hand) hand->position = hand->position + by;
        lean.hand[0]->position.y += .12f;
        lean.For(100);
        Check(std::abs(lean.Pad(0)) < 400 && lean.On() == 3, "hands that move together do not steer");
    }
    // The view turns by the stick, and the hands with it.
    Rider looks;
    looks.feed.SetTurn(45);
    looks.hands.input.right.stick_x = 1;
    const auto view = looks.For(200);
    looks.hands.input.right.stick_x = 0;
    looks.For(100);
    Check(looks.feed.turned() != 0, "the view has turned");
    Check(std::ranges::all_of(view, [](int x) { return std::abs(x) < 400; }) && std::abs(looks.Pad(0)) < 400 && looks.On() == 3,
          "turning the view does not turn the bike");
}

void TheThumbWins() {
    Rider rider;
    rider.Turn(.70f);
    rider.For(100);
    rider.hands.input.left.stick_x = -1;
    rider.Send(bike);
    Check(rider.Pad(0) <= -kLock && rider.On() == 3, "the stick has the bike at once, whatever the hands do");
    rider.hands.input.left.stick_x = 0;
    rider.Send(bike);  // the stick itself springs back to its middle
    int last = rider.Pad(0), jump = 0;
    Check(std::abs(last) <= 1700, "a released stick is straight on");
    for (const int x : rider.For(1200)) {
        jump = std::max(jump, std::abs(x - last));
        last = x;
    }
    Check(last >= kLock && jump <= 1700, "and the steering goes back to the hands without a jump");
    rider.Turn(0);
    rider.For(100);
    rider.hands.input.left.stick_x = .20f;
    rider.For(100);
    Check(rider.Pad(0) == 0, "nor steers by itself");
    rider.Turn(-.70f);
    rider.For(100);
    Check(rider.Pad(0) <= -kLock, "a thumb that only rests on the stick takes nothing from the hands");
}

// The furthest that the steering goes in one sample, on the way to `last`.
int Jump(int from, const std::vector<int>& all) {
    int jump = 0;
    for (const int x : all) jump = std::max(jump, std::abs(x - std::exchange(from, x)));
    return jump;
}

void SteeringEndsSoftly() {
    const auto ends = [&](const std::function<void(Rider&)>& how, const char* why) {
        Rider rider;
        rider.Turn(.70f);
        rider.For(100);
        how(rider);
        const auto all = rider.For(900);
        Check(all.back() == 0 && Jump(kLock, all) <= 1700, std::string(why) + " straighten the bike without a jump");
    };
    ends([](Rider& r) { r.input[0]->squeeze = r.input[1]->squeeze = 0; }, "two open hands");
    ends([](Rider& r) { r.hands.pose.left.grip.tracked = r.hands.pose.right.grip.tracked = false; }, "two lost hands");
}

// 20261222, 36:56 to 40:06 of his recording: the right hand alone held the bar all the way and the bike went straight on.
void OneHandSteers() {
    const auto aside = [](Rider& rider, std::size_t side, float metres) { rider.hand[side]->position.x = (side ? .30f : -.30f) + metres; };
    for (const std::size_t side : {0u, 1u}) {
        for (const int ms : {8, 11, 16, 33}) {
            Rider rider(false);
            rider.ms = ms;
            rider.input[side]->squeeze = 1;
            Check(std::ranges::all_of(rider.For(300), [](int x) { return x == 0; }) && rider.On() == 1u << side, "a hand at rest goes straight on");
            for (const float way : {1.f, -1.f}) {
                int last = 0;
                for (const float metres : {.04f, .08f, .12f, .17f, .22f}) {
                    aside(rider, side, way * metres);
                    rider.Send(bike);
                    Check(rider.Pad(0) * way > last + 500, "the hand to one side steers to that side, further the further it goes, at once");
                    last = std::abs(rider.Pad(0));
                }
                aside(rider, side, way * .29f);
                Check(rider.For(100).back() * way >= kLock && rider.Pad(1) == 0, "as far as the lock");
                aside(rider, side, 0);
                Check(rider.For(100).back() == 0, "and back in its place it rides straight on");
            }
            for (const auto by : {core::Vec3{0, .15f, 0}, {0, -.15f, 0}, {0, 0, .15f}, {0, 0, -.15f}, {.022f, 0, 0}, {-.022f, 0, 0}}) {
                aside(rider, side, 0);
                rider.hand[side]->position = rider.hand[side]->position + by;
                Check(rider.For(100).back() == 0 && rider.On() == 1u << side, "up, down, near, far and a tremble are no steering");
                rider.hand[side]->position = rider.hand[side]->position - by;
            }
            rider.hands.pose.left.grip.tracked = rider.hands.pose.right.grip.tracked = false;
            aside(rider, side, .10f);
            Check(rider.For(200).back() == 0, "a hand out of sight says nothing");
            rider.hands.pose.left.grip.tracked = rider.hands.pose.right.grip.tracked = true;
            rider.hands.input.left.stick_x = -1;
            rider.For(100);
            Check(rider.Pad(0) <= -kLock, "the thumb wins over one hand too");
            rider.hands.input.left.stick_x = 0;
            const auto back = rider.For(600);
            Check(back.back() > .3f * kLock && Jump(back.front(), back) <= 1700 * ms / 16, "and gives it back without a jump");
        }
    }
}

#ifdef DS2VR_WITH_REPLAYS
void HisRide() {
#include "recorded_steering.inl"
    Rider rider(false);
    rider.ms = 10;
    rider.hands.input.right.squeeze = 1;
    rider.For(100);
    const float start = rider.hand[1]->position.x;
    const auto wheels = [](int x) {  // what the game makes of the stick
        const float stick = static_cast<float>(x) / 32767;
        return stick ? std::copysign((std::abs(stick) - .278f) / .722f, stick) : 0.f;
    };
    float most = 0, sum = 0, last = 0, way = 0;
    int samples = 0;
    for (std::size_t i = 1; i < kHand.size(); ++i) {
        for (int step = 1; step <= 50; ++step, ++samples) {
            rider.hand[1]->position.x = start + (std::lerp(kHand[i - 1], kHand[i], static_cast<float>(step) / 50) - kHand[0]) / 100;
            rider.Send(bike);
            const float turned = wheels(rider.Pad(0));
            most = std::max(most, std::abs(turned));
            sum += std::abs(turned);
            way += std::abs(turned - last);
            last = turned;
        }
    }
    Check(rider.On() == 2, "the hand stays on the bar all the way");
    Check(most > .25f && most < .55f, "his widest swings take the bike less than half the way to the lock");
    Check(sum / static_cast<float>(samples) < .10f, "and most of the ride is nearly straight");
    Check(way / 27.5f < .35f, "without going from side to side");
}
#endif

// A tremble of 4 mm round a bend is not felt, and a hand that goes 10 cm to the side in a tenth of a second is followed at once.
void WithoutLag() {
    float at = 0;
    for (int ms = 0; ms < 400; ms += 10) {
        at = xr::FollowHand(at, ms / 10 % 2 ? .10f : .104f, 10);
        if (ms > 100) Check(std::abs(at - .102f) < .0012f, "the tremble is taken off");
    }
    at = 0;
    for (int ms = 10; ms <= 100; ms += 10) {
        at = xr::FollowHand(at, .001f * ms, 10);
        Check(std::abs(at - .001f * ms) < .009f, "a real move loses less than a centimetre on the way");
    }
}

// The other hand comes to the bar in a bend, or leaves it there. The bike does not notice.
void ABendGoesOnWhoeverHoldsTheBar() {
    for (const std::size_t side : {0u, 1u}) {
        for (const float way : {1.f, -1.f}) {
            for (const float metres : {.06f, .11f, .25f}) {
                Rider rider(false);
                rider.input[side]->squeeze = 1;
                rider.For(100);
                rider.hand[side]->position.x += way * metres;
                const int bend = rider.For(100).back();
                rider.input[1 - side]->squeeze = 1;
                Check(Jump(bend, rider.For(1500)) < 400 && rider.On() == 3, "the second hand comes to the bar in a bend");
                Check(std::abs(rider.Pad(0) - bend) < 400, "and the bend goes on");
                rider.input[side]->squeeze = 0;
                Check(Jump(bend, rider.For(1500)) < 400 && rider.On() == 2u >> side, "the first one lets go in it");
                Check(std::abs(rider.Pad(0) - bend) < 400, "and it still goes on");
                rider.hand[1 - side]->position.x -= way * metres;
                Check(rider.For(100).back() == 0, "the one that is left leads out of it by the way that led in");
            }
            // Both turn the bar, and then one of them is gone.
            const std::pair<const char*, std::function<void(Rider&)>> ways[]{
                {"opens", [&](Rider& r) { r.input[side]->squeeze = 0; }},
                {"is lost", [&](Rider& r) { (side ? r.hands.pose.right : r.hands.pose.left).grip.tracked = false; }},
                {"goes to the ear", [&](Rider& r) { r.hand[side]->position = {side ? .16f : -.16f, 1.66f, .07f}; }},
            };
            for (const auto& [what, leave] : ways) {
                Rider rider;
                rider.Turn(way * .30f);
                const int bend = rider.For(100).back();
                leave(rider);
                Check(std::abs(bend) > 10000 && Jump(bend, rider.For(1500)) < 400 && std::abs(rider.Pad(0) - bend) < 400,
                      std::string("a bend goes on when one of two hands ") + what);
                rider.hand[1 - side]->position.x += way * .25f;
                Check(rider.For(100).back() * way >= kLock, "and the other one steers on");
            }
        }
        // Straight on, a hand that comes or goes changes nothing either, and a fist beside the bar is not on it.
        Rider rider;
        rider.input[side]->squeeze = 0;
        rider.hand[side]->position.y += .30f;
        Check(std::ranges::all_of(rider.For(300), [](int x) { return x == 0; }), "one hand goes straight on");
        rider.input[side]->squeeze = 1;
        rider.For(48);
        rider.hand[side]->position = rider.hand[side]->position + core::Vec3{.10f, -.15f, .10f};
        Check(std::ranges::all_of(rider.For(300), [](int x) { return x == 0; }) && rider.On() == 2u >> side, "a fist beside the bar steers nothing");
    }
}

void ARepeatedTickChangesNothing() {
    Rider rider;
    rider.Turn(.70f);
    rider.For(100);
    rider.tick -= 16;
    rider.Turn(-.70f);
    rider.Send(stale);
    Check(rider.Pad(0) >= kLock || rider.pad.empty(), "a second sample of one tick keeps the steering of the first");
    rider.tick -= 16;
    rider.input[1]->squeeze = .1f;
    rider.Send(stale);
    rider.Send(bike);
    Check(rider.On() == 1, "but an open hand counts in it");
}

void TwistForTheThrottle() {
    const auto twist = [](Rider& rider, float radians) { rider.hand[1]->orientation = {std::sin(radians / 2), 0, 0, std::cos(radians / 2)}; };
    for (const bool right_first : {false, true}) {
        Rider rider(false);
        rider.input[right_first]->squeeze = 1;
        rider.For(100);
        rider.input[!right_first]->squeeze = 1;
        rider.For(64);
        Check(rider.On() == 3 && rider.Throttle() == 0, "two hands on the bar are no gas");
        twist(rider, .64f);
        rider.For(32);
        Check(rider.Throttle() == 255, "a twist of the right one is, whichever came first");
        rider.input[0]->trigger = 1;
        rider.For(64);
        Check(rider.Throttle() == 0 && rider.Pad(5) == 255, "the brake comes first");
        rider.input[0]->trigger = 0;
        rider.For(64);
        Check(rider.Throttle() == 255, "and the twist goes on after it");
        rider.input[1]->trigger = .4f;
        rider.For(64);
        Check(rider.Throttle() == 102, "the trigger is the throttle whenever it is pulled");
        rider.input[1]->trigger = 0;
        rider.hands.pose.right.grip.tracked = false;
        rider.For(200);
        Check(rider.Throttle() == 0, "a hand out of sight gives no gas");
        rider.hands.pose.right.grip.tracked = true;
        twist(rider, 0);
        rider.For(64);
        Check(rider.Throttle() == 0, "nor when it comes back at rest");
        twist(rider, .32f);
        rider.For(64);
        Check(rider.Throttle() > 100 && rider.Throttle() < 160, "and half a twist is half the gas");
        rider.input[0]->squeeze = 0;
        rider.For(64);
        Check(rider.Throttle() == 0, "one hand alone gives none");
        rider.input[0]->squeeze = 1;
        rider.For(64);
        Check(rider.On() == 3 && rider.Throttle() == 0, "the next grasp starts at rest");
    }
}

// A hand that takes a better hold in a bend, or presses a button there, finds the bar where the other one has kept it.
void AGraspInABendKeepsStraightOn() {
    for (const std::size_t side : {0u, 1u}) {
        for (const float way : {.30f, -.30f}) {
            Rider rider;
            rider.For(200);
            rider.Turn(way);
            const int bend = rider.For(200).back();
            rider.input[side]->squeeze = 0;
            rider.For(160);
            rider.input[side]->squeeze = 1;
            int last = rider.Pad(0), jump = 0;
            for (const int x : rider.For(800)) {
                jump = std::max(jump, std::abs(x - last));
                last = x;
            }
            Check(rider.On() == 3 && std::abs(last - bend) < 400, "the bend goes on after a new grasp in it");
            Check(jump <= 1700, "without a jump");
            rider.Turn(0);
            Check(std::abs(rider.For(200).back()) < 400, "and the way out of it is straight on, not to the other side");
        }
    }
    // Long after it, the hands lie on the bar as they lie, and that is straight on.
    Rider rider;
    rider.input[1]->squeeze = 0;
    rider.For(3000);
    rider.Turn(.30f);
    rider.input[1]->squeeze = 1;
    Check(rider.For(400).back() == 0 && rider.On() == 3, "a grasp after a while starts at rest");
}

// Hands on the bar and a finger on the trigger, as he rides: the wrist has turned a little by the time the finger lets go.
void ATriggerLetGoLeavesNoGas() {
    const auto twist = [](Rider& rider, float radians) { rider.hand[1]->orientation = {std::sin(radians / 2), 0, 0, std::cos(radians / 2)}; };
    Rider rider;
    rider.input[1]->trigger = 1;
    rider.For(300);
    Check(rider.Throttle() == 255, "the trigger is the throttle");
    twist(rider, .20f);
    rider.For(300);
    rider.input[1]->trigger = 0;
    const auto throttles = [&](int passed) {
        int most = 0;
        for (int at = 0; at < passed; at += rider.ms) rider.Send(bike), most = std::max(most, rider.Throttle());
        return most;
    };
    Check(throttles(600) < 10, "a trigger that is let go leaves no gas behind");
    twist(rider, .20f + .32f);
    rider.For(64);
    Check(rider.Throttle() > 100 && rider.Throttle() < 160, "a twist from there gives gas");
    twist(rider, 0);
    Check(throttles(200) < 145, "it ends with the twist");
    rider.For(64);
    Check(rider.Throttle() == 0, "all of it");
    twist(rider, .32f);
    rider.For(64);
    Check(rider.Throttle() > 100 && rider.Throttle() < 160, "and the wrist has its whole way again");
}

}  // namespace

// The handles of the game's motorcycle are a short way apart, so a centimetre there is an angle that a wide bar would have for three.
void ANarrowBarIsAsCalmAsAWideOne() {
    constexpr auto narrow = R"({"ok": true, "weapon": false, "vehicle": true, "board": false, "motorcycle": true, "left_handle": [-0.11,-0.45,-0.35], "right_handle": [0.11,-0.45,-0.35], "bare": false})";
    for (const float half : {.06f, .11f, .15f}) {
        Rider rider(false);
        const auto turn = [&](float angle, float shake) {
            for (int side = 0; side < 2; ++side) {
                const float out = side ? half : -half;
                rider.hand[side]->position = {out * std::cos(angle), 1.25f, -.35f + out * std::sin(angle) + (side ? shake : -shake)};
            }
        };
        turn(0, 0);
        rider.For(48, narrow);
        rider.input[0]->squeeze = rider.input[1]->squeeze = 1;
        rider.For(48, narrow);
        Check(rider.On() == 3, "both hands take a narrow bar");
        float t = 0;
        const auto still = rider.For(4000, narrow, [&] { turn(0, .008f * std::sin(6 * (t += .016f))); });
        Check(std::ranges::all_of(still, [](int x) { return x == 0; }), "hands that tremble do not steer");
        for (const float way : {1.f, -1.f}) {
            turn(way * .70f, 0);
            Check(rider.For(200, narrow).back() * way >= .99f * kLock, "and the whole way of the bar is there");
        }
    }
}

// The maintainer's left stick is worn: with the thumb at rest on it, it says up to a quarter of its way.
void AWornStickDoesNotSteer() {
    for (const float worn : {.10f, .25f, -.25f}) {
        Rider rider;
        auto& stick = rider.hands.input.left.stick_x;
        stick = worn;
        auto all = rider.For(1000);
        Check(std::ranges::all_of(all, [](int x) { return x == 0; }), "hands that go straight on go straight on");
        rider.Turn(.26f);
        const int bend = rider.For(200).back();
        Check(bend > .50f * kLock && bend < .66f * kLock, "the hands steer over it");
        stick = 1;
        rider.For(200);
        Check(rider.Pad(0) > .95f * kLock, "the thumb takes the steering");
        stick = worn;
        Check(std::abs(rider.For(1000).back() - bend) < 100, "and gives it back when it only rests there");
        rider.input[1]->squeeze = 0;
        Check(std::abs(rider.For(1000).back() - bend) < 100, "one hand alone steers over it too");
        rider.input[0]->squeeze = 0;
        Check(std::abs(rider.For(1000).back()) < .3f * kLock, "an empty bar leaves the stick as it is");
    }
}

int main() {
    AWornStickDoesNotSteer();
    ANarrowBarIsAsCalmAsAWideOne();
    EachHandTakesItsOwnHandle();
    EitherHandHoldsWhereHisRightOneClosed();
    OnlyAHandThatClosesThereTakesIt();
    AHalfOpenHandHolds();
    ALostHandStays();
    ThePlayersOtherBusinessComesFirst();
    EverythingThatEndsTheRideLetsGo();
    TheHandsTurnTheBar();
    NeitherLeaningNorTurningOnTheSeatSteers();
    TheThumbWins();
    SteeringEndsSoftly();
    OneHandSteers();
#ifdef DS2VR_WITH_REPLAYS
    HisRide();
#endif
    WithoutLag();
    ABendGoesOnWhoeverHoldsTheBar();
    ARepeatedTickChangesNothing();
    TwistForTheThrottle();
    AGraspInABendKeepsStraightOn();
    ATriggerLetGoLeavesNoGas();
    return failures ? 1 : 0;
}
