// What a real hand adds to a reload: a gun still on its way up to the aim, a hand out of sight, a turn, a crouch.
#include "reload_attempt.h"

namespace {

// The aim state's update can return before it reads any input, INFERRED while the arms raise the gun. In the session of
// 2026-12-21, 18:43, quick shots left 172 to 281 ms after the game had said that it aims. A reload pressed sooner may be lost.
void TheReloadWaitsUntilTheGunIsRaised() {
    int failures = 0;
    for (const int interval : {8, 11, 14, 20, 33}) for (const int linger : {0, 60, 150, 400}) {
        Attempt a;
        a.rifle = true;
        a.native_aim = true;
        a.sight = false;
        a.raise_ms = 250;
        a.controls.input.left.trigger = 0;
        for (int i = 0; i < 10; ++i) a.Move(0, 0, interval);
        const int steps = 600 / interval;
        for (int i = 0; i <= steps; ++i) a.Move(float(i) / steps, 1, interval);
        for (int t = 0; t < linger; t += interval) a.Move(1, 1, interval);
        for (int t = 0; t < 900; t += interval) a.Move(1, 0, interval);
        if (a.presses != 1 || a.native_reloads != 1 || a.buttons) {
            std::fprintf(stderr, "raise at %d ms, open %d ms after the well: %d presses, %d taken by the game\n", interval, linger,
                         a.presses, a.native_reloads);
            ++failures;
        }
    }
    Check(!failures, "the one press comes when the raised gun can take it");
}

// As the gun rises, the game calls the left hand busy for one reply. In the session of 2026-12-21, 22:50, eight of the ten aims
// that began with a magazine in the hand took it away so, and he had to reach for the hip again.
void TheRisingAimLeavesTheMagazineInTheHand() {
    int failures = 0;
    for (const int interval : {8, 11, 14, 33}) for (const bool own_aim : {false, true}) for (const int replies : {1, 2, 40}) {
        Attempt a;
        a.rifle = a.native_aim = true;
        a.sight = false;
        a.raise_ms = 250;
        a.raise_busy = replies;
        a.controls.input.left.trigger = 0;
        a.feed.SetManualReload(true);
        for (int i = 0; i < 10; ++i) a.Move(0, 0, interval);
        const int steps = 600 / interval;
        int blinks = 0;
        for (int i = 0; i <= steps; ++i) {
            if (own_aim && i == steps / 2) a.controls.input.right.squeeze = 1;
            a.Move(float(i) / steps, 1, interval);
            blinks += i > 2 && !a.feed.magazines().fresh;
        }
        for (int t = 0; t < 500; t += interval) a.Move(1, 1, interval), blinks += !a.feed.magazines().fresh;
        const bool held = a.feed.magazines().fresh.has_value(), kept = replies < 40;
        for (int t = 0; t < 900; t += interval) a.Move(1, 0, interval);
        if (held != kept || (kept && blinks) || a.presses != int(kept) || a.native_reloads != int(kept)) {
            std::fprintf(stderr, "%d ms frames, %s, busy for %d replies: held %d, gone in %d frames, %d reloads, %s\n", interval,
                         own_aim ? "his aim" : "the reload's aim", replies, held, blinks, a.presses, a.feed.reload_refusal());
            ++failures;
        }
    }
    Check(!failures, "a hand called busy for a moment keeps its magazine, and one that is busy for long gives it up");
}

// B may come while the left hand is out of the cameras' sight, busy, or while the gun still fires. The reply offers no magazine
// then, and the gun is the same.
void BNeverReloadsAHandFedGun() {
    for (const std::string_view mode : {"left hand lost", "firing", "not offered", "right hand lost"}) {
        Attempt a;
        a.rifle = true;
        a.feed.SetManualReload(true);
        for (int i = 0; i < 4; ++i) a.Move(1, 0);
        a.magazine.clear();
        if (mode == "left hand lost") a.controls.pose.left.grip.tracked = false;
        if (mode == "right hand lost") a.controls.pose.right.grip.tracked = false;
        if (mode == "firing") a.controls.input.right.trigger = 1;
        a.Move(1, 0);
        a.controls.input.right.secondary = true;
        for (int i = 0; i < 6; ++i) a.Move(1, 0);
        if (a.presses) std::fprintf(stderr, "B with %s reached the game\n", mode.data());
        Check(!a.presses, "with a gun fed by hand, B never reaches the game");
    }
    Attempt other;  // the next gun reloads by itself again
    other.rifle = true;
    other.feed.SetManualReload(true);
    for (int i = 0; i < 4; ++i) other.Move(1, 0);
    other.rifle = false;
    for (int i = 0; i < 4; ++i) other.Move(1, 0);
    other.controls.input.right.secondary = true;
    other.Move(1, 0);
    Check(other.presses == 1, "a handgun keeps the game's button");
}

void AMagazineInTheHandSurvivesTheBody() {
    for (const std::string_view mode : {"snap turn", "smooth turn", "crouch", "drop with B"}) {
        Attempt a;
        a.rifle = true;
        a.feed.SetManualReload(true);
        if (mode == "smooth turn") a.feed.SetTurn(0, 120);
        a.Take();
        for (int i = 1; i <= 4; ++i) a.Move(i * .1f, 1);
        Check(a.feed.magazines().fresh.has_value(), "a magazine in the hand");
        if (mode == "crouch") a.controls.input.right.stick_y = -1;
        else if (mode == "drop with B") a.controls.input.right.secondary = true;
        else a.controls.input.right.stick_x = 1;
        for (int i = 0; i < 5; ++i) {
            a.crouched = mode == "crouch";
            a.Move(.4f, 1);
            if (!a.feed.magazines().fresh) std::fprintf(stderr, "%s: the magazine left the hand\n", mode.data());
            Check(a.feed.magazines().fresh.has_value(), "it stays in the closed hand");
        }
        a.controls.input.right.stick_x = a.controls.input.right.stick_y = 0;
        a.controls.input.right.secondary = false;
        a.crouched = false;
        for (int i = 5; i <= 14; ++i) a.Move(i / 14.f, 1);
        for (int i = 0; i < 24; ++i) a.Move(1, 0);
        if (a.presses != 1) std::fprintf(stderr, "%s: %d reloads, %s\n", mode.data(), a.presses, a.feed.reload_refusal());
        Check(a.presses == 1, "and still reloads the gun");
    }
}

enum Hands { Left = 1, Right = 2, Both = 3 };

struct Lossy : Attempt {
    int interval;
    explicit Lossy(int step) : interval(step) {
        rifle = as_arms = native_aim = true;
        sight = false;
        controls.input.left.trigger = 0;  // the gun hangs in the hand, not aimed
        feed.SetManualReload(true);
        for (int i = 0; i < 20; ++i) Move(0, 0, interval);
        for (int i = 0; i < 6; ++i) Move(0, 1, interval);
    }
    void Track(int hands, bool tracked) {
        if (hands & Left) controls.pose.left.grip.tracked = tracked;
        if (hands & Right) controls.pose.right.grip.tracked = tracked;
    }
    void Glide(float from, float to, float squeeze = 1) {
        const int steps = 400 / interval;
        for (int i = 1; i <= steps; ++i) Move(from + (to - from) * i / steps, squeeze, interval);
    }
    // One frame at least. The hand is somewhere else when the cameras see it again.
    void Away(int hands, int ms, float at, float squeeze = 1) {
        Track(hands, false);
        for (int gone = 0; gone == 0 || gone + interval <= ms; gone += interval) {
            Move(at, squeeze, interval);
            Check(!buttons && !presses && !shots, "nothing reaches the game while a hand is away");
            Check(!(hands & Left) || !feed.magazines().pickup, "no magazine is drawn in a hand that is away");
        }
        Track(hands, true);
    }
    void Open(float at) { for (int gone = 0; gone < 900; gone += interval) Move(at, 0, interval); }
};

// The hip is at the edge of what the headset's cameras see, so a hand with a magazine often goes missing on its way.
void AShortLossOnlyPausesTheMagazine() {
    int failures = 0;
    for (const int interval : {14, 11, 8}) for (const int ms : {0, 100, 300, 500, 700}) for (const int hands : {Left, Right, Both})
        for (const bool twice : {false, true}) for (const float at : {.05f, .4f, 1.f}) {
            Lossy a(interval);
            a.Glide(0, .3f);
            a.Away(hands, ms, at);
            if (twice) {
                for (int i = 0; i < 3; ++i) a.Move(at, 1, interval);
                a.Away(hands == Both ? Left : hands ^ Both, ms, at);
            }
            for (int back = 0; back < 120; back += interval) a.Move(at, 1, interval);
            const bool kept = ms <= 500, held = a.feed.magazines().fresh.has_value();
            const std::string why = a.feed.reload_refusal();
            a.Glide(at, 1);
            const int early = a.presses;
            a.Open(1);
            if (early || held != kept || a.presses != int(kept) || a.shots || (!kept && why != "tracking_lost")) {
                std::fprintf(stderr, "%d ms frames, hands %d away %d ms%s, back at %.2f: held %d, %d reloads, %s\n", interval, hands, ms,
                             twice ? " twice" : "", at, held, a.presses, why.c_str());
                ++failures;
            }
        }
    Check(!failures, "a loss up to half a second pauses the lift, a longer one ends it");
}

void AHandThatOpenedWhileAwayDroppedTheMagazine() {
    for (const int interval : {14, 11, 8}) for (const std::string_view mode : {"back open", "opened and closed", "no binding", "open at once"}) {
        Lossy a(interval);
        a.Glide(0, 1);
        a.Away(Left, 100, 1);
        a.Track(Left, false);
        std::string why;
        if (mode == "opened and closed") {
            a.Move(1, 0, interval);
            why = a.feed.reload_refusal();
        }
        if (mode == "no binding") {
            a.controls.input.left.squeeze_inactive = true;
            a.Move(1, 0, interval);
            why = a.feed.reload_refusal();
            a.controls.input.left.squeeze_inactive = false;
        }
        a.Track(Left, true);
        if (mode == "opened and closed" || mode == "no binding") for (int i = 0; i < 20; ++i) a.Move(1, 1, interval);
        a.Move(1, 0, interval);
        if (why.empty()) why = a.feed.reload_refusal();
        a.Open(1);
        if (a.presses) std::fprintf(stderr, "%s: %d reloads\n", mode.data(), a.presses);
        Check(!a.presses, "a hand that comes back open under the gun seats nothing");
        if (why != (mode == "no binding" ? "grip_lost" : "opened_while_lost")) std::fprintf(stderr, "%s: %s\n", mode.data(), why.c_str());
        Check(why == (mode == "no binding" ? "grip_lost" : "opened_while_lost"), "and the status names it");
        a.Glide(1, 0, 0);
        for (int i = 0; i < 6; ++i) a.Move(0, 1, interval);
        a.Glide(0, 1);
        a.Open(1);
        Check(a.presses == 1, "the next one is taken as usual");
    }
}

void TheRestStillDropsAPausedMagazine() {
    for (const std::string_view mode : {"menu", "swap", "vehicle", "trigger", "recentre", "trigger early", "back far", "jump after", "gap after"}) {
        Lossy a(11);
        // Early is before the empty has left the gun, when nothing but the pause holds the trigger.
        const float from = mode == "back far" ? 1.f : mode == "trigger early" ? .05f : .4f;
        a.Glide(0, from);
        a.Track(Left, false);
        for (int i = 0; i < 4; ++i) a.Move(from, 1, 11);
        if (mode == "menu") a.feed.Hold(true);
        if (mode == "trigger" || mode == "trigger early") a.controls.input.right.trigger = 1;
        if (mode == "recentre") ++a.epoch;
        a.swapped = mode == "swap";
        if (mode == "vehicle") a.as_arms = false, a.driving = true;
        // A held trigger needs about 120 ms of aim before it fires.
        for (int i = 0; i < (a.controls.input.right.trigger ? 30 : 3); ++i) a.Move(from, 1, 11);
        Check(!a.shots, "a trigger pulled in the pause fires nothing");
        a.swapped = a.driving = false;
        a.as_arms = true;
        a.feed.Hold(false);
        a.controls.input.right.trigger = 0;
        a.Track(Left, true);
        for (int i = 0; i < 10; ++i) a.Move(.4f, 1, 11);
        if (mode == "back far") {
            a.Open(.4f);  // within the 250 ms that a hand leaving the gun has
            Check(!a.presses && std::string_view(a.feed.reload_refusal()) == "released_away_from_gun", "being at the gun before the loss does not count");
            continue;
        }
        if (mode == "jump after") a.Move(1, 1, 11);
        if (mode == "gap after") a.Move(.4f, 1, 260);
        a.Glide(mode == "jump after" ? 1.f : .4f, 1);
        a.Open(1);
        if (a.presses) std::fprintf(stderr, "%s: %d reloads\n", mode.data(), a.presses);
        Check(!a.presses, "a menu, another gun, a vehicle, a trigger, a recentre or a jump ends the lift");
    }
}

// The hand has let go at the gun and may leave the cameras' sight at once. The gun still has to come up to the aim.
void AnOpenedHandAlwaysReloads() {
    int failures = 0;
    for (const int interval : {14, 11, 8}) for (const int ms : {0, 100, 300, 500, 700}) for (const int hands : {Left, Right, Both})
        for (const int after : {0, 60, 200}) for (const bool twice : {false, true}) {
            Lossy a(interval);
            a.raise_ms = 250;
            a.Glide(0, 1);
            for (int i = 0; i < 3; ++i) a.Move(1, 1, interval);
            a.Move(1, 0, interval);
            for (int t = 0; t < after; t += interval) a.Move(1, 0, interval);
            bool due = true;
            for (int n = 0; n <= int(twice); ++n) {
                const int sent = a.presses;
                due &= sent || ms <= 500 || hands == Left;
                a.Track(hands, false);
                for (int gone = 0; gone == 0 || gone + interval <= ms; gone += interval) {
                    a.Move(.3f, 0, interval);
                    Check(!(hands & Right) || a.presses == sent, "no request while the gun's hand is away");
                }
                a.Track(hands, true);
                a.Move(.3f, 0, interval);
            }
            a.Open(.3f);
            if (a.presses != int(due) || a.native_reloads != int(due) || a.shots) {
                std::fprintf(stderr, "%d ms frames, hands %d away %d ms%s, %d ms after opening: %d requests, %d taken, %s\n", interval, hands,
                             ms, twice ? " twice" : "", after, a.presses, a.native_reloads, a.feed.reload_refusal());
                ++failures;
            }
        }
    Check(!failures, "once the hand has opened at the gun, the reload happens");
    for (const int hands : {0, int(Left), int(Right)})
        for (const std::string_view mode : {"nothing", "binding", "hitch", "menu", "menu button", "swap", "vehicle", "trigger", "recentre"}) {
            Lossy a(11);
            a.raise_ms = 250;
            a.Glide(0, 1);
            for (int i = 0; i < 3; ++i) a.Move(1, 1, 11);
            for (int i = 0; i < 4; ++i) a.Move(1, 0, 11);
            a.Track(hands, false);
            a.Move(1, 0, 11);
            if (mode == "binding") a.controls.input.left.squeeze_inactive = a.controls.input.left.trigger_inactive = true;
            if (mode == "menu") a.feed.Hold(true);
            if (mode == "menu button") a.controls.input.left.menu = true;
            if (mode == "trigger") a.controls.input.right.trigger = 1;
            if (mode == "recentre") ++a.epoch;
            a.swapped = mode == "swap";
            if (mode == "vehicle") a.as_arms = false, a.driving = true;
            for (int i = 0; i < 3; ++i) a.Move(1, 0, mode == "hitch" && i == 1 ? 150 : 11);
            a.controls.input.left.squeeze_inactive = a.controls.input.left.trigger_inactive = a.controls.input.left.menu = false;
            a.controls.input.right.trigger = 0;
            a.swapped = a.driving = false;
            a.as_arms = true;
            a.feed.Hold(false);
            a.Track(hands, true);
            a.Open(1);
            const bool due = mode == "nothing" || mode == "binding" || mode == "hitch";
            if (a.presses != int(due)) std::fprintf(stderr, "%s with hands %d away: %d reloads, %s\n", mode.data(), hands, a.presses,
                                                    a.feed.reload_refusal());
            Check(a.presses == int(due) && !a.shots, "only a menu, another gun, a vehicle, a recentre or the trigger takes it back");
        }
}

// For a few replies after a loss the game does not offer the magazine yet. A quick player opens the hand meanwhile.
void AnOpeningBeforeTheOfferIsBackCounts() {
    for (const int interval : {14, 11, 8}) for (const int hands : {Left, Right, Both}) for (const int closed : {1, 2, 4})
        for (const int late : {2, 6, 1000}) for (const bool aimed : {false, true}) {
            Lossy a(interval);
            if (aimed) a.controls.input.left.trigger = 1;
            a.Glide(0, 1);
            a.Away(hands, 100, 1);
            a.unoffered = late;  // in replies of 16 ms, so the last one never comes in time
            for (int i = 0; i < closed; ++i) a.Move(1, 1, interval);
            Check(!a.presses, "a closed hand asks for nothing");
            a.Move(1, 0, interval);
            for (int t = 0; t < 1200; t += interval) a.Move(1, 0, interval);
            const bool due = late < 1000;
            if (a.presses != int(due)) std::fprintf(stderr, "%d ms frames, hands %d, open after %d frames, offer after %d replies: %d reloads, %s\n",
                                                    interval, hands, closed, late, a.presses, a.feed.reload_refusal());
            Check(a.presses == int(due), "the opening counts when the offer comes back in time, and only then");
        }
}

// The clock of the game ticks every 16 ms, so at 90 Hz every third sample repeats one and is answered as stale.
void NothingFlickers() {
    for (const int interval : {14, 11, 8}) for (const std::string_view mode : {"waiting", "left hand away", "firing", "turning", "in the hand"}) {
        Lossy a(interval);
        a.Open(1);
        if (mode == "in the hand") {
            a.Glide(1, 0, 0);
            for (int i = 0; i < 6; ++i) a.Move(0, 1, interval);
        }
        if (mode == "left hand away") a.Track(Left, false);
        if (mode == "firing") a.controls.input.right.trigger = 1, a.magazine.clear();
        if (mode == "turning") a.feed.SetTurn(0, 120), a.controls.input.right.stick_x = 1;
        int blank = 0;
        for (int i = 0; i < 60; ++i) {
            a.Move(mode == "in the hand" ? i * .005f : 1, mode == "in the hand" ? 1.f : 0.f, interval);
            const auto& drawn = a.feed.drawn_magazines();
            blank += !drawn.fresh || (drawn.pickup > 1) != (mode == "in the hand");
        }
        if (blank) std::fprintf(stderr, "%s at %d ms: %d of 60 frames without the magazine\n", mode.data(), interval, blank);
        Check(!blank, "a magazine in sight is drawn in every frame");
    }
}

// A gun without a magazine of its own keeps the drawn pair and the game's reload. One reload lets one empty fall, whether the
// button or the lift did it, and however often.
struct Falls : Attempt {
    int fallen = 0;
    bool falling = false;
    Falls() {
        rifle = true;
        controls.input.left.trigger = 0;
        feed.SetManualReload(true);
        Go(0, 0, 10);
    }
    void Frame(float at, float squeeze) {
        Move(at, squeeze);
        const bool now_falling = feed.drawn_magazines().empty.has_value();
        fallen += now_falling && !std::exchange(falling, now_falling);
        falling = now_falling;
    }
    void Go(float at, float squeeze, int frames) { while (frames--) Frame(at, squeeze); }
    void Button() {
        controls.input.right.secondary = true;
        Go(0, 0, 3);
        controls.input.right.secondary = false;
        Go(0, 0, 3);
    }
    void Lift(float to) {
        Go(0, 0, 12);
        Go(0, 1, 4);
        for (int i = 1; i <= 14; ++i) Frame(to * i / 14, 1);
        Go(to, 0, 14);
    }
};

void OneDrawnEmptyForOneReload() {
    for (const std::string_view way : {"B", "B at once", "B twice", "lift", "two lifts", "B and two lifts"}) {
        Falls a;
        if (way.starts_with("B")) a.Button();
        if (way != "B at once") a.Go(0, 0, 40);
        if (way == "B twice") a.Button();
        a.Go(0, 0, way == "B twice" ? 40 : 0);
        if (way.ends_with("two lifts")) a.Lift(.4f);
        Check(!a.presses, "nothing has gone into the gun yet");
        if (way.starts_with("B")) {
            a.controls.input.right.trigger = 1;
            a.Go(0, 0, 5);
            a.controls.input.right.trigger = 0;
            a.Go(0, 0, 2);
            Check(!a.shots, "with its magazine out the gun does not fire");
        }
        a.Lift(1);
        if (a.fallen != 1 || a.presses != 1) std::fprintf(stderr, "%s: %d empties, %d reloads\n", way.data(), a.fallen, a.presses);
        Check(a.fallen == 1 && a.presses == 1, "one reload lets one empty fall");
        a.Go(1, 0, 30);
        a.controls.input.right.trigger = 1;
        a.Go(1, 0, 5);
        Check(a.shots > 0, "and the gun fires again");
        a.controls.input.right.trigger = 0;
        a.Go(0, 0, 30);
        a.Lift(1);
        Check(a.fallen == 2 && a.presses == 2, "the next reload has one of its own");
    }
    for (const bool manual : {false, true}) {
        Falls own;  // the game's own reload of this gun lets the gun's own magazine fall
        own.extra = R"(, "own_empty": true)";
        own.feed.SetManualReload(manual);
        if (manual) own.Button();
        own.Lift(1);
        own.Go(1, 0, 30);
        Check(own.presses == 1 && !own.fallen, "no drawn empty falls beside the one of the game");
    }
    for (const bool lifted : {true, false}) {  // a gun with a drawn magazine, and B pressed again and again after the seat
        Falls many;
        if (lifted) many.Lift(1);
        else many.Button();
        const int presses = many.presses, fallen = many.fallen;
        for (int i = 0; i < 4; ++i) many.Button();
        Check(many.fallen == fallen && many.presses == presses, "no other empty falls within a second");
        many.controls.input.right.trigger = 1;
        many.Go(1, 0, 5);
        Check((many.shots > 0) == lifted, "and the gun that was loaded still fires");
    }
    Falls mode;  // the drawn magazine is out, and the other fire mode of the gun is the game's own business
    mode.Button();
    mode.launcher = true;
    mode.Go(0, 0, 3);
    mode.controls.input.right.trigger = 1;
    mode.Go(0, 0, 5);
    Check(mode.shots > 0, "a fire mode that the game reloads fires with the drawn magazine out");
    Falls other;
    other.Button();
    other.swapped = true;
    other.Go(0, 0, 1);
    other.swapped = false;
    other.controls.input.right.trigger = 1;
    other.Go(0, 0, 5);
    Check(other.shots > 0, "another gun has its magazine in");
}

}  // namespace

int main() {
    OneDrawnEmptyForOneReload();
    TheReloadWaitsUntilTheGunIsRaised();
    TheRisingAimLeavesTheMagazineInTheHand();
    BNeverReloadsAHandFedGun();
    AMagazineInTheHandSurvivesTheBody();
    AShortLossOnlyPausesTheMagazine();
    AHandThatOpenedWhileAwayDroppedTheMagazine();
    TheRestStillDropsAPausedMagazine();
    AnOpenedHandAlwaysReloads();
    AnOpeningBeforeTheOfferIsBackCounts();
    NothingFlickers();
}
