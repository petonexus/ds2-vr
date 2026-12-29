// Once the right hand holds the truck's lever, only that hand opening, the exit and a menu let go of it.
#include "vehicle_player.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <utility>
#include <vector>

namespace {

constexpr int kLock = 32767, kBand = 1700;  // one sample of 16 ms never moves the steering further than this

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "lever: %s\n", why.c_str());
    ++failures;
}

struct Driver : Player {
    core::Pose& hand = hands.pose.right.grip.pose;
    xr::HandInput& right = hands.input.right;
    xr::HandInput& left = hands.input.left;

    // The hand closes on the lever and moves this far to the right. To the left only once it would have settled.
    explicit Driver(float pushed) : Player(truck) {
        hand.position = {.27f, 1.07f, -.25f};
        Send(truck);
        right.squeeze = 1;
        Send(truck);
        Check(feed.TakeTicks().right.ms > 0, "the hand takes it");
        if (pushed < 0) For(900);
        hand.position.x += pushed;
        Send(truck);
    }

    int Steering() const {
        std::istringstream fields(pad);
        std::string word;
        int x = 0;
        for (int i = 0; i < 5; ++i) fields >> word;  // pad xr sample 3 <tick>
        fields >> x;
        return x;
    }

    std::vector<int> For(int ms) {
        std::vector<int> all;
        for (int passed = 0; passed < ms; passed += 16) {
            Send(truck);
            all.push_back(Steering());
        }
        return all;
    }

    bool Holds() {
        hand.position.x = .27f + .20f;
        For(600);
        const bool one = Steering() == kLock;
        hand.position.x = .27f - .20f;
        For(1000);
        return one && Steering() < -kLock;
    }
};

// The right hand as the mod gets it. "lever" asks for the glove on the lever, wherever the controller is.
struct Sent {
    bool there = false, lost = false, lever = false;
    core::Vec3 at{};
    core::Quat turn{};
    float curl = 0;
};
Sent Right(const Player& player) {
    Sent sent;
    std::istringstream fields(player.arms);
    std::string word;
    for (int i = 0; i < 4 && fields >> word; ++i) {}  // arms sample 3 <tick>
    const auto pose = [&](core::Vec3& at, core::Quat& turn) {
        if (!(fields >> word) || word == "lost" || word == "neutral") return false;
        at.x = std::stof(word);
        fields >> at.y >> at.z >> turn.x >> turn.y >> turn.z >> turn.w;
        return true;
    };
    core::Vec3 other;
    core::Quat aside;
    pose(other, aside);  // the head
    if (pose(other, aside)) fields >> word >> word >> word;  // the left hand and its fingers
    sent.there = pose(sent.at, sent.turn);
    const auto rest = std::string(std::istreambuf_iterator<char>(fields), {});
    const auto has = [&](const char* token) { return rest.find(token) != std::string::npos; };
    sent.lost = has(" pause 2") || has(" pause 3");
    sent.lever = has(" lever");
    std::istringstream curls(rest);
    curls >> sent.curl;
    return sent;
}

bool Steady(const std::vector<int>& all, int value) {
    return std::ranges::all_of(all, [&](int x) { return x == value; });
}

bool Smooth(int before, const std::vector<int>& all) {
    for (const int x : all) {
        if (std::abs(x - before) > kBand) return false;
        before = x;
    }
    return true;
}

// The left grip closes in front of the wheel, moves as a two-handed turn would and opens again.
void TheLeftGripLeavesItAlone() {
    Driver player(.20f);
    auto& other = player.hands.pose.left.grip.pose.position;
    player.left.squeeze = 1;
    Check(Steady(player.For(200), kLock), "closing the left grip lets go");
    other.y -= .20f;
    Check(Steady(player.For(200), kLock), "the wheel steers beside the lever");
    player.hand.position.x = .27f;
    Check(Steady(player.For(64), 0), "the lever steers with both hands closed");
    player.left.squeeze = 0;
    player.For(64);
    Check(player.Holds(), "opening the left grip lets go");
}

// A thumb that rests on a worn stick pushes it a quarter of the way. The other hand still takes the lever, and a real push refuses.
void AThumbAtRestLetsItBeTaken() {
    for (const float stick : {.24f, -.24f, .5f}) {
        Player player(truck);
        player.hands.pose.right.grip.pose.position = {.27f, 1.07f, -.25f};
        player.hands.input.left.stick_x = stick;
        player.hands.input.left.thumb_touch = true;
        player.Send(truck);
        player.hands.input.right.squeeze = 1;
        player.Send(truck);
        Check((player.feed.TakeTicks().right.ms > 0) == (stick < .3f), "the left stick at " + std::to_string(stick) + " and the lever");
    }
}

