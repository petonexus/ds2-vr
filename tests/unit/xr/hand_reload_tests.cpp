// A left grip that takes a magazine at the hip and opens below the aimed firearm sends one short B.
#include "reload_attempt.h"

namespace {

void AReservedCargoHandCannotReload() {
    Attempt a;
    a.Take();
    for (int i = 1; i <= 10; ++i) a.Move(i * .1f, 1);
    Check(a.feed.magazines().fresh && !a.presses, "start a normal in-hand lift");
    a.cargo_pending = true;
    a.Move(1, 0);
    Check(!a.presses && !a.feed.magazines().pickup, "the accepted cargo reservation cancels the reload on the same tick");
    a.cargo_pending = false;
    for (int i = 0; i < 18; ++i) a.Move(1, 0);
    Check(!a.presses, "the canceled request cannot replay when the cargo reservation clears");
}

void AnOccupiedSupportHandCancelsTheLift() {
    Attempt a;
    a.Take();
    for (int i = 1; i <= 10; ++i) a.Move(i * .1f, 1);
    Check(a.feed.magazines().fresh.has_value(), "an available hand can begin the lift");
    a.hand_busy = true;
    a.Move(1, 0);
    Check(!a.presses && !a.feed.magazines().pickup,
          "a native interaction of the same hand cancels the lift before the pad sees the release");
}

void ANewHandOwnerCancelsThePendingCue() {
    Attempt a;
    a.Take();
    for (int i = 1; i <= 4; ++i) a.Move(i * .04f, 1);
    Check(a.feed.magazines().fresh && !a.feed.TakeTicks().left.ms, "prepare the lift below the ejection threshold");
    a.hand_busy = true;
    a.Move(.25f, 1);
    Check(!a.feed.TakeTicks().left.ms && !a.feed.magazines().pickup && !a.presses,
          "a hand that became occupied cannot feel or display a magazine ejection from this frame");
}

void AQueuedReloadBlocksAFreshPullUntilNativeAnswer() {
    Attempt a;
    a.rifle = true;
    a.Take();
    for (int i = 1; i <= 10; ++i) a.Move(i * .1f, 1);
    a.Move(1, 0);
    Check(a.presses == 1, "send one real reload pulse");
    for (int i = 0; i < 7; ++i) a.Move(1, 0);  // the pulse ended, but the game is still reporting ready
    a.controls.input.right.trigger = 1;
    a.Move(1, 0);
    Check(!a.shots, "the native reload request is still pending after its pad pulse ends");
    a.reloading = true;
    a.Move(1, 0);
    a.reloading = false;
    a.Move(1, 0);
    Check(!a.shots, "the held pull cannot fire after the accepted reload");
    a.controls.input.right.trigger = 0;
    a.Move(1, 0);
    a.controls.input.right.trigger = 1;
    a.Move(1, 0);
    Check(a.shots == 1 && a.presses == 1, "a deliberate pull after confirmation fires normally");
}

void NativeReloadAcknowledgment() {
    for (const std::string_view scenario : {"same gun", "wrong gun", "no request", "lost hand", "busy hand", "panel"}) {
        Attempt a;
        a.rifle = true;
        if (scenario != "no request") {
            a.Take();
            for (int i = 1; i <= 10; ++i) a.Move(i * .1f, 1);
            a.Move(1, 0);
            Check(a.presses == 1, "one native reload request before checking acceptance");
        } else for (int i = 0; i < 30; ++i) a.Move(0, 0);
        a.feed.TakeTicks();
        a.reloading_model = scenario == "wrong gun" ? 15 : 12;
        a.hand_busy = scenario == "busy hand";
        a.controls.pose.left.grip.tracked = scenario != "lost hand";
        a.feed.Hold(scenario == "panel");
        a.reloading = true;
        a.Move(1, 0);
        const auto confirmed = a.feed.TakeTicks();
        Check((confirmed.left.ms != 0) == (scenario == "same gun") && !confirmed.right.ms,
              "only a current native reload of the requested gun confirms to the support hand");
        a.Move(1, 0);
        Check(!a.feed.TakeTicks().left.ms, "native reload confirmation happens once");
    }
}

void LookingAtTheHip() {
    for (const float pitch : {.96f, 1.26f, 1.5707963f}) {
        Attempt a;
        a.Move(0, 0);
        a.look_down = pitch;
        a.Take();
        Check(a.feed.magazines().fresh.has_value(), "looking down can start a hip pickup");
        a.look_down = 0;
        a.Finish();
        Check(a.presses == 1, "looking back to the gun completes one hip reload");
    }
}

void HipReloadKeepsTheRifleWhenWalkingChanges() {
    for (const bool starts_walking : {false, true}) {
        Attempt a;
        a.rifle = true;
        a.controls.input.left.stick_x = starts_walking ? .5f : 0.f;
        a.Take();
        Check(a.feed.magazines().fresh && a.feed.magazines().long_gun,
              "the spare at the hip stays a rifle magazine while walking");
        a.controls.input.left.stick_x = starts_walking ? 0.f : .5f;
        a.Finish();
        Check(a.presses == 1, "starting or stopping a walk does not cancel a rifle magazine lift");
    }
}

bool SmoothSamples(bool rifle, int interval) {
    Attempt a;
    a.rifle = rifle;
    if (rifle) a.controls.pose.right.grip.pose.orientation = {.70710678f, 0, 0, .70710678f};
    const auto step = [&](float fraction, float pressure) {
        if (rifle) {
            a.controls.pose.left.grip.pose.position = {-.05f, 1.58f, -.52f + .14f * fraction};
            a.Send(pressure, interval);
        } else a.Move(fraction, pressure, interval);
    };
    for (int i = 0; i < 8; ++i) step(0, 0);
    step(0, 1);
    const int segments = (rifle ? 560 : 1320) / interval;
    for (int i = 1; i <= segments; ++i) step(float(i) / segments, 1);
    if (rifle) for (int i = segments-1; i >= 0; --i) step(float(i) / segments, 1);
    if (a.presses) return false;
    for (int i = 0; i < 150 / interval; ++i) step(rifle ? 0.f : 1.f, 0);
    if (a.presses == 1 && !a.buttons) return true;
    std::fprintf(stderr, "%s at %d ms gave %d requests\n", rifle ? "rack" : "lift", interval, a.presses);
    return false;
}

void Rack() {
    // The opening is on the left of a shouldered rifle, away from the support point and the magazine.
    for (const std::string_view change : {"normal", "duplicate", "pistol", "support", "touch", "half", "open", "grip", "tracking",
                                         "trigger", "gap", "stale", "changed", "switch", "move", "panel", "held", "tilt"}) {
        Attempt a;
        a.rifle = change != "pistol";
        auto& right = a.controls.pose.right.grip.pose;
        right.orientation = {.70710678f, 0, 0, .70710678f};
        const auto place = [&](float back, float grip, int dt = 20) {
            const float offset = change == "support" ? .28f : .10f;
            a.controls.pose.left.grip.pose.position = {-.05f, 1.58f, -.42f - offset + back};
            a.Send(grip, dt);
        };
        for (int i = 0; i < 6; ++i) place(0, change == "held" ? 1.f : 0.f);
        place(0, 1);
        const float stroke = change == "touch" ? .04f : .14f;
        for (int i = 1; i <= 7; ++i) place(stroke * i / 7, 1);
        if (change == "move") right.position.z += .12f;
        if (change == "tilt") right.orientation = {};
        a.controls.input.left.squeeze_inactive = change == "grip";
        a.controls.input.right.trigger = change == "trigger" ? .8f : 0.f;
        a.controls.pose.left.grip.tracked = change != "tracking";
        a.feed.Hold(change == "panel");
        place(stroke, change == "open" ? 0.f : 1.f, change == "gap" ? 120 : 20);
        a.controls.input.left.squeeze_inactive = false;
        a.controls.input.right.trigger = 0;
        a.controls.pose.left.grip.tracked = true;
        a.feed.Hold(false);
        if (change != "half") for (int i = 6; i >= 0; --i) place(stroke * i / 7, 1);
        Check(!a.presses, "neither contact, the pull nor the return reloads on its own");
        a.same_tick = change == "duplicate";
        a.stale = a.same_tick || change == "stale";
        a.held = change == "switch";
        if (change == "changed") a.rifle = false;
        place(change == "half" ? stroke : 0, 0);
        a.stale = a.held = a.same_tick = false;
        for (int i = 0; i < 12; ++i) place(0, 0);
        if (change == "normal" || change == "duplicate") {
            Check(a.presses == 1 && a.samples >= 3 && a.samples <= 6 && !a.buttons, "one short reload on release after pulling back and returning");
        } else Check(!a.presses, change.data());
    }
}

void ForeEnd() {
    int failures = 0;
    for (const std::string_view mode : {"pump", "offset", "late", "slow", "tilted", "normal support", "hand already held",
                                       "pistol", "no support", "support lost", "trigger", "left trigger lost", "stale",
                                       "lost", "panel", "swapped", "too near", "drift", "both hands", "half", "no return",
                                       "right after", "wrong way", "moving", "no magazine", "too long", "one jump",
                                       "release drift", "far release", "drop pulse", "near pulse", "reversed",
                                       "wrong id", "lost pressure", "menu", "head hold", "gun slips", "two passes"}) {
        Attempt a;
        int ticks = 0;
        float last_tick = 0;
        a.rifle = mode != "pistol";
        auto& right = a.controls.pose.right.grip.pose;
        right.orientation = {.70710678f, 0, 0, .70710678f};
        if (mode == "tilted") right.orientation = {.60876143f, 0, 0, .79335334f};
        const auto start = right.position;
        const auto forward = core::Rotate(right.orientation, {0, -1, 0});
        const auto step = [&](float back, float grip, bool support) {
            a.held = support && mode != "no support";
            right.position = start - forward * (mode == "both hands" ? back : back * .16f);
            const float distance = mode == "too near" ? .23f : .32f;
            const float x = mode == "offset" ? -.08f : mode == "drift" ? back : -.03f;
            a.controls.pose.left.grip.pose.position = start + forward * (distance - back) + core::Vec3{x, -.01f, 0};
            a.Send(grip, mode == "slow" || mode == "too long" ? 36 : 11);
            Check(!a.feed.magazines().pickup, "the fore-end never hands out a spare");
            const auto felt = a.feed.TakeTicks();
            if (felt.left.ms) {
                Check(!felt.right.ms && !a.feed.TakeTicks().left.ms, "each stroke cue is for the support hand only, once");
                if (!ticks || (ticks == 1 && mode == "pump")) Check(felt.left.amplitude > last_tick, "stronger tick on return");
                ++ticks;
                last_tick = felt.left.amplitude;
            }
        };
        for (int i = 0; i < 10; ++i) step(0, mode == "hand already held" ? 1.f : 0.f, false);
        for (int i = 0; i < 4; ++i) step(0, 1, i >= 2);
        const float travel = mode == "normal support" ? .035f : mode == "half" ? .09f : mode == "wrong way" ? -.14f : .16f;
        for (int i = 1; i <= 12; ++i) step(mode == "one jump" ? travel : travel * i / 12, 1, true);
        if (mode == "pump" && ticks != 1) ++failures;
        if (mode == "reversed") {
            for (int i = 11; i >= 3; --i) step(travel * i / 12, 1, true);
            for (int i = 4; i <= 12; ++i) step(travel * i / 12, 1, true);
        }
        if (mode == "two passes") for (int i = 0; i < 24; ++i) step(travel, 1, true);
        if (mode == "head hold") a.feed.Return(a.now);
        if (mode == "menu") a.controls.input.left.menu = true;
        if (mode == "lost pressure") a.controls.input.left.lost_pressure = .9f;
        if (mode == "gun slips") right.orientation = {};
        if (mode == "wrong id") a.magazine = "13";
        a.controls.input.left.trigger_inactive = mode == "left trigger lost";
        a.feed.Hold(mode == "panel");
        a.controls.pose.left.grip.tracked = mode != "lost";
        a.controls.input.left.stick_x = mode == "moving" ? .8f : 0;
        step(travel, 1, mode != "support lost");
        a.controls.input.left.menu = false;
        a.controls.input.left.lost_pressure = 0;
        a.magazine = "12";
        a.feed.Hold(false);
        a.controls.input.left.trigger_inactive = false;
        a.controls.pose.left.grip.tracked = true;
        a.controls.input.left.stick_x = 0;
        if (mode == "too long") for (int i = 0; i < 20; ++i) step(travel, 1, true);
        if (mode != "no return") for (int i = 11; i >= 0; --i) step(travel * i / 12, 1, true);
        if (mode == "release drift" || mode == "far release" || mode == "drop pulse") {
            for (int i = 0; i < 4; ++i) step(.017f * i, .6f, true);
            if (mode == "drop pulse") for (int i = 0; i < 22; ++i) step(.055f, .55f, true);
        }
        if (mode == "near pulse") for (int i = 0; i < 14; ++i) step(.02f, .65f, true);
        Check(!a.presses, "no reload until the supporting hand actually opens");
        a.controls.input.right.trigger = mode == "trigger" ? 1.f : 0.f;
        a.stale = mode == "stale";
        a.swapped = mode == "swapped";
        if (mode == "no magazine") a.magazine.clear();
        const float end = mode == "no return" ? travel : mode == "far release" ? .097f :
                          mode == "release drift" || mode == "drop pulse" ? .067f : 0.f;
        step(end, 0, mode == "late");
        a.swapped = a.stale = false;
        if (mode == "right after") a.controls.input.right.trigger = 1.f;
        for (int i = 0; i < 28; ++i) step(0, 0, false);
        const bool valid = mode == "pump" || mode == "late" || mode == "offset" || mode == "slow" ||
                           mode == "tilted" || mode == "right after" || mode == "release drift" ||
                           mode == "near pulse" || mode == "two passes";
        if (a.presses != int(valid) || a.shots || a.buttons || (valid && ticks != 2) ||
            ((mode == "normal support" || mode == "no support" || mode == "half" || mode == "pistol") && ticks)) {
            std::fprintf(stderr, "fore-end %s: %d reloads, %d trigger samples, %d ticks\n", mode.data(), a.presses, a.shots, ticks);
            ++failures;
        }
        if (mode == "trigger" || mode == "right after") {
            a.shots = 0;
            a.controls.input.right.trigger = 0;
            step(0, 0, false);
            a.controls.input.right.trigger = 1;
            step(0, 0, false);
            Check(a.shots == 1, "a real release and a new pull restore normal fire");
        }
    }
    Check(!failures, "only a fresh, complete, confirmed fore-end stroke can reload");
}

void Allows() {
    Attempt a;
    a.Take();
    a.Finish();
    Check(a.presses == 1 && a.samples >= 3 && a.samples <= 6 && !a.buttons, "one short B on releasing under the gun");
    Attempt duplicate;
    duplicate.Take();
    duplicate.Move(0, 1, 0);
    duplicate.Finish();
    Check(!duplicate.presses, "do not carry a gesture across repeated time");
}

void LastObservation() {
    // A menu or scene can finish between controller samples. Its return invalidates the old magazine stroke.
    Attempt interrupted;
    interrupted.Take();
    for (int i = 1; i <= 14; ++i) interrupted.Move(i / 14.f, 1);
    interrupted.feed.Return(interrupted.now + 50);
    interrupted.Move(1, 0, 60);
    for (int i = 0; i < 8; ++i) interrupted.Move(1, 0);
    Check(!interrupted.presses, "a release after returning from the menu cannot finish the old reload");
    for (bool magazine : {true, false}) {
        Attempt other;
        other.rifle = true;
        other.Take();
        for (int i = 1; i <= 14; ++i) other.Move(i / 14.f, 1);
        other.swapped = true;
        if (!magazine) other.magazine.clear();
        other.Move(1, 0);
        other.swapped = false;
        for (int i = 0; i < 8; ++i) other.Move(1, 0);
        Check(!other.presses, "a different rifle of the same model cannot finish the old reload");
    }
    // The arm lease can change on the very sample that completes the motion.
    for (int change = 0; change != 4; ++change) {
        Attempt a;
        a.Take();
        for (int i = 1; i <= 14; ++i) a.Move(i / 14.f, 1);
        if (change == 0) a.magazine = "13";
        if (change == 1) a.stale = true;
        if (change == 2) a.driving = true;
        if (change == 3) a.held = true;
        a.Move(1, 0);
        a.stale = a.driving = a.held = false;
        a.magazine = "12";
        for (int i = 0; i < 8; ++i) a.Move(1, 0);
        Check(!a.presses, "the latest arm report must still permit the reload, including on release");
    }
    Attempt physical;
    physical.controls.input.right.secondary = true;
    physical.Move(0, 0);
    physical.controls.input.right.secondary = false;
    physical.Move(0, 0);
    physical.stale = true;
    physical.controls.input.right.secondary = true;
    physical.Move(0, 0);
    Check(physical.buttons & core::kPadB, "a physical B is independent of the gesture");
}

void Magazines() {
    for (bool long_gun : {false, true}) {
        Attempt a;
        a.rifle = long_gun;
        a.controls.pose.right.grip.pose.orientation = {.70710678f, 0, 0, .70710678f};
        a.Take();
        const auto first = a.feed.magazines();
        Check(first.pickup && first.fresh && !first.empty && first.long_gun == long_gun,
              "a fresh hip squeeze takes a spare but does not yet eject");
        const auto offset = first.fresh->position - a.controls.pose.left.grip.pose.position;
        Check(core::Length(offset) < .08f, "spare starts in the left palm in tracking space");
        // It is drawn over the hand. Lower, a small one lies across the fingers; higher, there is a gap between it and the thumb.
        const float base = -offset.z - .061f;  // its half length, towards the thumb
        Check(long_gun || (std::abs(offset.x) < .02f && std::abs(base) < .02f), "a small one has its base inside the fist");
        for (int i = 1; i <= 4; ++i) a.Move(i * .06f, 1);
        const auto start = a.feed.magazines();
        Check(start.fresh && start.empty && start.pickup == first.pickup && !a.presses, "one empty leaves on a real lift");
        Check(core::Length(start.fresh->position - a.controls.pose.left.grip.pose.position - offset) < .001f,
              "the spare follows the left hand");
        Check(a.feed.TakeTicks().left.ms != 0, "feel the drop");
        a.controls.pose.right.grip.pose.position.x += .07f;
        for (int i = 5; i <= 11; ++i) a.Move(i * .06f, 1);
        const auto fall = a.feed.magazines();
        Check(fall.empty && fall.fresh && fall.empty->position.y < start.empty->position.y - .09f &&
              std::abs(fall.empty->position.x - start.empty->position.x) < .04f &&
              std::abs(fall.empty->orientation.z - start.empty->orientation.z) > .05f, "empty falls and spins free of the gun");
        for (int i = 0; i < 24; ++i) a.Move(.66f, 1);
        Check(!a.feed.magazines().empty && a.feed.magazines().fresh && !a.feed.TakeTicks().left.ms, "no second ejection");
        for (int i = 12; i <= 17; ++i) a.Move(i / 17.f, 1);
        Check(a.feed.TakeTicks().left.ms && !a.presses, "feel when ready to release");
        a.Move(1, 0);
        Check(a.presses == 1 && a.feed.magazines().fresh, "one native request and seating begins");
        for (int i = 0; i < 6; ++i) a.Move(1, 0);
        Check(a.presses == 1 && !a.feed.magazines().pickup, "both props leave after seating");
    }
    Attempt accepted;
    accepted.rifle = true;
    accepted.Take();
    for (int i = 1; i <= 10; ++i) accepted.Move(i * .1f, 1);
    accepted.Move(1, 0);
    accepted.reloading = true;
    for (int i = 0; i < 3; ++i) accepted.Move(1, 0);
    Check(accepted.feed.magazines().fresh && accepted.feed.magazines().empty && accepted.presses == 1,
          "the native reload can take over while the spare is still seating");
    accepted.Move(1, 0, 50);
    Check(!accepted.feed.magazines().fresh && accepted.feed.magazines().empty, "the empty keeps falling after insertion");
    for (int i = 0; i < 20; ++i) accepted.Move(1, 0);
    Check(!accepted.feed.magazines().pickup && accepted.presses == 1, "the visual tail cannot repeat the input");
    for (std::string_view mode : {"tracking", "menu", "trigger", "swap", "early", "vehicle", "stale", "model"}) {
        Attempt a;
        a.rifle = true;
        a.Take();
        for (int i = 1; i <= 5; ++i) a.Move(i * .075f, 1);
        Check(a.feed.magazines().empty.has_value(), "interruption during a committed lift");
        if (mode == "tracking") a.controls.pose.left.grip.tracked = false;
        if (mode == "menu") a.feed.Hold(true);
        if (mode == "trigger") a.controls.input.right.trigger = .85f;
        a.driving = mode == "vehicle";
        a.swapped = mode == "swap";
        a.stale = mode == "stale";
        if (mode == "model") { a.rifle = false; a.magazine = "14"; }
        a.Move(.4f, mode == "early" ? 0.f : 1.f);
        Check(!a.feed.magazines().pickup && !a.presses && !a.shots, "an interruption clears both props without input");
    }
}

void HipPickupWithRightGripAim() {
    Attempt a;
    a.rifle = true;
    a.controls.input.left.trigger = 0;
    a.controls.input.right.squeeze = 0;
    a.Move(0, 0);
    a.controls.input.right.squeeze = 1;
    for (int i = 0; i < 5; ++i) a.Move(0, 0);
    a.Move(0, 1);
    Check(a.feed.magazines().fresh && !a.feed.magazines().empty,
          "a hip squeeze takes the spare while the right grip keeps the rifle aimed");
    for (int i = 1; i <= 7; ++i) a.Move(i * .08f, 1);
    Check(a.feed.magazines().empty && !a.presses, "the empty drops before insertion or any native request");
    for (int i = 8; i <= 12; ++i) a.Move(i / 12.f, 1);
    Check(!a.presses, "a closed hand at the well still holds the fresh magazine");
    a.Move(1, 0);
    Check(a.feed.magazines().fresh && a.presses == 1 && a.aim_trigger == 255,
          "the spare seats with one native reload request and the rifle stays aimed");
}

// How a player really does it: gun held low and not aimed, the hand well off the ideal point, fingers early or late.
void AnImpreciseReachWithoutAim() {
    int failures = 0;
    struct Reach { const char* name; core::Vec3 off; int close; bool from_gun; float yaw, finger; bool loss; float down; };
    for (const Reach& reach : {Reach{"left", {-.22f, 0, 0}, 0, false, 0, 0, false, 0}, Reach{"inward", {.20f, 0, 0}, 0, false, 0, 0, false, 0},
                               Reach{"high", {0, .20f, 0}, 0, false, 0, 0, false, 0}, Reach{"low", {0, -.25f, 0}, 0, false, 0, 0, false, 0},
                               Reach{"behind", {.05f, 0, .25f}, 0, false, 0, 0, false, 0}, Reach{"front", {-.05f, .05f, -.20f}, 0, false, 0, 0, false, 0},
                               Reach{"early", {-.10f, .10f, .05f}, -9, false, 0, 0, false, 0}, Reach{"late", {-.10f, .10f, .05f}, 9, false, 0, 0, false, 0},
                               Reach{"support first", {-.12f, .08f, .08f}, 2, true, 0, 0, false, 0},
                               Reach{"looking left", {-.08f, .05f, .05f}, 0, false, .9f, 0, false, .5f},
                               Reach{"looking right", {-.08f, .05f, .05f}, 0, false, -.6f, 0, false, 0},
                               Reach{"finger on trigger", {-.15f, 0, .05f}, 0, false, 0, .09f, false, 0},
                               Reach{"hand lost at the hip", {-.10f, 0, .15f}, 6, false, 0, 0, true, 0}}) {
        Attempt a;
        a.rifle = true;
        a.native_aim = true;
        a.sight = false;
        a.controls.input.left.trigger = 0;
        a.controls.input.right.trigger = reach.finger;
        a.look_yaw = reach.yaw;
        a.look_down = reach.down;
        auto& left = a.controls.pose.left.grip.pose.position;
        auto& gun = a.controls.pose.right.grip.pose;
        gun = {{.70710678f, 0, 0, .70710678f}, {.16f, 1.28f, -.20f}};
        const core::Vec3 start = reach.from_gun ? core::Vec3{.13f, 1.28f, -.50f} : core::Vec3{-.25f, 1.40f, -.35f};
        const core::Vec3 hip = core::Vec3{-.24f, 1.02f, -.10f} + reach.off;
        left = start;
        a.held = reach.from_gun;
        for (int i = 0; i < 10; ++i) a.Send(reach.from_gun ? 1.f : 0.f, 14);
        constexpr int kWay = 22;
        for (int i = 1; i <= kWay + 14; ++i) {
            left = start + (hip - start) * std::min(1.f, float(i) / kWay);
            if (i > 2) a.held = false;
            a.controls.pose.left.grip.tracked = !(reach.loss && i >= kWay && i < kWay + 4);
            a.Send(i >= kWay + reach.close ? 1.f : 0.f, 14);
        }
        const bool taken = a.feed.magazines().fresh.has_value();
        a.look_yaw = a.look_down = 0;
        // Bring it up at a human pace, with the gun rising a little to meet it, and miss the ideal well by some centimetres.
        const auto from = left;
        for (int i = 1; i <= 50; ++i) {
            const float t = i / 50.f;
            gun.position.y = 1.28f + .15f * t;
            const core::Vec3 well = gun.position + core::Vec3{-.07f, -.18f, -.12f};
            left = from + (well - from) * t;
            a.Send(1, 14);
        }
        for (int i = 0; i < 40; ++i) a.Send(i < 2 ? .5f : 0.f, 14);
        if (!taken || a.presses != 1 || a.aimed_presses != 1 || a.buttons || a.shots) {
            std::fprintf(stderr, "reach %s: taken %d, reloads %d (aimed %d), shots %d, refusal %s\n", reach.name, taken, a.presses,
                         a.aimed_presses, a.shots, a.feed.reload_refusal());
            ++failures;
        }
    }
    Check(!failures, "an imprecise reach without aim takes one magazine and reloads once");
}

void ARefusedReachSaysWhy() {
    const auto last = [](const auto& change) {
        Attempt a;
        a.rifle = true;
        a.controls.input.left.trigger = 0;
        a.Move(0, 0);
        change(a);
        a.Take();
        return std::string_view(a.feed.reload_refusal());
    };
    Check(last([](Attempt& a) { a.magazine.clear(); }) == "gun_not_ready", "the game does not offer this gun for a reload");
    Check(last([](Attempt& a) { a.controls.input.right.trigger = .8f; }) == "right_trigger", "firing");
    Attempt far_away;
    far_away.rifle = true;
    far_away.controls.pose.left.grip.pose.position = {-.30f, 1.65f, -.30f};
    for (int i = 0; i < 4; ++i) far_away.Send(0);
    far_away.Send(1);
    Check(std::string_view(far_away.feed.reload_refusal()) == "away_from_hip", "a squeeze in the air names the place");
    Attempt away;
    away.rifle = true;
    away.Take();
    for (int i = 1; i <= 6; ++i) away.Move(i * .07f, 1);
    away.Move(.42f, 0);
    Check(std::string_view(away.feed.reload_refusal()) == "released_away_from_gun" && !away.presses, "let go halfway");
    // The game does nothing with a full gun or with no rounds left. The gesture was right, and the status has to say so.
    Attempt full;
    full.rifle = true;
    full.Take();
    full.Finish();
    Check(full.presses == 1 && std::string_view(full.feed.reload_refusal()) == "game_did_not_reload", "the game took no notice");
}

void TheSpareWaitsAtTheHip() {
    Attempt a;
    a.rifle = true;
    for (int i = 0; i < 4; ++i) a.Move(1, 0);
    const auto& waiting = a.feed.drawn_magazines();
    Check(waiting.fresh && waiting.pickup && !waiting.empty && !a.feed.magazines().pickup, "the spare is in sight before any gesture");
    Check(core::Length(waiting.fresh->position - core::Vec3{-.24f, 1.02f, -.10f}) < .02f, "at the left hip of the player");
    const auto place = waiting.fresh->position;
    a.look_down = 1.f;
    a.Move(1, 0);
    a.look_yaw = .8f;
    for (int i = 0; i < 40; ++i) a.Move(1, 0);
    Check(core::Length(a.feed.drawn_magazines().fresh->position - place) < .02f, "it stays there while the eyes go down to find it");
    a.look_down = a.look_yaw = 0;
    a.Take();
    Check(a.feed.drawn_magazines().pickup == a.feed.magazines().pickup, "once taken, only the one in the hand is drawn");
}

void BOnlyDropsTheMagazine() {
    for (const std::string_view mode : {"manual", "automatic", "launcher"}) {
        Attempt a;
        a.rifle = true;
        a.launcher = mode == "launcher";
        a.feed.SetManualReload(mode != "automatic");
        for (int i = 0; i < 4; ++i) a.Move(1, 0);
        a.controls.input.right.secondary = true;
        a.Move(1, 0);
        const bool empty = a.feed.drawn_magazines().empty.has_value();
        for (int i = 0; i < 6; ++i) a.Move(1, 0);
        a.controls.input.right.secondary = false;
        for (int i = 0; i < 40; ++i) a.Move(1, 0);
        const bool manual = mode == "manual";
        Check(empty == manual && (a.presses == 0) == manual, "by hand, B drops the empty and the game never hears of it");
        Check(!a.feed.drawn_magazines().empty, "the empty is gone after its fall");
        if (!manual) continue;
        a.Take();
        a.Finish();
        Check(a.presses == 1, "the gun then takes the new one from the hip");
    }
}

void AnOpenHandFindsTheHip() {
    Attempt a;
    a.rifle = true;
    for (int i = 0; i < 8; ++i) a.Move(1, 0);
    a.feed.TakeTicks();
    Check(!a.feed.magazines().pickup, "nothing in hand before pickup");
    a.Move(0, 0);
    const auto found = a.feed.TakeTicks().left;
    Check(found.ms && !a.feed.magazines().pickup, "the open hand feels the pickup location before squeezing");
    a.Move(0, 0);
    Check(!a.feed.TakeTicks().left.ms, "the location cue does not repeat while the hand stays there");
}

void Reject() {
    const auto blocked = [](const auto& setup, const char* why) {
        Attempt a;
        setup(a);
        a.Take();
        a.Finish();
        Check(!a.presses, why);
    };
    blocked([](Attempt& a) { a.magazine.clear(); }, "cord, holstered weapon or unknown state");
    blocked([](Attempt& a) { a.magazine = "12.4"; }, "malformed item");
    blocked([](Attempt& a) { a.controls.input.right.trigger = .5f; }, "while firing");
    blocked([](Attempt& a) { a.held = true; }, "support already on gun");
    blocked([](Attempt& a) { a.driving = true; }, "driving");
    blocked([](Attempt& a) { a.feed.Hold(true); }, "panel");
    blocked([](Attempt& a) { a.controls.focused = false; }, "out of focus");
    Attempt walking;  // a fight does not stand still
    walking.controls.input.left.stick_x = .5f;
    walking.Take();
    walking.Finish();
    Check(walking.presses == 1, "a magazine changed while walking reloads once");
    Attempt changed;
    changed.Take();
    changed.magazine = "13";
    changed.Finish();
    Check(!changed.presses, "another weapon");
    Attempt gap;
    gap.Take();
    gap.Move(0, 1, 260);
    gap.Finish();
    Check(!gap.presses, "missing samples");
    Attempt open;
    open.Take(0, true);
    open.Finish();
    Check(!open.presses, "a grip already held");
    Attempt from_support;
    from_support.Take(1);
    from_support.Finish();
    Check(!from_support.presses, "a grip starting at the gun");
    Attempt short_reach;
    short_reach.Take();
    short_reach.Finish(.5f);
    Check(!short_reach.presses, "release far from the gun");
    Attempt jump;
    jump.Take();
    jump.Move(1, 1);
    jump.Finish();
    Check(!jump.presses, "teleport");
    Attempt stale;
    stale.Take();
    stale.stale = true;
    stale.Move(0, 1);
    stale.stale = false;
    stale.Finish();
    Check(!stale.presses, "stale arms sample");
    Attempt loss;
    loss.Take();
    loss.controls.pose.left.grip.tracked = false;
    loss.Move(0, 1);
    loss.controls.pose.left.grip.tracked = true;
    loss.Finish();
    Check(loss.presses == 1, "one frame without the left hand keeps the magazine in it");
}

// The picture shows the hands where they will be, so the magazine goes there too. The gesture is still that of the hand itself.
void AMagazineIsNeverDrawnAhead() {
    Attempt now, ahead;
    ahead.feed.SetPictureAge(.1f), ahead.feed.SetSoonerHands(true);
    for (auto* a : {&now, &ahead}) {
        a->Take();
        for (int i = 1; i <= 8; ++i) a->Move(i * .05f, 1);
    }
    const auto& hand = ahead.controls.pose.left.grip.pose;
    const auto led = ahead.feed.Ahead(xr::Hand::Left, hand).position - hand.position;
    Check(now.feed.magazines().fresh && ahead.feed.magazines().fresh, "both carry a magazine");
    const auto moved = ahead.feed.magazines().fresh->position - now.feed.magazines().fresh->position;
    Check(core::Length(led) == 0 && core::Length(moved) == 0, "a hand with a magazine is shown where it is, and so is that");
    for (auto* a : {&now, &ahead}) {
        for (int i = 9; i <= 20; ++i) a->Move(i * .05f, 1);
        for (int i = 0; i < 24; ++i) a->Move(1, 0);
    }
    Check(now.presses == 1 && ahead.presses == 1 && now.samples == ahead.samples, "and it goes in with the same movement");
}

}  // namespace

int main() {
    AMagazineIsNeverDrawnAhead();
    AnImpreciseReachWithoutAim();
    ARefusedReachSaysWhy();
    TheSpareWaitsAtTheHip();
    BOnlyDropsTheMagazine();
    AnOpenHandFindsTheHip();
    HipPickupWithRightGripAim();
    Magazines();
    Reject();
    AReservedCargoHandCannotReload();
    AnOccupiedSupportHandCancelsTheLift();
    ANewHandOwnerCancelsThePendingCue();
    AQueuedReloadBlocksAFreshPullUntilNativeAnswer();
    NativeReloadAcknowledgment();
    LookingAtTheHip();
    HipReloadKeepsTheRifleWhenWalkingChanges();
    LastObservation();
    Allows();
    Rack();
    ForeEnd();
    bool steady = true;
    for (int interval : {22, 11, 8}) {
        steady &= SmoothSamples(true, interval);
        steady &= SmoothSamples(false, interval);
    }
    Check(steady, "the physical stroke works at both game and display sampling intervals");
}
