// Both ways to throw a hand grenade, against a stand-in for the game's own throw.
#ifdef DS2VR_WITH_REPLAYS
#include "../core/recorded_grenades.h"
#endif
#include "native_grenade.h"

#include <initializer_list>

namespace {

using Triggered = std::pair<int, int>;

// Frame rates of a headset, and the time the game takes for each of its updates. 32 ms is his session of 2026-12-21.
template <class Case>
void EachRate(bool immersive, Case run, std::initializer_list<int> rates = {30, 36, 45, 60, 72, 90, 120},
              std::initializer_list<unsigned> ticks = {8, 16, 32, 50}) {
    for (const int fps : rates) {
        for (const unsigned tick : ticks) {
            Session s(immersive, fps, tick);
            run(s);
        }
    }
}

void Aim(Session& s) {
    s.hands.input.right.squeeze = .9f;
    s.Until(4, "the right grip aims");
}

void Thrown(Session& s, std::string_view what, int count = 1) {
    s.For(1500);
    Check(s.native.created == count && !s.native.cancelled, s.Where(what));
}

// 20:26, 20:29, 20:32 and 20:35 of his test: aimed for 0.6 to 3 s, trigger and grip kept down, and nothing came out.
void HisStandardThrows() {
    EachRate(false, [](Session& s) {
        for (const int aimed : {600, 3000}) {
            Aim(s);
            s.For(aimed);
            Check(Triggers(s.game) == Triggered{255, 0}, s.Where("the grip alone shows the arc"));
            s.native = {.state = 4, .since = s.Now()};
            s.hands.input.right.trigger = 1;
            s.Step();
            Check(Triggers(s.game) == Triggered{255, 255}, s.Where("the trigger fires in the frame it goes down"));
            Thrown(s, "one pull throws one grenade");
            s.For(3000);
            Check(s.native.created == 1 && Triggers(s.game) == Triggered{255, 0},
                  s.Where("a trigger that stays down throws no second one, and the grip still aims"));
            s.hands.input.right.trigger = 0;
            s.For(100);
            s.hands.input.right.trigger = 1;
            Thrown(s, "the next pull throws without opening the grip", 2);
            s.hands.input.right.trigger = s.hands.input.right.squeeze = 0;
            s.For(1200);
            Check(Triggers(s.game) == Triggered{0, 0} && s.native.state == 2, s.Where("both open"));
        }
    });
}

// The one way that worked for him, at 20:38 and 20:47: the left trigger of the game, down for 1.1 and 2.7 s, and the right
// one meanwhile. The mod of that test passes this too, so it also holds the stand-in to what the game did.
void HisPhysicalThrows() {
    EachRate(false, [](Session& s) {
        for (const int held : {1100, 2700}) {
            s.native = {.since = s.Now()};
            s.hands.input.left.active = true;
            s.hands.input.left.trigger = 1;
            s.Until(4, "the left trigger aims");
            s.For(300);
            s.hands.input.right.trigger = 1;
            s.For(200);
            s.hands.input.right.trigger = 0;
            s.For(held);
            s.hands.input.left.trigger = 0;
            Thrown(s, "the triggers of the game");
        }
    });
}

void PhysicalTriggersLetGoTooSoon() {
    EachRate(false, [](Session& s) {
        s.hands.input.left.active = true;
        s.hands.input.left.trigger = 1;
        s.Until(4, "the left trigger aims");
        s.For(300);
        s.hands.input.right.trigger = 1;
        s.For(100);
        s.hands.input.left.trigger = s.hands.input.right.trigger = 0;
        Thrown(s, "both let go at once");
    });
}

void ShortAndLoosePullsThrow() {
    EachRate(false, [](Session& s) {
        Aim(s);
        s.For(200);
        s.hands.input.right.trigger = .8f;
        s.Step();  // down for one frame of the headset, which the game may never sample
        s.hands.input.right.trigger = 0;
        s.hands.input.right.squeeze = .2f;  // the hand opens with the trigger finger
        Thrown(s, "a quick pull");
        Check(Triggers(s.game) == Triggered{0, 0}, s.Where("an open hand does not go on aiming"));
    });
    EachRate(false, [](Session& s) {
        s.hands.input.right.squeeze = .55f;
        s.For(200);
        Check(Triggers(s.game) == Triggered{0, 0}, "a grip half closed does not aim");
        s.hands.input.right.squeeze = .61f;
        s.Until(4, "a closed one does");
        s.hands.input.right.squeeze = .45f;
        s.For(300);
        Check(Triggers(s.game) == Triggered{255, 0}, "and keeps the arc when it loosens a little");
        s.hands.input.right.squeeze = .4f;
        s.Step();
        Check(Triggers(s.game) == Triggered{0, 0}, "open ends the arc without a throw");
        Thrown(s, "no trigger, no throw", 0);
    });
}

void TogetherOrTooEarly() {
    EachRate(false, [](Session& s) {  // the whole hand closes at once, the trigger one frame ahead
        s.hands.input.right.trigger = 1;
        s.Step();
        s.hands.input.right.squeeze = 1;
        Thrown(s, "grip and trigger in one motion");
    });
    EachRate(false, [](Session& s) {
        s.hands.input.right.trigger = 1;
        s.For(400);
        s.hands.input.right.squeeze = 1;
        s.For(2000);
        Check(!s.native.created && s.native.state == 4 && s.fired < s.aimed, s.Where("a trigger held from before shows the arc and waits"));
        s.hands.input.right.trigger = 0;
        s.For(100);
        s.hands.input.right.trigger = 1;
        Thrown(s, "a new pull throws");
    });
}

// The game is not always ready for fire in the update it starts to aim, as his immersive tries suggest.
void WaitsForTheGame() {
    for (const bool immersive : {false, true}) {
        for (const std::uint64_t accepts : {0, 60, 120, 250, 400, 600}) {
            EachRate(immersive, [&](Session& s) {
                s.native.accepts_ms = accepts;
                if (immersive) s.Swing();
                else {
                    s.hands.input.right.squeeze = s.hands.input.right.trigger = 1;
                }
                Thrown(s, "the press waits for the game");
            });
        }
        EachRate(immersive, [&](Session& s) {
            s.native.accepts_ms = 1'000'000;  // never
            if (immersive) s.Swing();
            else s.hands.input.right.squeeze = s.hands.input.right.trigger = 1;
            s.For(900);
            const auto fired = s.fired;
            s.For(2000);
            Check(!s.native.created && s.fired == fired && Triggers(s.game) == Triggered{immersive ? 0 : 255, 0},
                  s.Where("a press the game refuses ends, and only a closed grip goes on aiming"));
        });
    }
}

// Looking far from the front of the body, or steeply down, the game refuses fire. The hand's own velocity needs no aim.
void AnAimPastTheLimits() {
    EachRate(true, [](Session& s) {
        s.native.outside = true;
        s.Swing();
        Thrown(s, "the hand throws wherever the player looks");
    });
    EachRate(false, [](Session& s) {
        Aim(s);
        s.native.outside = true;
        s.hands.input.right.trigger = 1;
        s.For(2000);
        Check(!s.native.created && s.native.state == 4 && Triggers(s.game) == Triggered{255, 0}, s.Where("the game's own aim is refused"));
        s.hands.input.right.trigger = 0;
        s.native.outside = false;
        s.For(100);
        s.hands.input.right.trigger = 1;
        Thrown(s, "and the next pull throws from inside them");
    });
    EachRate(false, [](Session& s) {
        Aim(s);
        s.hands.input.right.trigger = 1;
        s.Until(5, "the game starts on it");
        s.native.outside = true;
        s.For(100);
        Check(!s.native.created && s.native.state == 4, s.Where("a throw begun is taken back past the limits"));
    });
}

// A blow or a stumble takes the throw back while the trigger is still down. The same pull must not start another.
void ATakenBackThrowStaysBack() {
    EachRate(false, [](Session& s) {
        Aim(s);
        s.For(300);
        s.hands.input.right.trigger = 1;
        s.Until(5, "the game starts on it");
        s.Step();  // and the reply has said so
        s.native = {.state = 4, .since = s.Now()};
        s.For(60);
        const auto fired = s.fired;
        s.For(1500);
        Check(!s.native.created && s.native.state == 4 && s.fired == fired, s.Where("one pull is one throw"));
        s.hands.input.right.trigger = 0;
        s.For(100);
        s.hands.input.right.trigger = 1;
        Thrown(s, "the next pull is another");
    });
}

// 13:25 to 13:54 of his second test: aim at the opening, fire 31 to 63 ms later, and the game put the grenade away. The grip
// had been closed for 0.5 to 2.2 s. One closed only for the stroke itself throws too, once the time to brace has passed.
void HisImmersiveThrows() {
    for (const std::uint64_t brace : {0, 117, 150, 250}) {
        for (const unsigned held : {0u, 100u, 500u, 2200u}) {
            EachRate(true, [&](Session& s) {
                s.native.brace_ms = brace;
                s.hands.input.right.squeeze = .9f;
                s.For(held);
                Check(!held || Triggers(s.game) == Triggered{255, 0}, s.Where("the closed grip aims and nothing more"));
                s.Swing();
                const auto opened = s.Now();
                Thrown(s, "one swing throws one grenade");
                Check(!s.native.put_away, s.Where("and the game never puts it away"));
                const auto took = s.native.created_at - opened;
                Check(took <= 440 + 6 * s.tick_ms + 3000 / s.fps + (held < 100 ? 60 : 0), s.Where("it leaves " + std::to_string(took) + " ms after the opening"));
            });
        }
    }
#ifdef DS2VR_WITH_REPLAYS
    for (const auto& swing : kRecordedThrows) for (const unsigned tick : {8u, 16u, 32u, 50u}) {
        Session s(true, 30, tick);
        auto& right = s.hands.pose.right.grip.pose.position;
        const auto move = [&](const RecordedPose& p) { right = {p.hand[0] * .001f, 3.35f + p.hand[1] * .001f, p.hand[2] * .001f}; };
        move(swing[0]);
        s.hands.input.right.squeeze = .9f;
        s.For(500);
        const double opens = s.clock + 360;
        for (const auto& p : swing) {
            move(p);
            if (p.ms >= 0) s.hands.input.right.squeeze = 0;
            s.clock = opens + p.ms - 1000. / s.fps;
            s.Step();
        }
        Thrown(s, "each of his ten swings throws one grenade");
        Check(!s.native.put_away, s.Where("and the game never puts it away"));
    }
#endif
    EachRate(true, [](Session& s) {
        for (int i = 1; i <= 3; ++i) {
            s.Swing();
            const auto opened = s.Now();
            s.For(1500);
            Check(s.native.created == i && !s.native.cancelled, s.Where("one swing throws one grenade"));
            Check(s.native.created_at - opened < core::Swing::kReleaseMs, s.Where("while its velocity is still kept"));
            Check(Triggers(s.game) == Triggered{0, 0} && s.aimed - opened < 1200, s.Where("the aim ends by itself"));
            s.For(300);
        }
    });
}

// 18:49 and 18:55 of his test: the index finger closed on the grenade with the others, and the throw was never asked for.
void AWholeHandThrows() {
    for (const int late : {0, 40, 5000}) {  // the finger opens with the hand, a little later, or stays on the trigger
        EachRate(true, [&](Session& s) {
            s.hands.input.right.trigger = 1;
            s.Swing();
            Check(Triggers(s.game).second == 0 || s.fired, s.Where("the finger itself is no fire"));
            s.For(late);
            s.hands.input.right.trigger = 0;
            Thrown(s, "a grenade held with the whole hand");
        });
    }
}

// His settings turn smoothly at 60 degrees a second. Facing the target with the grenade in the fist is no new grip.
void TurningWithTheGrenadeInTheFist() {
    for (const float rate : {0.f, 60.f}) {
        EachRate(true, [&](Session& s) {
            s.feed.SetTurn(45, rate);
            s.hands.input.right.squeeze = .9f;
            s.For(100);
            s.hands.input.right.stick_x = 1;
            s.For(300);
            Check(s.feed.turned() > 0, s.Where("the stick turns the player"));
            s.hands.input.right.stick_x = 0;
            s.For(100);
            s.Swing();
            Thrown(s, "a grenade gripped before a turn");
        });
    }
    EachRate(true, [](Session& s) {
        s.hands.input.right.squeeze = .9f;
        s.For(100);
        s.hands.input.right.primary = true;
        s.For(100);
        s.hands.input.right.primary = false;
        s.For(100);
        s.Swing();
        Thrown(s, "a grenade gripped before a button");
    });
    EachRate(true, [](Session& s) {  // a stroke across a turn has no direction of its own
        s.feed.SetTurn(45, 60);
        s.hands.input.right.squeeze = .9f;
        s.For(100);
        s.hands.input.right.stick_x = 1;
        s.Swing();
        s.hands.input.right.stick_x = 0;
        Thrown(s, "a hand that opens during a turn", 0);
        Check(!s.fired, s.Where("asks for nothing"));
    });
}

// The left hand has no part in either throw, so losing it changes nothing.
void TheLeftHandMayLeaveTheCameras() {
    for (const bool immersive : {false, true}) {
        EachRate(immersive, [&](Session& s) {
            s.hands.input.left.active = true;
            s.hands.pose.left.grip = {true, true, {{}, {-.2f, 1.2f, -.3f}}};
            s.For(100);
            if (immersive) {
                s.hands.input.right.squeeze = .9f;
                s.For(100);
            } else Aim(s);
            s.hands.pose.left.grip.tracked = false;
            s.For(40);
            s.hands.pose.left.grip.tracked = true;
            s.For(100);
            if (immersive) s.Swing();
            else s.hands.input.right.trigger = 1;
            Thrown(s, "the left hand lost for a moment");
        });
    }
}

// The arm drawn back past the head leaves the cameras. The grip is still pressed, so the grenade stays in the fist.
void ABackSwingOutOfSight() {
    const auto tracked = [](Session& s) -> bool& { return s.hands.pose.right.grip.tracked; };
    for (const int lost : {40, 120, 300, 450}) {
        EachRate(true, [&](Session& s) {
            s.hands.input.right.squeeze = .9f;
            s.For(100);
            tracked(s) = false;
            s.For(lost);
            tracked(s) = true;
            s.For(60);
            s.Swing();
            Thrown(s, "a back swing out of sight for " + std::to_string(lost) + " ms");
        });
        EachRate(false, [&](Session& s) {
            Aim(s);
            tracked(s) = false;
            s.For(lost);
            Check(Triggers(s.game) == Triggered{255, 0} && s.native.state == 4, s.Where("the grip keeps the arc"));
            tracked(s) = true;
            s.Step();
            s.hands.input.right.trigger = 1;
            Thrown(s, "the trigger throws as the hand comes back");
        });
        EachRate(false, [&](Session& s) {
            Aim(s);
            tracked(s) = false;
            s.For(20);
            s.hands.input.right.trigger = 1;
            s.For(lost);
            Check(!s.fired, s.Where("a pull waits for the hand"));
            tracked(s) = true;
            Thrown(s, "and throws once it is back");
        });
    }
    for (const bool immersive : {false, true}) {
        EachRate(immersive, [&](Session& s) {
            s.hands.input.right.squeeze = .9f;
            s.For(300);
            tracked(s) = false;
            s.For(700);
            Check(Triggers(s.game) == Triggered{0, 0}, s.Where("a hand gone for longer lets go"));
            tracked(s) = true;
            s.For(60);
            const auto aimed = s.aimed;
            if (immersive) s.Swing();
            s.For(500);
            Check(!s.native.created && s.aimed == aimed, s.Where("and needs a new grip"));
        });
    }
}

void OpeningOutOfSight() {
    const auto stroke = [](Session& s, float speed) {
        s.hands.input.right.squeeze = .9f;
        s.For(100);
        for (const auto end = s.clock + 160; s.clock < end; s.Step()) s.hands.pose.right.grip.pose.position.z -= speed / s.fps;
        s.hands.pose.right.grip.tracked = false;
    };
    EachRate(true, [&](Session& s) {
        stroke(s, 2.5f);
        s.For(30);
        s.hands.input.right.squeeze = 0;
        Thrown(s, "a stroke that ends just out of sight");
        Check(Triggers(s.game) == Triggered{0, 0}, s.Where("and leaves no aim behind"));
    });
    for (const auto& [speed, wait] : {std::pair{2.5f, 150}, {.4f, 30}}) {
        EachRate(true, [&](Session& s) {
            stroke(s, speed);
            s.For(wait);
            s.hands.input.right.squeeze = 0;
            s.For(100);
            s.hands.pose.right.grip.tracked = true;
            Thrown(s, "an old stroke or a slow hand", 0);
            Check(!s.fired, s.Where("keeps the grenade"));
            s.Swing();
            Thrown(s, "for the next swing");
        });
    }
    EachRate(true, [&](Session& s) {  // 2.5 m/s, but only across the gap
        s.hands.input.right.squeeze = .9f;
        s.For(200);
        s.hands.pose.right.grip.tracked = false;
        s.For(60);
        s.hands.pose.right.grip.pose.position.z -= .15f;
        s.hands.pose.right.grip.tracked = true;
        s.Step();
        s.hands.input.right.squeeze = 0;
        Thrown(s, "no speed is measured across the gap", 0);
        Check(!s.fired, s.Where("so nothing is asked"));
    });
}

void TheHandOnlyMattersUntilItOpens() {
    EachRate(true, [](Session& s) {
        s.Swing();
        s.hands.pose.right.grip.tracked = false;  // the arm goes on out of the cameras
        s.For(400);
        s.hands.pose.right.grip.tracked = true;
        Thrown(s, "a hand lost after the release");
    });
    EachRate(true, [](Session& s) {
        s.Swing();
        s.hands.pose.right.grip.tracked = false;
        Thrown(s, "a hand that stays lost");
        Check(Triggers(s.game) == Triggered{0, 0}, s.Where("and leaves no aim behind"));
    });
    for (const bool immersive : {false, true}) {
        EachRate(immersive, [&](Session& s) {  // the runtime drops an input of a hand it still sees
            if (immersive) s.Swing();
            else {
                Aim(s);
                s.hands.input.right.trigger = 1;
                s.Step();
            }
            s.hands.input.right.trigger_inactive = s.hands.input.right.squeeze_inactive = true;
            s.For(200);
            s.hands.input.right.trigger_inactive = s.hands.input.right.squeeze_inactive = false;
            Thrown(s, "inputs lost after the release");
        });
    }
    EachRate(true, [](Session& s) {
        s.Swing();
        s.For(40);
        s.hands.input.right.squeeze = .9f;  // closes again before the grenade is out
        Thrown(s, "a fist after the release");
    });
    EachRate(false, [](Session& s) {
        Aim(s);
        s.hands.input.right.trigger = 1;
        s.Step();
        s.hands.pose.right.grip.tracked = false;
        Thrown(s, "a hand lost after the pull");
        Check(Triggers(s.game) == Triggered{0, 0}, s.Where("a lost hand does not aim"));
    });
    EachRate(true, [](Session& s) {
        s.hands.input.right.squeeze = .9f;
        s.For(200);
        s.hands.pose.right.grip.tracked = false;
        s.hands.input.right.squeeze = 0;
        s.For(200);
        s.hands.pose.right.grip.tracked = true;
        s.For(500);
        Thrown(s, "a hand that opened out of the cameras", 0);
        Check(!s.fired, "asks for nothing");
    });
}

void NoThrowWithoutASwing() {
    EachRate(true, [](Session& s) {
        s.Swing(.4f);
        Thrown(s, "a hand that opens slowly", 0);
        s.hands.input.right.trigger = 1;
        s.For(500);
        s.hands.input.right.trigger = 0;
        Thrown(s, "the trigger", 0);
        Check(!s.fired, s.Where("the immersive throw needs a stroke"));
    });
}

void LateRepliesChangeNothing() {
    for (const bool immersive : {false, true}) {
        for (const int gap : {1, 2, 5}) {
            EachRate(immersive, [&](Session& s) {
                if (immersive) s.Swing();
                else {
                    Aim(s);
                    s.hands.input.right.trigger = 1;
                    s.Step();
                }
                for (int i = 0; i < 200; ++i) {
                    s.game.silent = i % (gap + 1) != 0;
                    s.Step();
                }
                s.game.silent = false;
                Thrown(s, "replies with holes");
            });
        }
        EachRate(immersive, [&](Session& s) {  // the reply has the weapon and says nothing of the grenade
            if (immersive) s.Swing();
            else {
                Aim(s);
                s.hands.input.right.trigger = 1;
                s.Step();
            }
            s.known = false;
            s.For(180);
            s.known = true;
            Thrown(s, "a grenade missing from the replies");
        });
    }
}

// Whatever takes the grenade or the controls away ends the aim in that frame, and nothing is thrown afterwards.
void InterruptionsCancel() {
    struct Cut {
        const char* what;
        void (*take)(Session&);
        void (*give)(Session&);
    };
    static constexpr Cut kCuts[]{
        {"a menu", [](Session& s) { s.feed.OnMenu(core::MenuStick::List); },
         [](Session& s) { s.feed.OnMenu(core::MenuStick::Analog); s.feed.Return(s.Now()); }},
        {"the panel", [](Session& s) { s.feed.Hold(true); }, [](Session& s) { s.feed.Hold(false); }},
        {"another grenade", [](Session& s) { s.model = 79; }, [](Session&) {}},
        {"the same grenade from another pouch", [](Session& s) { s.extra = R"(, "grenade_changed": true)"; },
         [](Session& s) { s.extra.clear(); }},
        {"a firearm", [](Session& s) { s.known = false; s.extra = R"(, "firearm": 12, "sight": false)"; },
         [](Session& s) { s.known = true; s.extra.clear(); }},
        {"a firearm being drawn", [](Session& s) { s.known = false; s.extra = R"(, "firearm_unready": 12)"; },
         [](Session& s) { s.known = true; s.extra.clear(); }},
        {"nothing in the hands", [](Session& s) { s.known = false; s.game.armed = false; },
         [](Session& s) { s.known = true; s.game.armed = true; }},
        {"a vehicle", [](Session& s) { s.known = false; s.game.vehicle = true; },
         [](Session& s) { s.known = true; s.game.vehicle = false; }},
        {"the headset's own menu", [](Session& s) { s.hands.focused = false; }, [](Session& s) { s.hands.focused = true; }},
    };
    for (const auto& cut : kCuts) {
        for (const bool immersive : {false, true}) {
            for (const auto& [after, lasts] : {std::pair{0, 0}, {20, 200}, {60, 0}, {150, 200}, {300, 0}}) {
                EachRate(immersive, [&](Session& s) {
                    if (immersive) {
                        s.Swing();
                        s.hands.input.right.squeeze = .9f;  // the grip is closed again, all through the interruption
                    } else {
                        Aim(s);
                        s.hands.input.right.trigger = 1;  // and the trigger too
                    }
                    s.For(after);
                    if (s.native.created) return;
                    cut.take(s);
                    s.Step();
                    s.Step();
                    const auto aimed = s.aimed, fired = s.fired;
                    s.For(lasts);
                    const std::string what = std::string(cut.what) + ", " + std::to_string(after) + " ms into the throw";
                    // A page, a ride or a free hand gets the player's own trigger, which only the standard throw holds down.
                    Check(s.aimed == aimed && (s.fired == fired || !immersive), s.Where(what + " keeps the aim"));
                    cut.give(s);
                    const auto created = s.native.created;
                    s.native = {.state = 2, .since = s.Now()};
                    s.For(1500);
                    Check(!s.native.created && s.native.state == 2 && created == 0, s.Where(what + " throws later"));
                    s.hands.input.right.squeeze = s.hands.input.right.trigger = 0;
                    s.For(200);
                    if (immersive) s.Swing();
                    else {
                        Aim(s);
                        s.hands.input.right.trigger = 1;
                    }
                    Thrown(s, what + " spoils the next throw");
                }, {30, 72, 120}, {16, 32});
            }
        }
    }
}

// 13:40 of his second test, 820.36 s of the session: the last grenade was gone for 1.2 s, the grip closed 0.2 s before the
// next one was there and opened with a swing 0.3 s after, and nothing was asked for.
void AGripReadyForTheNextGrenade() {
    const auto empty = [](Session& s) {
        s.known = s.game.armed = false;
        s.For(60);
        s.game.armed = true;
        s.For(900);
    };
    for (const int early : {30, 210, 900}) for (const int closed : {60, 2000}) for (const unsigned model : {78u, 79u}) {
        EachRate(true, [&](Session& s) {
            empty(s);
            s.hands.input.right.squeeze = .9f;
            s.For(early);
            Check(Triggers(s.game).first == 0, s.Where("a fist without a grenade aims nothing"));
            s.known = true;
            s.model = model;  // the last of its kind may be followed by another
            s.For(closed);
            Check(Triggers(s.game) == Triggered{255, 0}, s.Where("the closed hand has the next grenade"));
            s.Swing();
            Thrown(s, "a grip closed a little early throws");
            Check(!s.native.put_away, s.Where("and the game never puts it away"));
        }, {30, 72, 120}, {16, 32});
    }
    const auto keeps = [](Session& s, std::string_view what) {
        s.For(300);
        Check(Triggers(s.game).first == 0, s.Where(what));
        s.Swing();
        Thrown(s, what, 0);
        s.Swing();
        Thrown(s, "and the next grip throws");
    };
    EachRate(true, [&](Session& s) {  // the same fist from before the last grenade went
        s.hands.input.right.squeeze = .9f;
        s.For(100);
        empty(s);
        s.known = true;
        keeps(s, "a fist that never opened holds no new grenade");
    }, {30, 72, 120}, {16, 32});
    EachRate(true, [&](Session& s) {  // the wheel: a firearm in between, held by the same grip
        empty(s);
        s.extra = R"(, "firearm": 12, "sight": false)";
        s.hands.input.right.squeeze = .9f;
        s.For(200);
        s.extra.clear();
        s.known = true;
        keeps(s, "the grip of a firearm holds no grenade");
    }, {30, 72, 120}, {16, 32});
    EachRate(true, [&](Session& s) {
        empty(s);
        s.hands.input.right.squeeze = .9f;
        s.For(3000);
        s.known = true;
        keeps(s, "a fist closed for something else holds no grenade");
    }, {30, 72, 120}, {16, 32});
    EachRate(true, [&](Session& s) {
        empty(s);
        s.hands.input.right.squeeze = .9f;
        s.feed.OnMenu(core::MenuStick::List);
        s.For(100);
        s.feed.OnMenu(core::MenuStick::Analog);
        s.feed.Return(s.Now());
        s.For(100);
        s.known = true;
        keeps(s, "nor one closed in a menu");
    }, {30, 72, 120}, {16, 32});
    EachRate(true, [&](Session& s) {  // and without a stroke the grenade stays in the hand
        empty(s);
        s.hands.input.right.squeeze = .9f;
        s.For(200);
        s.known = true;
        s.For(500);
        s.hands.input.right.squeeze = 0;
        Thrown(s, "a hand that just opens keeps the next grenade", 0);
        Check(!s.fired, s.Where("and asks for nothing"));
    }, {30, 72, 120}, {16, 32});
    EachRate(false, [&](Session& s) {  // the approved mode as it was
        empty(s);
        s.hands.input.right.squeeze = .9f;
        s.For(200);
        s.known = true;
        s.For(500);
        Check(Triggers(s.game).first == 0, s.Where("the standard mode still wants a new grip"));
    }, {30, 72, 120}, {16, 32});
}

// The pad and the swing that go out in the frames of one immersive throw.
void TheSwingGoesWithTheThrow() {
    for (const unsigned model : {78, 79}) {
        Session s(true, 72, 32);
        s.model = model;
        s.For(50);  // the open hand has to be seen with this grenade
        s.Swing();
        const auto swing = " swing lost " + std::to_string(s.Now()) + " ";
        Check(Sent(s.game, "arms").find(swing) != std::string::npos, "the opening gives its velocity");
        while (!s.native.created) {
            s.Step();
            Check(Sent(s.game, "arms").find(swing) != std::string::npos, s.Where("until the game has thrown"));
        }
        s.For(1500);
        Check(Sent(s.game, "arms").find(" swing ") == std::string::npos, "and no longer than that");
    }
}

// He looks at the target and his arm goes past it. The grenade goes in between, whether the opening was seen or not.
void TheLookHasItsShare() {
    for (const float left : {-30.f, 0.f, 30.f, 120.f}) for (const bool seen : {true, false}) {
        EachRate(true, [&](Session& s) {
            s.look = std::sin(left / 114.59156f);
            s.For(100);
            if (seen) s.Swing();
            else {
                s.hands.input.right.squeeze = .9f;
                s.For(100);
                for (const auto end = s.clock + 160; s.clock < end; s.Step()) s.hands.pose.right.grip.pose.position.z -= 2.5f / s.fps;
                s.hands.pose.right.grip.tracked = false;
                s.hands.input.right.squeeze = 0;
                s.Step();
            }
            const auto request = Sent(s.game, "arms");
            const auto at = request.find(" swing lost ");
            Check(at != std::string::npos, s.Where("the opening gives its velocity"));
            std::istringstream words(request.substr(at + 12));
            std::uint64_t tick = 0;
            core::Vec3 v{};
            words >> tick >> v.x >> v.y >> v.z;
            const float heading = std::atan2(-v.x, -v.z) * 57.29578f, want = left > 90 ? 0 : left * core::kLookShare;
            Check(std::abs(heading - want) < 1.5f, s.Where("looking " + std::to_string(left) + " to the left of the arm it goes " + std::to_string(heading)));
        }, {30, 72, 120}, {16, 32});
    }
}

}  // namespace

int main() {
    HisStandardThrows();
    HisPhysicalThrows();
    PhysicalTriggersLetGoTooSoon();
    ShortAndLoosePullsThrow();
    TogetherOrTooEarly();
    WaitsForTheGame();
    AnAimPastTheLimits();
    ATakenBackThrowStaysBack();
    HisImmersiveThrows();
    AWholeHandThrows();
    TurningWithTheGrenadeInTheFist();
    TheLeftHandMayLeaveTheCameras();
    ABackSwingOutOfSight();
    OpeningOutOfSight();
    TheHandOnlyMattersUntilItOpens();
    NoThrowWithoutASwing();
    LateRepliesChangeNothing();
    InterruptionsCancel();
    AGripReadyForTheNextGrenade();
    TheSwingGoesWithTheThrow();
    TheLookHasItsShare();
}