// S104/003: with the left controller squeezed to 0.5 the right hand took nothing at the lever. Only where the right
// hand closes says what it holds, whatever the left one does with its controller.
void AClosedLeftHandDoesNotRefuseIt() {
    constexpr core::Vec3 lap{-.30f, 1.08f, -.22f}, on_the_wheel{-.20f, 1.35f, -.40f}, hanging{-.35f, 1.05f, .12f};
    for (const auto place : {lap, on_the_wheel, hanging}) {
        for (const float squeeze : {.2f, .41f, .5f, .65f, .8f, 1.f}) {
            for (const bool together : {false, true}) {
                Player player(truck);
                auto& hand = player.hands.pose.right.grip.pose.position;
                auto& left = player.hands.input.left;
                player.hands.pose.left.grip.pose.position = place;
                hand = {.27f, 1.07f, -.25f};
                if (!together) left.squeeze = squeeze;
                for (int i = 0; i < 5; ++i) player.Step(truck, "0 0 0 0");
                left.squeeze = squeeze;
                player.hands.input.right.squeeze = 1;
                player.Step(truck, "0 0 0 0");
                Check(player.feed.TakeTicks().right.ms > 0, "a closed left hand keeps the right one from the lever");
                hand.x += .20f;
                player.Step(truck, "32767 0 0 0");
                player.hands.pose.left.grip.pose.position.y -= .15f;
                player.Step(truck, "32767 0 0 0");
                hand.x -= .20f;
                player.Step(truck, "0 0 0 0");
                left.squeeze = 0;
                player.Step(truck, "0 0 0 0");
                Check(player.feed.truck_lever().held && Right(player).lever, "the left hand opens and the right one loses the lever");
            }
        }
    }
}

// S103/013: an open hand on the cap closed at once and took nothing. The headset draws 90 frames a second and the clock
// moves 64 times, so the game refuses every third sample as a repeat. A repeat of an open hand must not spend its opening.
void ARepeatedSampleDoesNotSpendTheOpening() {
    constexpr auto repeated = R"({"ok": false, "stale": true})";
    for (const int closing : {0, 5, 14}) {  // frames the hand takes to close
        int lost = 0;
        for (int phase = 0; phase < 64; ++phase) {
            Player player(truck);
            player.hands.pose.right.grip.pose.position = {.27f, 1.07f, -.25f};
            for (int frame = 0, clock = 0; frame < 60; ++frame) {
                const int now = (frame * 64 * 64 / 90 + phase) / 64;
                if (now == clock) player.tick -= 16;
                const int closed = frame - 30;
                player.hands.input.right.squeeze = closed < 0 ? 0 : closing ? std::min(1.f, static_cast<float>(closed) / closing) : 1;
                player.Send(now == std::exchange(clock, now) ? repeated : truck);
            }
            lost += !player.feed.truck_lever().held;
        }
        if (lost) std::fprintf(stderr, "lever: closing in %d frames is lost at %d of 64 phases\n", closing, lost);
        Check(!lost, "a repeated sample spends the opening of the hand");
    }
    // A hand that closed elsewhere is only open again when a sample that counts says so.
    Player player(truck);
    auto& hand = player.hands.pose.right.grip.pose.position;
    auto& squeeze = player.hands.input.right.squeeze;
    player.Send(truck);
    squeeze = 1;
    player.Send(truck);
    squeeze = 0;
    player.tick -= 16;
    player.Send(repeated);
    squeeze = 1;
    hand = {.27f, 1.07f, -.25f};
    player.Send(truck);
    Check(!player.feed.truck_lever().held, "a repeated sample starts an opening");
}

