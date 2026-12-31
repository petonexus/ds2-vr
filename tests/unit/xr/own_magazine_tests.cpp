// The hands on a gun whose own magazine falls, goes into the hand and into the gun. The state machine of the game's side is the
// real one, behind the replies that it would give.
#include "reload_attempt.h"
#include "../magazine_models.h"

#include "core/hand_magazine.h"

#include <algorithm>

namespace {

using enum core::MagazinePlace;

struct Reloader : Attempt {
    core::HandMagazine magazine;
    unsigned loaded = 0, reserve = 90;
    bool parts = false, answers = true, whole = true;
    int fallen = 0, racked = 0, slid = 0, clicked = 0, doubled = 0, interval;
    bool other_mode = false;  // the second fire mode is in use, and it has no magazine that the mod can read
    std::size_t heard = 0;
    bool drum = false;    // a revolver, whose magazines the mod draws
    int emptied = 0;      // frames with a drawn empty one in the air
    float felt = 0;  // the strongest tick of the left hand

    explicit Reloader(unsigned rounds, int step = 20, bool short_gun = false, std::uint16_t model = 12) : loaded(rounds), interval(step) {
        firearm = Attempt::magazine = std::to_string(model);
        reloading_model = model;
        pistol = short_gun;
        rifle = as_arms = true;
        controls.input.left.trigger = 0;
        feed.SetManualReload(true);
        magazine.Step({7, 4, loaded, false, true, false, false, true, true});
        Go(0, 0, 400);
    }
    // One frame of the headset, then one of the game.
    void Frame(float at, float squeeze, std::optional<core::Vec3> hand = {}) {
        if (hand) {
            controls.pose.left.grip.pose.position = *hand;
            Send(squeeze, interval);
        } else Move(at, squeeze, interval);
        const auto ticks = feed.TakeTicks();
        doubled += ticks.right.again_ms != 0;
        felt = std::max(felt, ticks.left.amplitude);
        for (; heard < wishes.size(); ++heard) {
            const auto& wish = wishes[heard];
            using enum core::MagazineWish;
            magazine.Ask(wish == "drop" ? Drop : wish == "take" ? Take : wish == "back" ? Back : wish == "seat" ? Seat : wish == "pull" ? Pull : wish == "click" ? Click : Bolt);
        }
        const auto step = magazine.Step({7, 4, loaded, !loaded, loaded || reserve, parts, parts, true, true, !pistol, false, drum});
        using enum core::MagazineStep;
        if (step == Loosen) parts = true;
        if (step == core::MagazineStep::Drop) ++fallen;
        if (step == core::MagazineStep::Click) ++clicked;
        if (step == Slide) ++slid;
        if (step == Rack) ++racked;
        if (step == core::MagazineStep::Seat) {
            const auto moved = std::min(30 - loaded, reserve);
            loaded += moved;
            reserve -= moved;
            parts = false;
        }
        if (step == Restore) parts = false;
        constexpr const char* kNames[]{"in", "out", "out", "hand", "bolt"};
        extra = std::string(R"(, "own_magazine": ")") + kNames[static_cast<int>(magazine.place())] + R"(", "spare": )" +
                (loaded || reserve ? "true" : "false");
        if (drum) extra += R"(, "drawn": true)";
        if (magazine_models::Rear(reloading_model)) extra += R"(, "rear_magazine": true)";
        if (magazine_models::Scoped(reloading_model) && (!loaded || magazine.place() != In)) extra += R"(, "scope_empty": true)";
        if (other_mode) extra = R"(, "launcher": true)";
        Check(!presses && !buttons, "the game's own reload button is never pressed");
        emptied += feed.drawn_magazines().empty.has_value();
        Check(drum || !feed.drawn_magazines().empty, "no drawn magazine falls beside the gun's own");
        if (magazine.place() != In && !other_mode) Check(!shots, "a gun without its magazine or with its bolt open never fires");
    }
    void Go(float at, float squeeze, int ms) { for (int t = 0; t < ms; t += interval) Frame(at, squeeze); }
    void Glide(float from, float to, float squeeze = 1, int ms = 300) {
        const int frames = ms / interval;
        for (int i = 1; i <= frames; ++i) Frame(from + (to - from) * float(i) / float(frames), squeeze);
    }
    void Seat() {
        Go(0, 0, 200);
        Go(0, 1, 100);
        Glide(0, 1);
        Go(1, 0, 200);
    }
    void Insert(bool old_position = false) {
        Go(0, 0, 200);
        Go(0, 1, 100);
        const auto hand = controls.pose.left.grip.pose.position;
        const auto gun = controls.pose.right.grip.pose;
        auto stop = core::MagazineMotion::Contact{{}, true}.DrawGrip(!pistol, gun).position;
        if (magazine_models::Rear(reloading_model) && !old_position) stop = stop + core::Rotate(gun.orientation, {0, .24f, 0});
        const auto below = stop + core::Vec3{0, 0, .14f};
        for (int i = 1; i <= 20; ++i) Frame(0, 1, hand + (below - hand) * (i / 20.f));
        felt = 0;
        for (int i = 1; i <= 7; ++i) Frame(0, i < 7 ? 1.f : 0.f, below + (stop - below) * (i / 7.f));
        Go(0, 0, 250);
    }
    // The barrel points down in this room, so the bolt goes up.
    void PullBolt() {
        auto& hand = controls.pose.left.grip.pose.position;
        const auto at = [&](float up, float squeeze) {
            hand = {.05f, 1.42f + up, -.42f};
            const auto pose = hand;
            Send(squeeze, interval);
            hand = pose;
            Tick();
        };
        for (int t = 0; t < 120; t += interval) at(0, 0);
        for (int t = 0; t < 100; t += interval) at(0, 1);
        for (int t = 0; t < 200; t += interval) at(.13f * float(t + interval) / 200, 1);
        for (int t = 0; t < 100; t += interval) at(.13f, 1);
        Check(slid == 1 && !racked, "the gun's own slide goes back with the closed hand");
        for (int t = 0; t < 100; t += interval) at(.13f, 0);
    }
    void Tick() {
        using enum core::MagazineWish;
        for (; heard < wishes.size(); ++heard) magazine.Ask(wishes[heard] == "bolt" ? Bolt : wishes[heard] == "pull" ? Pull : Back);
        const auto step = magazine.Step({7, 4, loaded, !loaded, true, parts, parts, true, true});
        slid += step == core::MagazineStep::Slide;
        racked += step == core::MagazineStep::Rack;
        constexpr const char* kNames[]{"in", "out", "out", "hand", "bolt"};
        extra = std::string(R"(, "own_magazine": ")") + kNames[static_cast<int>(magazine.place())] + R"(", "spare": true)";
    }
    void Trigger(bool down) { controls.input.right.trigger = down; }
    void B(bool down) { controls.input.right.secondary = down; }
    void PressB(int after = 100) {
        B(true);
        Go(1, 0, 80);
        B(false);
        Go(1, 0, after);
    }
};

void PhysicalReload() {
    {
        Reloader a(0, 14, false, 28);
        a.feed.SetManualReload(true, true);
        a.Insert(true);
        Check(!a.loaded && a.reserve == 90 && std::ranges::count(a.wishes, "seat") == 0,
              "the forward rifle guide cannot load a shotgun through the wrong side of its grip");
        a.Insert();
        Check(a.loaded == 30 && a.reserve == 60 && a.magazine.place() == Bolt, "the rear socket accepts the same spare");
    }
    for (const bool pistol : {false, true}) {
        Reloader a(0, 20, pistol);
        a.feed.SetManualReload(true, true);
        a.Seat();  // the old, forgiving release near the gun
        Check(a.magazine.place() == Out && !a.loaded && a.reserve == 90 &&
              std::ranges::count(a.wishes, "seat") == 0, "no transfer and no seat command beside the well");
        a.Insert();
        Check(a.magazine.place() == (pistol ? In : Bolt) && a.loaded == 30 && a.reserve == 60 && a.felt >= .60f &&
              std::ranges::count(a.wishes, "seat") == 1, "release at the stop clicks and transfers exactly one magazine");
        if (!pistol) {
            a.PullBolt();
            Check(a.racked == 1 && a.magazine.place() == In, "physical seating still requires the bolt on the rifle");
        }
    }
}

// These replies exercise the controller and reload state machines with model IDs, not real weapon assets.
void ModelReload(std::uint16_t model, bool button, bool physical) {
    const bool pistol = magazine_models::Pistol(model);
    Reloader a(button ? 4 : 1, 14, pistol, model);
    a.feed.SetManualReload(true, physical);
    a.reserve = 7;  // a partial refill, even if a magazine already had rounds
    const auto fire = [&] {
        a.Trigger(true);
        a.Go(0, 0, 100);
        a.Trigger(false);
        Check(a.shots > 0 && a.loaded, "a trigger reaches the game with a round to shoot");
        --a.loaded;  // simulate one shot regardless of how many input packets carried the trigger
        a.shots = 0;
        a.Go(0, 0, 180);
    };
    fire();
    if (button) {
        Check(!a.fallen && a.magazine.place() == In && a.loaded == 3 && a.reserve == 7, "a partial magazine waits for B");
        a.PressB();
    }
    Check(a.fallen == 1 && a.magazine.place() == Out, "one loose magazine after B or running dry");
    if (magazine_models::Scoped(model)) Check(a.feed.gun_lowered(), "the scope clears the view of the belt and magazine");
    a.Trigger(true);
    a.Go(0, 0, 100);
    a.Trigger(false);
    if (physical) a.Insert();
    else a.Seat();
    Check(a.magazine.place() == (pistol ? In : Bolt) && a.loaded == (button ? 10u : 7u) && !a.reserve &&
          std::ranges::count(a.wishes, "seat") == 1 && !a.shots, "one transfer with the remaining reserve and no stray shot");
    if (!pistol) a.PullBolt();
    a.Go(1, 0, 100);
    if (magazine_models::Scoped(model)) Check(!a.feed.gun_lowered(), "the full scoped rifle can be raised again");
    fire();
    Check(a.loaded == (button ? 9u : 6u) && a.magazine.place() == In && a.racked == !pistol && a.fallen == 1 && !a.magazine.failed(),
          "the next pull fires with the right bolt rule");
}

void AWholeReload() {
    for (const int interval : {8, 11, 14, 33}) {
        Reloader a(0, interval);
        Check(a.fallen == 1 && a.magazine.place() == Out, "dry, the empty one has fallen with no hand doing anything");
        Check(a.feed.drawn_magazines().fresh.has_value(), "and the hip shows the next one");
        a.Trigger(true);
        a.Go(0, 0, 200);
        a.Trigger(false);
        Check(!a.shots, "the trigger does nothing");
        a.Seat();
        Check(a.magazine.place() == Bolt && a.loaded == 30 && a.reserve == 60 && a.fallen == 1, "seated and loaded by the game, once");
        a.Trigger(true);
        a.Go(1, 0, 200);
        Check(!a.shots && !a.racked, "the gun still waits for its bolt");
        a.PullBolt();
        Check(a.racked == 1 && a.slid == 1 && a.magazine.place() == In, "the hand pulls it, and the gun's own slide moves once");
        a.Go(1, 0, 200);
        Check(!a.shots, "a trigger held since before does not fire");
        a.Trigger(false);
        a.Go(1, 0, 60);
        a.Trigger(true);
        a.Go(1, 0, 60);
        Check(a.shots > 0, "a fresh pull does");
    }
}

// "The magazine by hand as with the rifle, without the bolt": it fires as soon as the magazine is in.
void APistolIsReadyAtOnce() {
    for (const int interval : {8, 14, 33}) {
        Reloader a(0, interval, true);
        Check(a.fallen == 1 && a.magazine.place() == Out, "its empty magazine falls as the rifle's does");
        const auto& hip = a.feed.drawn_magazines();
        Check(hip.fresh && !hip.long_gun, "and a small one waits at the hip");
        a.Go(0, 0, 200);
        a.Go(0, 1, 100);
        a.Glide(0, .6f);
        Check(a.magazine.place() == Hand && a.carries, "it is in the hand, and the fingers are told");
        a.Glide(.6f, 1);
        const auto before = a.doubled;
        a.felt = 0;
        a.Go(1, 0, 200);
        Check(a.magazine.place() == In && a.loaded == 30 && a.reserve == 60 && !a.racked && !a.slid && a.doubled == before,
              "seated, it is loaded, and nothing is left to pull");
        Check(a.felt == .68f, "the left hand feels it go home");
        Check(!a.carries, "the fingers are free again");
        a.Trigger(true);
        a.Go(1, 0, 100);
        Check(a.shots > 0, "the next pull fires");
        a.Trigger(false);
        a.Go(1, 0, 1200);
        a.shots = 0;
        a.PressB();
        Check(a.fallen == 2, "B lets the magazine of a pistol fall too");
    }
}

// Session of 22 December 2026. At 08:12 one frame of 101 ms sent the magazine back to the hip out of a closed hand that had not
// moved. At 26:12 and 26:35 he let it go 30 and 32 cm ahead of the right hand, where the gun has its own, and it went back too.
void AsHeDidIt() {
    for (const int hitch : {101, 200}) {
        Reloader a(0, 33);
        a.Go(0, 0, 200);
        a.Go(0, 1, 100);
        a.Glide(0, .6f);
        a.Send(1, hitch);
        a.Glide(.6f, 1);
        Check(a.magazine.place() == Hand && std::ranges::count(a.wishes, "take") == 1 && !std::ranges::count(a.wishes, "back"),
              "a slow frame leaves the magazine in the closed hand");
        a.Go(1, 0, 200);
        Check(a.magazine.place() == Bolt, "and it still goes in");
    }
    for (const core::Vec3 off : {core::Vec3{-.087f, -.297f, .071f}, core::Vec3{-.029f, -.315f, -.022f}}) {
        Reloader a(0, 33);
        a.Go(0, 0, 200);
        a.Go(0, 1, 100);
        auto& hand = a.controls.pose.left.grip.pose.position;
        const auto from = hand, to = a.controls.pose.right.grip.pose.position + off;
        const auto at = [&](float t, float squeeze) {
            hand = from + (to - from) * t;
            a.Send(squeeze, 33);
        };
        for (int i = 1; i <= 12; ++i) at(float(i) / 12, 1);
        for (int i = 0; i != 10; ++i) at(1, 1);
        for (int i = 0; i != 4; ++i) at(1, 0);
        Check(std::ranges::count(a.wishes, "seat") == 1, "let go where the gun has its magazine, it goes in");
    }
}

// "I practically have to push the magazine inside the gun." The magazine stands out of the gun below, and so does the hand on it.
// Places in the gun's own axes: to the right, ahead and below the right hand.
void LetGoNearTheGun() {
    const auto tried = [](bool pistol, core::Vec3 place, bool passes, std::uint16_t model = 12) {
        Reloader a(0, 20, pistol, model);
        a.Go(0, 0, 200);
        a.Go(0, 1, 100);
        auto& hand = a.controls.pose.left.grip.pose.position;
        const auto& gun = a.controls.pose.right.grip.pose;
        const auto from = hand, to = gun.position + core::Rotate(gun.orientation, {place.x, -place.y, place.z});
        const auto walk = [&](core::Vec3 begin, core::Vec3 end, int frames, float squeeze) {
            for (int i = 1; i <= frames; ++i) {
                hand = begin + (end - begin) * (float(i) / float(frames));
                a.Send(squeeze, 20);
            }
        };
        walk(from, to, 20, 1);
        if (passes) {
            walk(to, from, 20, 1);
            walk(from, from, 10, 1);  // fingers that open as the hand leaves the gun still count, for a quarter of a second
        }
        walk(hand, hand, 8, 0);
        return std::ranges::count(a.wishes, "seat");
    };
    Check(tried(false, {0, .32f, .12f}, false, 28) == 1 && tried(false, {0, -.14f, .12f}, false, 28) == 1,
          "assisted insertion still accepts the familiar release as well as a shotgun's actual well");
    for (const bool pistol : {false, true}) {
        const float ahead = pistol ? 0.f : .12f;
        for (const core::Vec3 place : {core::Vec3{0, ahead, .36f}, core::Vec3{-.10f, ahead, .33f}, core::Vec3{-.23f, ahead, .12f}}) {
            const auto seats = tried(pistol, place, false);
            if (seats != 1) std::fprintf(stderr, "pistol %d, right %.2f, ahead %.2f, below %.2f: %d\n", pistol, place.x, place.y, place.z, int(seats));
            Check(seats == 1, "let go some centimetres short of the gun, it goes in");
            Check(!tried(pistol, place, true), "a closed hand that only passes the gun loads nothing");
        }
        for (const core::Vec3 place : {core::Vec3{0, ahead, .46f}, core::Vec3{-.34f, ahead, .12f}})
            Check(!tried(pistol, place, false), "let go well away from the gun, it goes back to the hip");
    }
}

// The pistol of his session is a revolver: the game has no magazine to show, so the mod draws the one in the hand and the empty one.
void ARevolverUsesADrawnOne() {
    Reloader a(6, 14, true);
    a.drum = true;
    a.Go(0, 0, 400);
    Check(!a.emptied && a.magazine.place() == In, "loaded, it is left alone");
    a.loaded = 0;
    a.Go(0, 0, 300);
    Check(a.magazine.place() == Out && a.emptied > 5 && a.feed.drawn_magazines().fresh, "empty, one falls and the next waits at the hip");
    a.Go(0, 1, 100);
    a.Glide(0, .6f);
    const auto& held = a.feed.drawn_magazines();
    Check(a.magazine.place() == Hand && held.fresh && held.pickup && !held.long_gun, "it stays drawn in the hand");
    a.Glide(.6f, 1);
    a.Go(1, 0, 200);
    Check(a.magazine.place() == In && a.loaded == 30 && !a.racked, "and loads the gun");
    a.Trigger(true);
    a.Go(1, 0, 100);
    Check(a.shots > 0, "ready to fire");
}

void AFingerOnTheTrigger() {
    // He pulls it on the empty gun and goes on with the reload. It fires nothing, so it takes nothing out of the hand either.
    for (const int interval : {8, 14, 33}) {
        for (const bool from_the_hip : {true, false}) {
            Reloader a(0, interval);
            if (from_the_hip) a.Trigger(true);
            a.Go(0, 0, 100);
            a.Go(0, 1, 200);
            a.Glide(0, .4f);
            a.Trigger(true);
            a.Go(.4f, 1, 200);
            Check(a.magazine.place() == Hand, "a pull of the trigger leaves the magazine in the closed hand");
            a.controls.pose.left.grip.tracked = false;
            a.Go(.4f, 1, 200);
            a.controls.pose.left.grip.tracked = true;
            a.Glide(.4f, 1);
            a.Go(1, 0, 200);
            Check(a.magazine.place() == Bolt && a.loaded == 30 && a.fallen == 1, "and it goes into the gun with the finger still there");
            a.PullBolt();
            a.Go(1, 0, 200);
            Check(a.racked == 1 && !a.shots, "a trigger held through the whole reload does not fire");
            a.Trigger(false);
            a.Go(1, 0, 60);
            a.Trigger(true);
            a.Go(1, 0, 60);
            Check(a.shots > 0, "and a fresh pull does");
        }
    }
}

void OnlyTheHandShowsIt() {
    Reloader a(0);
    a.Go(0, 1, 60);
    Check(a.magazine.place() == Hand && !a.feed.drawn_magazines().fresh, "once the game's own is in the hand, no drawn one is there too");
    a.Glide(0, .4f);
    a.Go(.4f, 0, 200);
    Check(a.magazine.place() == Out && a.feed.drawn_magazines().fresh.has_value(), "opened on the way it is back at the hip");
    a.Seat();
    Check(a.magazine.place() == Bolt && a.fallen == 1, "and the next try seats it, with no other empty");
}

void ButtonThenLift() {
    for (const int wait : {0, 40, 300, 2000}) {
        Reloader a(12);
        Check(!a.fallen, "a gun with rounds keeps its magazine");
        a.B(true);
        a.Go(0, 0, 40);
        a.B(false);
        a.Go(0, 0, wait);
        a.Trigger(true);
        a.Go(0, 0, 100);
        a.Trigger(false);
        Check(!a.shots, "with rounds left in the gun, its magazine out means no shot");
        a.Seat();
        Check(a.fallen == 1 && a.loaded == 30 && a.magazine.place() == Bolt, "B and the lift let one magazine fall");
    }
    Reloader held(1);  // B down when the last round leaves
    held.B(true);
    held.loaded = 0;
    held.Go(0, 0, 500);
    held.B(false);
    held.Go(0, 0, 200);
    Check(held.fallen == 1, "the last round and B let one magazine fall");
}

void ALiftWithoutTheButton() {
    Reloader a(12);
    a.Go(0, 1, 200);
    Check(!a.fallen && a.feed.drawn_magazines().fresh.has_value(), "a grip at the hip alone changes nothing in the gun");
    a.Glide(0, .3f);
    a.Go(.3f, 1, 60);
    Check(a.fallen == 1 && a.magazine.place() == Hand, "the lift lets the old one fall");
    a.Glide(.3f, 1);
    a.Go(1, 0, 200);
    Check(a.magazine.place() == Bolt && a.loaded == 30, "and loads the gun");
}

void BoltByButton() {
    Reloader a(0);
    a.Seat();
    a.B(true);
    a.Go(1, 0, 60);
    a.B(false);
    a.Go(1, 0, 60);
    Check(a.magazine.place() == In && a.racked == 1 && a.fallen == 1, "B lets the bolt go, and no magazine with it");
}

void ManyPressesOfB() {
    for (const int interval : {8, 14, 33}) {
        Reloader a(0, interval);
        a.Seat();
        for (int i = 0; i < 4; ++i) a.PressB();  // the first lets the bolt go
        Check(a.magazine.place() == In && a.racked == 1 && a.fallen == 1 && a.loaded == 30,
              "the presses that follow leave the fresh magazine in the gun");
        a.B(true);
        a.Go(1, 0, 1500);
        a.B(false);
        a.Go(1, 0, 100);
        Check(a.fallen == 1, "one of them held for long does too");
        a.PressB();
        Check(a.fallen == 2 && a.magazine.place() == Out, "a press of its own, later, drops it as before");
        a.PressB();
        a.PressB();
        Check(a.fallen == 2, "and only once");

        Reloader pulled(0, interval);
        pulled.Go(0, 0, 200);
        pulled.Go(0, 1, 100);
        pulled.Glide(0, 1);
        pulled.Go(1, 0, 40);
        pulled.PullBolt();
        pulled.PressB(0);
        Check(pulled.racked == 1 && pulled.fallen == 1, "nor does B drop what the hand has just seated and racked");

        Reloader full(12, interval);
        full.PressB();
        Check(full.fallen == 1, "the first press of all needs no waiting");
    }
}

void TheBoltAnswersTheTrigger() {
    for (const int interval : {8, 14, 33}) {
        Reloader a(0, interval);
        a.Seat();
        Check(!a.clicked && !a.doubled, "nothing to answer yet");
        for (int i = 1; i <= 3; ++i) {
            a.Trigger(true);
            a.Go(1, 0, 150);
            a.Trigger(false);
            a.Go(1, 0, 150);
            Check(a.clicked == i && a.doubled == i, "each pull on the open bolt clicks once, with two taps in the right hand");
        }
        Check(a.magazine.place() == Bolt && a.racked == 0, "and it leaves the bolt as it is");
        a.PullBolt();
        a.Go(1, 0, 100);
        a.Trigger(true);
        a.Go(1, 0, 150);
        Check(a.clicked == 3 && a.shots > 0, "with the bolt closed it fires");
    }
    Reloader out(0);
    out.Trigger(true);
    out.Go(0, 0, 200);
    Check(out.magazine.place() == Out && !out.clicked && !out.doubled, "only the bolt answers, not a gun without its magazine");
    Reloader held(0);
    held.Go(0, 0, 200);
    held.Trigger(true);
    held.Seat();
    held.Go(1, 0, 400);
    Check(!held.clicked, "a finger that never let go has not pulled again");
}

void AnotherFireModeFires(std::uint16_t model) {
    for (const bool dry : {false, true}) {
        Reloader a(dry ? 0 : 12, 20, false, model);
        if (!dry) a.PressB();
        Check(a.magazine.place() == Out, "the magazine of the first mode is out");
        a.other_mode = true;
        a.Go(1, 0, 100);
        a.Trigger(true);
        a.Go(1, 0, 200);
        Check(a.shots > 0, "a mode whose magazine cannot be read fires");
        a.Trigger(false);
        a.Go(1, 0, 100);
        a.shots = 0;
        a.other_mode = false;
        a.Go(1, 0, 100);
        a.Trigger(true);
        a.Go(1, 0, 200);
        Check(!a.shots, "and the first mode still waits for its magazine");
    }
}

void NoneLeft() {
    Reloader a(0);
    a.reserve = 0;
    a.Go(0, 0, 200);
    Check(!a.feed.drawn_magazines().fresh, "with nothing left the hip is empty");
    a.Seat();
    Check(a.magazine.place() == Out && !a.loaded, "and gives nothing");
    a.reserve = 10;
    a.Go(0, 0, 100);
    a.Seat();
    Check(a.magazine.place() == Bolt && a.loaded == 10 && a.fallen == 1, "rounds found later load the gun");
}

void TrackingAtTheWell() {
    for (bool pistol : {false, true}) {
        Reloader a(0, 20, pistol);
        // Level grips. At the end of Move the centre of the spare is 1 cm past the seating stop.
        auto& gun = a.controls.pose.right.grip.pose;
        gun.orientation = a.controls.pose.left.grip.pose.orientation = {.70710678f, 0, 0, .70710678f};
        gun.position = pistol ? core::Vec3{.053f, 1.448f, -.428f} : core::Vec3{.066f, 1.452f, -.326f};
        a.Go(0, 0, 200);
        a.Go(0, 1, 100);
        a.Glide(0, 1);
        a.Go(1, 1, 100);
        Check(a.magazine.place() == Hand && !a.loaded && a.reserve == 90, "physical contact alone transfers no rounds");
        a.controls.pose.left.grip.tracked = false;
        gun.position.x += .015f;
        a.Go(1, 1, 120);
        a.controls.pose.left.grip.tracked = true;
        a.Go(1, 1, 180);
        Check(a.magazine.place() == Hand && !a.loaded && a.reserve == 90 && !a.shots, "recovering a closed hand does not seat or fire");
        a.Go(1, 0, 300);
        Check(a.magazine.place() == (pistol ? In : Bolt) && a.loaded == 30 && a.reserve == 60 && !a.shots &&
              std::ranges::count(a.wishes, "seat") == 1, "release after recovery seats exactly once and preserves the bolt rule");
    }
}

void Interruptions() {
    {
        Reloader a(0);
        a.Go(0, 1, 100);
        a.Glide(0, .4f);
        a.controls.pose.left.grip.tracked = false;
        a.Go(.4f, 1, 300);
        a.controls.pose.left.grip.tracked = true;
        a.Go(.4f, 1, 60);
        Check(a.magazine.place() == Hand, "a hand lost for a moment keeps the magazine");
        a.controls.pose.left.grip.tracked = false;
        a.Go(.4f, 1, 1200);
        a.controls.pose.left.grip.tracked = true;
        a.Go(.4f, 0, 300);
        Check(a.magazine.place() == Out && a.fallen == 1, "one lost for long gives it back to the hip");
        a.Seat();
        Check(a.magazine.place() == Bolt && a.fallen == 1, "from where it can be taken again");
    }
    {
        Reloader a(0);
        a.Go(0, 1, 100);
        a.Glide(0, .4f);
        a.feed.Hold(true);  // the panel
        a.Go(.4f, 1, 200);
        a.feed.Hold(false);
        a.Go(.4f, 0, 300);
        Check(a.magazine.place() == Out, "the panel puts it back");
        a.Seat();
        Check(a.magazine.place() == Bolt && a.fallen == 1, "and the reload goes on after it");
        a.feed.Hold(true);
        a.Go(1, 0, 200);
        a.feed.Hold(false);
        a.Go(1, 0, 100);
        Check(a.magazine.place() == Bolt, "the bolt still waits after a panel");
        a.PullBolt();
        Check(a.racked == 1, "and can be pulled");
    }
    {
        Reloader a(0);
        a.Go(0, 1, 100);
        a.extra.clear();
        a.magazine = {};
        a.swapped = true;  // another gun
        a.Move(.2f, 1);
        a.swapped = false;
        a.Move(.2f, 0);
        a.Trigger(false);
        a.Move(.2f, 0);
        a.Trigger(true);
        a.Move(.2f, 0);
        Check(a.shots > 0, "another gun, whole and of the game's own reload, fires at once");
    }
}

}  // namespace

int main() {
    for (const auto model : magazine_models::ids)
        for (const bool button : {false, true})
            for (const bool physical : {false, true}) ModelReload(model, button, physical);
    PhysicalReload();
    AWholeReload();
    APistolIsReadyAtOnce();
    ARevolverUsesADrawnOne();
    AsHeDidIt();
    LetGoNearTheGun();
    AFingerOnTheTrigger();
    OnlyTheHandShowsIt();
    ButtonThenLift();
    ALiftWithoutTheButton();
    BoltByButton();
    ManyPressesOfB();
    TheBoltAnswersTheTrigger();
    for (const auto model : magazine_models::dual_mode) AnotherFireModeFires(model);
    NoneLeft();
    TrackingAtTheWell();
    Interruptions();
}