// Two hands that closed on the wheel are on the wheel. The right one has to open before it can take the lever.
void AHandFromTheWheelHasToOpenFirst() {
    Player player(truck);
    auto& hand = player.hands.pose.right.grip.pose.position;
    auto& right = player.hands.input.right;
    auto& left = player.hands.input.left;
    player.Send(truck);
    left.squeeze = right.squeeze = 1;
    for (int i = 0; i < 5; ++i) player.Send(truck);
    hand.y -= .25f;
    player.Send(truck);
    Check(player.pad.find(" 32767 0 0 0") != std::string::npos, "the two-handed wheel no longer steers");
    hand = {.27f, 1.07f, -.25f};
    for (int i = 0; i < 20; ++i) player.Send(truck);
    left.squeeze = 0;
    for (int i = 0; i < 20; ++i) player.Send(truck);
    Check(!player.feed.TakeTicks().right.ms && !player.feed.truck_lever().held, "a grip from the wheel became a grip on the lever");
    left.squeeze = 1;
    right.squeeze = 0;
    for (int i = 0; i < 5; ++i) player.Send(truck);
    right.squeeze = 1;
    player.Send(truck);
    Check(player.feed.TakeTicks().right.ms && player.feed.truck_lever().held, "the left hand on the wheel refuses a new grasp");
}

// The stick steers at once. The lever comes back when the stick rests, without a new grasp and without a jump.
void TheStickBorrowsIt() {
    for (const float pushed : {.20f, 0.f, -.20f}) {
        Driver player(pushed);
        const int lever = player.Steering();
        player.left.stick_x = -.425f;
        Check(Steady(player.For(400), -16384), "a pushed stick steers");
        player.left.stick_x = .85f;
        Check(Steady(player.For(400), kLock), "a pushed stick steers to the other side");
        player.left.stick_x = 0;
        const auto back = player.For(600);
        Check(Smooth(0, back), "the steering jumps when the lever takes over");
        Check(back.back() == lever, "the lever does not take over from the stick");
        Check(!player.feed.TakeTicks().right.ms, "it is no new grasp");
        Check(player.Holds(), "the lever is lost after the stick");
    }
    // A thumb that rests on the stick after a push does not keep the lever away.
    Driver player(.20f);
    player.left.stick_x = -.6f;
    player.For(64);
    player.left.stick_x = -.18f;
    Check(player.For(700).back() == kLock, "a resting thumb keeps the lever away");
    // The hand opens while the stick steers. Nothing is held when the stick rests.
    player.left.stick_x = -.425f;
    player.For(64);
    player.right.squeeze = 0;
    player.For(64);
    player.left.stick_x = 0;
    Check(Steady(player.For(200), 0), "an open hand under the stick keeps the lever");
}

// The headset loses sight of the hand, of its controller, or of everything.
void AnUnseenHandKeepsIt() {
    const std::function<void(Driver&, bool)> losses[]{
        [](Driver& p, bool seen) { p.hands.pose.right.grip.tracked = seen; },
        [](Driver& p, bool seen) { p.hands.pose.right.grip.tracked = seen; p.right.active = seen; p.right.squeeze = seen ? 1.f : 0.f; },
        [](Driver& p, bool seen) { p.head_seen = seen; },
    };
    for (const auto& see : losses) {
        Driver player(.20f);
        see(player, false);
        Check(Steady(player.For(224), kLock), "the steering does not wait for the hand");
        const auto away = player.For(640);
        Check(Smooth(kLock, away) && std::ranges::is_sorted(away, std::greater{}) && away.back() == 0, "no easing to straight");
        see(player, true);
        const auto back = player.For(600);
        Check(Smooth(0, back) && back.back() == kLock, "the hand that is back does not go on");
        Check(!player.feed.TakeTicks().right.ms && player.Holds(), "a short loss lets go");

        see(player, false);
        player.For(1100);
        see(player, true);
        player.hand.position.x = .47f;
        Check(Steady(player.For(200), 0), "a long loss keeps the lever");
    }
    // The hand opens out of sight.
    Driver player(.20f);
    player.hands.pose.right.grip.tracked = false;
    player.For(96);
    player.right.squeeze = 0;
    player.For(32);
    Check(player.Steering() == 0, "a hand that opens out of sight still steers");
    player.hands.pose.right.grip.tracked = true;
    player.For(32);
    Check(player.Steering() == 0, "a hand that opened out of sight still steers");
    // The left hand is no part of it.
    Driver other(.20f);
    other.hands.pose.left.grip.tracked = false;
    Check(Steady(other.For(1200), kLock), "a lost left hand disturbs the lever");
    // The thumb goes on steering while the right hand is away.
    Driver thumb(.20f);
    thumb.hands.pose.right.grip.tracked = false;
    thumb.For(64);
    thumb.left.stick_x = -.425f;
    Check(Steady(thumb.For(64), -16384), "the stick waits for the unseen hand");
}

// These still let go, and a hand that stays closed does not take the lever again.
void TheseLetGo() {
    struct Case { const char* why; std::function<void(Driver&)> act; };
    const Case cases[]{
        {"exit_button", [](Driver& p) { p.left.primary = true; p.Send(truck); p.left.primary = false; }},
        {"exit_button", [](Driver& p) { p.left.menu = true; p.Send(truck); p.left.menu = false; }},
        {"left_truck", [](Driver& p) { p.Send(walking); }},
        {"left_truck", [](Driver& p) { p.Send(motorcycle); }},
        {"panel", [](Driver& p) { p.feed.Hold(true); p.Send(truck); p.feed.Hold(false); }},
        {"menu", [](Driver& p) { p.feed.OnMenu(core::MenuStick::List); p.feed.OnMenu(core::MenuStick::Analog); }},
        {"open_hand", [](Driver& p) { p.right.squeeze = 0; p.Send(truck); }},
    };
    for (const auto& c : cases) {
        Driver player(.20f);
        c.act(player);
        if (player.right.squeeze > 0) {
            player.For(64);
            Check(Steady(player.For(200), 0), std::string(c.why) + ": the lever is still held");
        }
        const auto state = player.feed.truck_lever();
        Check(!state.held && !state.steering && state.let_go == std::string(c.why), std::string(c.why) + ": the status says " + state.Text());
    }
}

// 2026-12-21, first ride: the hand held the lever from 18:50 to 19:42 of the recording and the mod drew it at the controller
// as soon as one reply came late or left the handle out. While it holds, every sample says so.
void TheHandIsDrawnOnIt() {
    constexpr auto no_handle = R"({"ok": true, "weapon": false, "vehicle": true, "board": false, "truck": true, "bare": false})";
    constexpr auto far_handle = R"({"ok": true, "weapon": false, "vehicle": true, "board": false, "truck": true, "truck_handle": [0.27,-0.42,-0.75], "bare": false})";
    Driver player(0);
    Check(Right(player).lever, "the sample after the grasp says so");
    for (const auto* reply : {no_handle, far_handle, R"({"ok": false, "stale": true})"}) {
        for (int i = 0; i < 20; ++i) {
            player.hand.position.z -= .005f;
            player.Send(reply);
            Check(Right(player).lever && !Right(player).lost, "a reply without the lever, or with one far away, takes the hand off it");
        }
        player.Send(truck);
        player.hand.position.z += .10f;
    }
    player.left.stick_x = .85f;
    player.For(200);
    Check(Right(player).lever, "steering with the stick takes the hand off the lever");
    player.left.stick_x = 0;
    for (const float squeeze : {.8f, .5f, .3f, .21f}) {
        player.right.squeeze = squeeze;
        player.Send(truck);
        Check(Right(player).lever, "a looser hand still holds it");
    }
    player.right.squeeze = .2f;
    player.Send(truck);
    Check(Right(player).there && !Right(player).lever, "an open hand is drawn at its controller in the same sample");
}

void ALostHandIsDrawnOnIt() {
    const std::function<void(Driver&, bool)> losses[]{
        [](Driver& p, bool seen) { p.hands.pose.right.grip.tracked = seen; },
        [](Driver& p, bool seen) { p.hands.pose.right.grip.tracked = seen; p.right.active = seen; p.right.squeeze = seen ? 1.f : 0.f; },
    };
    for (const auto& see : losses) {
        Driver player(.05f);
        player.hand.orientation = {0, .6f, 0, .8f};
        player.Send(truck);
        const auto before = Right(player);
        see(player, false);
        player.For(900);
        const auto away = Right(player);
        Check(away.there && away.lost && away.lever && away.turn.y == before.turn.y && away.curl == before.curl,
              "a hand out of sight stays on the lever as it was");
        see(player, true);
        player.hand.orientation = {0, 0, 0, 1};
        player.Send(truck);
        const auto back = Right(player);
        Check(back.lever && !back.lost && back.turn.y != before.turn.y, "it turns with the controller again as soon as it is seen");
        see(player, false);
        player.For(1100);
        Check(!Right(player).lever, "a hand that is gone for good leaves the lever");
    }
    Driver opened(.05f);
    opened.hands.pose.right.grip.tracked = false;
    opened.For(96);
    opened.right.squeeze = 0;
    opened.Send(truck);
    Check(!Right(opened).lever, "a hand that opens out of sight leaves it at once");
}

void OtherHandsAreNotOnIt() {
    Player open(truck);
    open.hands.pose.right.grip.pose.position = {.27f, 1.07f, -.25f};
    for (int i = 0; i < 20; ++i) open.Send(truck);
    Check(Right(open).there && !Right(open).lever, "an open hand at the lever does not hold it");
    for (const auto* ride : {motorcycle, riding, coffin, unknown_ride, walking}) {
        Player other(ride);
        other.hands.pose.right.grip.pose.position = {.27f, 1.07f, -.25f};
        other.Send(ride);
        other.hands.input.left.squeeze = other.hands.input.right.squeeze = 1;
        for (int i = 0; i < 20; ++i) {
            other.Send(ride);
            Check(!Right(other).lever, "only the truck has the lever");
        }
    }
    Driver player(0);
    player.Send(motorcycle);
    player.Send(motorcycle);
    Check(!Right(player).lever, "a new ride has no lever");
}

// 20261222, 22:11 of his recording: "it goes too much to one side". The game steers nothing with the first .278 of the stick, and
// 12 cm of the hand were all of it, so 4 cm did nothing and the next 7 were the whole way to the lock.
void ItSteersGently() {
    const auto wheels = [](float metres) {  // of the lock, as the game takes the stick
        Driver player(metres);
        const float stick = static_cast<float>(player.Steering()) / kLock;
        return std::copysign(std::max(0.f, std::abs(stick) - .278f) / (1 - .278f), stick);
    };
    for (const float way : {1.f, -1.f}) {
        Check(wheels(way * .010f) == 0, "a tremble steers");
        Check(wheels(way * .025f) * way > .01f, "the wheels wait for a hand that has moved 2.5 cm");
        Check(wheels(way * .05f) * way > .06f && wheels(way * .05f) * way < .15f, "5 cm are not a tenth of the lock");
        Check(wheels(way * .08f) * way > .18f && wheels(way * .08f) * way < .30f, "8 cm are not a quarter of it");
        Check(wheels(way * .12f) * way > .42f && wheels(way * .12f) * way < .56f, "12 cm are not half of it");
        Check(wheels(way * .185f) * way > .999f, "18 cm do not reach the lock");
        float last = 0, step = 0;
        for (float metres = 0; metres < .19f; metres += .005f) {
            const float now = wheels(way * metres) * way;
            Check(now >= last, "further is less");
            Check(now - last < .055f && (now > .999f || now - last > step - .002f), "half a centimetre turns the wheels by a jump, or less than the one before");
            step = now - std::exchange(last, now);
        }
    }
    // The wheels answer in the same sample, and stand still with the hand.
    Driver player(0);
    player.hand.position.x += .10f;
    const int first = player.For(16).back();
    Check(first > kLock / 3 && Steady(player.For(500), first), "the wheels lag behind the hand");
}

// S016, 31:13 to 31:33 of his recording. The arm sinks towards the body as the fingers close, 4 to 11 cm in the first
// second of most grasps, and that was a pull to the left. A hand that really pushes still steers, either way.
void AHandThatSettlesDoesNotSteer() {
    Driver player(0);
    for (int i = 0; i < 30; ++i) {  // .48 s
        player.hand.position.x -= .002f;
        player.hand.position.z += .001f;
        player.Send(truck);
        Check(player.Steering() == 0, "a hand that settles after closing steers");
    }
    player.For(1000);
    player.hand.position.x -= .12f;
    Check(player.For(16).back() < -kLock / 2, "a settled hand no longer steers to the left");
    player.hand.position.x += .24f;
    Check(player.For(16).back() > kLock / 2, "a settled hand no longer steers to the right");

    Driver right(0);
    right.hand.position.x += .12f;
    Check(right.For(16).back() > kLock / 2, "a push to the right waits");
    Driver left(0);
    left.hand.position.x -= .20f;
    Check(left.For(16).back() < -kLock / 2, "a wide push to the left waits");
    // A trembling hand does not use the room up bit by bit.
    Driver shaking(0);
    for (int i = 0; i < 40; ++i) {
        shaking.hand.position.x += i % 2 ? .01f : -.01f;
        shaking.Send(truck);
    }
    Check(Steady(shaking.For(200), 0), "a trembling hand walks away from its centre");
    // Late, it is a push like any other.
    Driver late(0);
    late.For(1000);
    late.hand.position.x -= .05f;
    Check(late.For(16).back() < -kLock / 4, "a late pull to the left does not steer");
}

// The right stick turns the view, and the lever stands elsewhere before him. The hand goes there, 14 cm in his ride, and the
// truck went to the lock.
void AHandThatFollowsTheTurnedViewDoesNotSteer() {
    const auto turn = [](Driver& player, float way, int snaps) {
        for (int i = 0; i < snaps; ++i) {
            player.right.stick_x = way;
            player.For(48);
            player.right.stick_x = 0;
            player.For(48);
        }
    };
    for (const float way : {1.f, -1.f}) {
        Driver player(0);
        player.For(1000);
        turn(player, way, 1);
        Check(player.Steering() == 0, "a turned view steers by itself");
        Check(player.feed.truck_lever().held, "a turned view lets go");
        for (int i = 0; i < 20; ++i) {
            player.hand.position.x -= way * .007f;
            player.Send(truck);
            Check(player.Steering() == 0, "the hand that follows the lever steers");
        }
        player.For(1200);
        Check(player.Steering() == 0, "the steering comes late");
        player.hand.position.x -= way * .12f;
        Check(-way * player.For(16).back() > kLock / 2, "it no longer steers after the turn");
        player.hand.position.x += way * .24f;
        Check(way * player.For(16).back() > kLock / 2, "it no longer steers back after the turn");

        // Away from the lever the hand steers at once.
        Driver against(0);
        against.For(1000);
        turn(against, way, 1);
        against.hand.position.x += way * .12f;
        Check(way * against.For(16).back() > kLock / 2, "a push against the turn waits");

        // What the hand steers when the view turns stays, and it can go back to straight.
        Driver bend(way * .12f);
        bend.For(1000);
        bend.hand.position.x = .27f + way * .12f;
        const int before = bend.For(16).back();
        turn(bend, way, 1);
        Check(bend.Steering() == before, "a turn changes the steering of a still hand");
        bend.hand.position.x -= way * .12f;
        Check(bend.For(16).back() == 0, "the hand cannot steer back to straight after a turn");
        Driver along(-way * .12f);
        const int held = along.Steering();
        turn(along, way, 1);
        Check(held && along.Steering() == held, "a turn takes the steering from a still hand");

        // Turned back, the lever is where it was: nothing is left to follow, and a hand that was on its way goes back.
        for (const float push : {1.f, -1.f}) {
            Driver back(0);
            back.For(1000);
            turn(back, way, 1);
            turn(back, -way, 1);
            back.hand.position.x += push * .12f;
            Check(push * back.For(16).back() > kLock / 2, "a push waits after a turn there and back");
        }
        Driver half(0);
        half.For(1000);
        turn(half, way, 1);
        const auto go = [&](float to) {
            for (int i = 0; i < 10; ++i) {
                half.hand.position.x += to * .007f;
                half.Send(truck);
                Check(half.Steering() == 0, "a hand half way to the lever steers as the view turns back");
            }
        };
        go(-way);
        turn(half, -way, 1);
        go(way);
        half.For(1200);
        Check(half.Steering() == 0, "nor later");

        // A turn right after the grasp leaves the hand its way of settling.
        Driver settles(0);
        turn(settles, way, 1);
        for (int i = 0; i < 25; ++i) {
            settles.hand.position.x -= .002f;
            settles.Send(truck);
            Check(settles.Steering() == 0, "a hand that settles steers after a turn");
        }
    }
}

void TheStatusFollows() {
    Player fresh(truck);
    Check(fresh.feed.truck_lever().Text() == R"({"held": false, "steering": 0, "let_go": "none"})", "status before the first grasp");
    Driver player(-.0675f);
    Check(player.feed.truck_lever().Text() == R"({"held": true, "steering": -41, "let_go": "none"})", "status of a hand 7 cm to the left");
    player.hands.pose.right.grip.tracked = false;
    player.For(1100);
    Check(player.feed.truck_lever().Text() == R"({"held": false, "steering": 0, "let_go": "hand_lost"})", "status after a long loss");
}

}  // namespace

int main() {
    TheStatusFollows();
    ItSteersGently();
    AHandThatSettlesDoesNotSteer();
    AHandThatFollowsTheTurnedViewDoesNotSteer();
    TheLeftGripLeavesItAlone();
    AClosedLeftHandDoesNotRefuseIt();
    ARepeatedSampleDoesNotSpendTheOpening();
    AHandFromTheWheelHasToOpenFirst();
    AThumbAtRestLetsItBeTaken();
    TheStickBorrowsIt();
    AnUnseenHandKeepsIt();
    TheseLetGo();
    TheHandIsDrawnOnIt();
    ALostHandIsDrawnOnIt();
    OtherHandsAreNotOnIt();
    return failures ? 1 : 0;
}
