// What the picture shows, from the frames the view consumer reports, also asked with a tick read a little before its last one.
#include "ds2/eyes.h"
#include "ds2/short_wait.h"
#include "ds2/turn_lens.h"
#include "ds2/smooth_projection.h"

#include "core/pair_pace.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "drawn eyes: %s\n", why);
    std::exit(1);
}

using ds2::Drawn;
using ds2::DrawnEyes;

void BeginAModerateTurn() {
    constexpr float rad = .01745329252f;
    constexpr std::int64_t pulse = 11'111'111;
    const ds2::EyeLens base{{core::FrustumFromAngles(-54 * rad, 44 * rad, -55 * rad, 55 * rad),
                             core::FrustumFromAngles(-44 * rad, 54 * rad, -55 * rad, 55 * rad)}, .063f};
    for (const float sign : {-1.f, 1.f}) {
        for (const bool pitch : {false, true}) {
            const auto pose = [&](float degrees) {
                const float a = sign * degrees * rad / 2;
                return core::Quat{pitch ? std::sin(a) : 0.f, pitch ? 0.f : std::sin(a), 0, std::cos(a)};
            };
            ds2::TurnLens guard;
            auto lens = base;
            for (int i = 0; i <= 2; ++i) {
                lens = guard.FromHead(base, pose(i * (60.f / 90)), (i + 1) * pulse, true, 3 * pulse);
            }
            // At 60 degrees/s the image can be two degrees old on the third display pulse.
            for (int eye = 0; eye < 2; ++eye) {
                const auto& actual = base.fields[eye];
                const auto& drawn = lens.fields[eye];
                for (float u : {actual.left, actual.right}) for (float v : {actual.up, actual.down}) {
                    const auto p = core::Rotate(pose(2.f), {u, v, -1});
                    Check(p.x >= -p.z * drawn.left && p.x <= -p.z * drawn.right &&
                          p.y >= -p.z * drawn.down && p.y <= -p.z * drawn.up,
                          "both eyes cover the first moving pair on a moderate turn");
                }
            }
        }
    }
}

void ThreePulseTurn() {
    constexpr float rad = .01745329252f;
    constexpr std::int64_t tick = 11'111'111;
    const ds2::EyeLens base{{core::FrustumFromAngles(-54 * rad, 44 * rad, -55 * rad, 55 * rad),
                             core::FrustumFromAngles(-44 * rad, 54 * rad, -55 * rad, 55 * rad)}, .063f};
    for (float sign : {-1.f, 1.f}) {
        const auto orientation = [&](float delta) {
            const auto a = sign * delta * rad / 2;
            return core::Quat{0, std::sin(a), 0, std::cos(a)};
        };
        ds2::TurnLens guard;
        auto drawn = base;
        for (int i = 0; i <= 18; ++i)
            drawn = guard.FromHead(base, orientation(i * (110.f / 90)), (i + 1) * tick, true, (2 + i % 2) * tick);
        for (int i = 0; i < 2; ++i) {
            const auto& a = base.fields[i];
            const auto& f = drawn.fields[i];
            Check((f.right - f.left) <= 1.15f * (a.right - a.left) && (f.up - f.down) <= 1.15f * (a.up - a.down),
                  "the third pulse keeps the per-axis limits");
            Check(std::abs(a.left * f.right - a.right * f.left) < 1.e-5f, "the cloud centre stays on its column");
            for (auto x : {a.left, a.right}) for (auto y : {a.down, a.up}) {
                const auto p = core::Rotate(orientation(110.f / 30), {x, y, -1});
                Check(p.x >= -p.z * f.left && p.x <= -p.z * f.right && p.y >= -p.z * f.down && p.y <= -p.z * f.up,
                      "the third display pulse can still see all four corners at 110 degrees per second");
            }
        }
    }
}

void FourPulseTurn() {
    constexpr float rad = .01745329252f;
    constexpr std::int64_t tick = 11'111'111;
    const ds2::EyeLens base{{core::FrustumFromAngles(-54 * rad, 44 * rad, -55 * rad, 55 * rad),
                             core::FrustumFromAngles(-44 * rad, 54 * rad, -55 * rad, 55 * rad)}, .063f};
    for (float sign : {-1.f, 1.f}) {
        const auto yaw = [&](float degrees) {
            const auto a = sign * degrees * rad / 2;
            return core::Quat{0, std::sin(a), 0, std::cos(a)};
        };
        ds2::TurnLens current, stale, ordinary;
        auto desired = base, stalled = base, prior = base;
        for (int i = 0; i < 24; ++i) {
            const auto q = yaw(i * (60.f / 90));
            const auto now = (i + 1) * tick;
            desired = current.FromHead(base, q, now, true, (i % 2 ? 3 : 4) * tick);
            stalled = stale.FromHead(base, q, now, true, (i % 2 ? 3 : 6) * tick);
            prior = ordinary.FromHead(base, q, now, true, (i % 2 ? 3 : 2) * tick);
        }
        for (int i = 0; i < 2; ++i) {
            const auto& a = base.fields[i];
            const auto& f = desired.fields[i];
            Check((f.right - f.left) <= 1.15f * (a.right - a.left) && (f.up - f.down) <= 1.15f * (a.up - a.down),
                  "the fourth pulse retains the per-axis limit");
            Check(std::abs(a.left * f.right - a.right * f.left) < 1.e-5f && desired.separation == base.separation,
                  "the cloud pivot and eye spacing do not move");
            Check(std::abs(stalled.fields[i].left - prior.fields[i].left) < 1.e-5f,
                  "a stall supplies no extra field");
            for (auto x : {a.left, a.right}) for (auto y : {a.down, a.up}) {
                const auto p = core::Rotate(yaw(60.f * 4 / 90), {x, y, -1});
                Check(p.x >= -p.z * f.left && p.x <= -p.z * f.right && p.y >= -p.z * f.down && p.y <= -p.z * f.up,
                      "a measured fourth pulse keeps both eyes covered at sixty degrees per second");
            }
        }
        for (int j = 24; j < 78; ++j)
            desired = current.FromHead(base, yaw(23 * (60.f / 90)), (j + 1) * tick, true, 4 * tick);
        for (int i = 0; i < 2; ++i)
            Check(std::abs(desired.fields[i].left - base.fields[i].left) < .00001f &&
                  std::abs(desired.fields[i].up - base.fields[i].up) < .00001f,
                  "releasing the turn restores all the non-moving resolution");
    }
}

void SlowTurnWithLatePairs() {
    constexpr float rad = .01745329252f;
    constexpr std::int64_t tick = 11'111'111;
    const ds2::EyeLens base{{core::FrustumFromAngles(-54 * rad, 44 * rad, -55 * rad, 55 * rad),
                             core::FrustumFromAngles(-44 * rad, 54 * rad, -55 * rad, 55 * rad)}, .063f};
    const auto yaw = [](float degrees) {
        const float a = degrees * .01745329252f * .5f;
        return core::Quat{0, std::sin(a), 0, std::cos(a)};
    };
    for (float sign : {-1.f, 1.f}) {
        ds2::TurnLens guard;
        auto f = base;
        for (int i = 0; i <= 38; ++i) {
            // The last unusual pair is seen at tick 29. The following four pairs
            // are on time again, then the next picture must cover another late pulse.
            const int age = i < 30 ? 3 + i % 2 : 2 + i % 2;
            f = guard.FromHead(base, yaw(sign * i * (60.f / 90)), (i + 20) * tick, true, age * tick);
        }
        for (unsigned i = 0; i < 2; ++i) {
            const auto& eye = base.fields[i];
            const auto& got = f.fields[i];
            for (auto x : {eye.left, eye.right}) for (auto y : {eye.down, eye.up}) {
                const auto p = core::Rotate(yaw(sign * 60.f * 4 / 90), {x, y, -1});
                Check(p.x >= -p.z * got.left && p.x <= -p.z * got.right && p.y >= -p.z * got.down && p.y <= -p.z * got.up,
                      "alternating display ages do not reopen the horizon through the next four pairs");
            }
        }
    }
}


void SlowTurnKeepsItsEdges() {
    constexpr float rad = .01745329252f;
    constexpr std::int64_t tick = 11'111'111;
    const ds2::EyeLens base{{core::FrustumFromAngles(-54 * rad, 44 * rad, -55 * rad, 55 * rad),
                             core::FrustumFromAngles(-44 * rad, 54 * rad, -55 * rad, 55 * rad)}, .063f};
    const auto rest = [&](const ds2::EyeLens& lens) {
        for (int i = 0; i < 2; ++i) {
            const auto &a = base.fields[i], &b = lens.fields[i];
            if (a.left != b.left || a.right != b.right || a.up != b.up || a.down != b.down) return false;
        }
        return true;
    };
    for (const bool pitch : {false, true}) for (const float sign : {-1.f, 1.f}) {
        const auto pose = [&](float degrees) {
            const float a = sign * degrees * rad / 2;
            return core::Quat{pitch ? std::sin(a) : 0.f, pitch ? 0.f : std::sin(a), 0, std::cos(a)};
        };
        // Run S021 turned at 15 degrees/s. A picture two or three pulses old left 12 and 18 black columns.
        for (const float speed : {8.f, 15.f, 19.f}) {
            ds2::TurnLens guard;
            auto lens = base;
            for (int i = 0; i <= 45; ++i)
                lens = guard.FromHead(base, pose(i * speed / 90), (i + 1) * tick, true, (2 + i % 2) * tick);
            for (int eye = 0; eye < 2; ++eye) {
                const auto &a = base.fields[eye], &f = lens.fields[eye];
                for (float u : {a.left, a.right}) for (float v : {a.down, a.up}) {
                    const auto p = core::Rotate(pose(speed * 3 / 90), {u, v, -1});
                    Check(p.x >= -p.z * f.left && p.x <= -p.z * f.right && p.y >= -p.z * f.down && p.y <= -p.z * f.up,
                          "a slow turn covers the picture shown three pulses late");
                }
                Check(f.right - f.left <= 1.045f * (a.right - a.left) && f.up - f.down <= 1.045f * (a.up - a.down),
                      "a slow turn spends little angular detail");
            }
            for (int i = 46; i < 100; ++i) lens = guard.FromHead(base, pose(45 * speed / 90), (i + 1) * tick, true, 3 * tick);
            Check(rest(lens), "stopping a slow turn restores every original ray");
        }
        ds2::TurnLens sway;
        for (int i = 0; i < 180; ++i)
            Check(rest(sway.FromHead(base, pose(i * 4.f / 90 + (i % 2) * .02f), (i + 1) * tick, true, 3 * tick)),
                  "standing sway and tracking noise keep the full resolution");
    }
}

void ProjectionAtTurn() {
    constexpr float rad = .01745329252f;
    const ds2::EyeLens base{{core::FrustumFromAngles(-54 * rad, 44 * rad, -55 * rad, 55 * rad),
                             core::FrustumFromAngles(-44 * rad, 54 * rad, -55 * rad, 55 * rad)}, .063f};
    ds2::TurnLens turn;
    std::int64_t time = 0;
    const auto at = [&](float deg, bool tracked = true) {
        return turn.For(base, {std::sin(deg * rad), 0, -std::cos(deg * rad)}, time += 11'111'111, tracked);
    };
    const auto original = [&](ds2::EyeLens lens) {
        return lens.fields[0].left == base.fields[0].left && lens.fields[1].up == base.fields[1].up;
    };
    for (int i = 0; i < 30; ++i) Check(original(at(168 + (i % 2) * .03f)), "no crop for a small tracked tremor");
    auto wide = base;
    for (int i = 1; i <= 18; ++i) wide = at(168 + (150.f / 90) * i);
    const auto& f = wide.fields[0];
    Check(std::atan(base.fields[0].left) - std::atan(f.left) >= 3.34f * rad, "turn through 180 degrees covers the trailing frame");
    Check(wide.separation == base.separation && std::abs(f.left + wide.fields[1].right) < .00001f, "both eyes keep their physical origin");
    Check(f.up > base.fields[0].up && f.down < base.fields[0].down, "yaw also covers the outer corners");
    Check(f.right - f.left <= (base.fields[0].right - base.fields[0].left) * 1.15f, "bounded change while turning");
    time += 115'000'000;
    Check(!original(at(217)), "one short display stall cannot collapse an active margin");
    time += 115'000'000;
    Check(original(at(236)), "successive stalls never prolong the old turn");
    for (int i = 1; i <= 19; ++i) wide = at(236.f - 2.f * static_cast<float>(i));
    Check(!original(at(198)), "a pause inside a turn cannot pop the view back");
    for (int i = 0; i < 40; ++i) wide = at(198);
    Check(original(wide), "static lens regains its original angular resolution");
    for (int i = 1; i <= 20; ++i) wide = at(198.f - static_cast<float>(i));
    Check(!original(wide) && original(at(177, false)) && original(at(100)), "tracking loss drops angular history");
    time += 100'000'000;
    Check(original(at(20)), "a long stall cannot request an extra field of view");
    ds2::SetEyeLens(base);
    ds2::RecordEyeLens(35, wide);
    ds2::RecordEyeLens(36, base);
    Check(!original(*ds2::CurrentEyeLens(35)) && original(*ds2::CurrentEyeLens(36)), "the camera uses its own lens after a newer pose arrives");
    Check(original(*ds2::CurrentEyeLens()) && original(*ds2::CurrentEyeLens(99)), "unknown or untracked cameras use the normal field");
    ds2::SetEyeLens({});
    ds2::SetEyeLens(base);
    Check(original(*ds2::CurrentEyeLens(35)), "a new session cannot inherit a turn");
    ds2::SetEyeLens({});
}

void ProjectionAtTurnLimit() {
    constexpr float rad = .01745329252f;
    const ds2::EyeLens base{{core::FrustumFromAngles(-68 * rad, 49 * rad, -54 * rad, 56 * rad),
                             core::FrustumFromAngles(-49 * rad, 68 * rad, -56 * rad, 54 * rad)}, .063f};
    for (const float sign : {-1.f,1.f}) {
        ds2::TurnLens turn;
        std::int64_t time = 0;
        float angle = 0;
        const auto at = [&](float step) {
            angle += step * rad;
            return turn.For(base, {std::sin(angle), 0, -std::cos(angle)}, time += 11'111'111, true);
        };
        at(0);
        ds2::EyeLens drawn;
        for (int i = 0; i < 24; ++i) drawn = at(sign * 60.f / 90);
        const float moderate = std::atan(base.fields[0].left) - std::atan(drawn.fields[0].left);
        Check(moderate > rad, "the wide field has room for a slow turn");
        for (int i = 0; i < 24; ++i) drawn = at(sign * 240.f / 90);
        const auto within_budget = [&](const ds2::EyeLens& lens) {
            for (std::size_t i = 0; i < lens.fields.size(); ++i) {
                const auto &drawn_eye = lens.fields[i], &normal = base.fields[i];
                if (!(drawn_eye.left < normal.left && drawn_eye.right > normal.right &&
                      drawn_eye.right - drawn_eye.left <= 1.15f * (normal.right - normal.left) &&
                      drawn_eye.up - drawn_eye.down <= 1.150001f * (normal.up - normal.down))) return false;
            }
            return lens.separation == base.separation;
        };
        Check(within_budget(drawn) && std::atan(base.fields[0].left) - std::atan(drawn.fields[0].left) >= moderate,
              "saturation must retain the coverage that fits the wider lenses");
        for (int i = 0; i < 10; ++i) Check(within_budget(at(-sign * 240.f / 90)),
                                               "a rapid reversal keeps a bounded margin in both directions");
        for (int i = 0; i < 60; ++i) drawn = at(0);
        for (std::size_t i = 0; i < drawn.fields.size(); ++i) {
            const auto &f = drawn.fields[i], &normal = base.fields[i];
            Check(f.left == normal.left && f.right == normal.right && f.up == normal.up && f.down == normal.down,
                  "after stopping every original ray is restored exactly");
        }
    }
}

void StableTurnCentre() {
    constexpr float rad = .01745329252f;
    // About 348 of 920 active cloud texels precede the left eye on this
    // asymmetric lens. A one-texel hop is over three output pixels at 60%.
    const ds2::EyeLens base{{core::Frustum{-1.38f, .84f, -1.2f, 1.3f}, core::Frustum{-.84f, 1.38f, -1.2f, 1.3f}}, .063f};
    const auto origin = [](const auto& f) { return -f.left / (f.right - f.left); };
    const auto band = [](const auto& pair) {
        const auto &left = pair.fields[0], &right = pair.fields[1];
        return std::round(460 * (-2 * right.left + right.right + left.left) / (right.right - right.left));
    };
    Check(band(base) == 348, "the at-rest cloud band matches the active grid");
    ds2::TurnLens turn;
    std::int64_t time = 0;
    float yaw = 0;
    for (const float speed : {0.f, 45.f, 95.f, 160.f, -180.f, -30.f, 0.f}) {
        for (int i = 0; i < 40; ++i) {
            yaw += speed * rad / 90;
            const auto lens = turn.For(base, {std::sin(yaw), 0, -std::cos(yaw)}, time += 11'111'111, true);
            Check(band(lens) == band(base), "a moving lens cannot shift the left cloud band");
            for (std::size_t eye = 0; eye < 2; ++eye) {
                const auto &f = lens.fields[eye], &normal = base.fields[eye];
                Check(std::abs(origin(f) - origin(normal)) < .000001f, "the forward ray stays in one pixel during yaw");
                if (i == 39 && std::abs(speed) >= 160)
                    Check(std::atan(normal.left) - std::atan(f.left) >= 3.499f * rad &&
                          std::atan(f.right) - std::atan(normal.right) >= 3.499f * rad,
                          "a stable centre still covers both edges in a fast turn");
            }
        }
    }
}

void HowOldThePictureWas() {
    constexpr float rad = .01745329252f;
    constexpr auto tick = 11'111'111LL;
    const ds2::EyeLens base{{core::FrustumFromAngles(-54*rad,44*rad,-55*rad,55*rad),
                            core::FrustumFromAngles(-44*rad,54*rad,-55*rad,55*rad)}, .063f};
    const auto yaw = [&](float angle) { return core::Quat{0,std::sin(angle*rad/2),0,std::cos(angle*rad/2)}; };
    const auto measure = [&](std::int64_t age, int sign) {
        ds2::TurnLens turn;
        auto target = base;
        for (int i=1;i<=36;++i) {
            const auto source = i%2 ? 2*tick : age;
            target = turn.FromHead(base,yaw(float(i*sign)*60/90),tick*i,true,source);
        }
        for (int i=37;i<85;++i) {
            const auto rest = turn.FromHead(base,yaw(float(36*sign)*60/90),tick*i,true,age);
            if (i==84) Check(rest.fields[0].left==base.fields[0].left,"age does not widen a resting view");
        }
        return std::atan(base.fields[0].left)-std::atan(target.fields[0].left);
    };
    for (const int sign : {1,-1}) {
        const auto old = measure(0,sign);
        Check(measure(3*tick,sign) >= 2*rad && old < 2*rad, "cover three observed slots at 60 degrees per second");
        Check(measure(tick,sign)==old && measure(2*tick,sign)==old && measure(-tick,sign)==old,
              "short or missing ages leave normal coverage alone");
        Check(measure(250'000'000,sign)==old && measure(4*tick,sign)==measure(3*tick,sign),
              "ignore stalls and limit the extra coverage to one 90 Hz tick");
    }
}

void PitchAndTiltWhileLookingAtTheSky() {
    constexpr float rad = .01745329252f;
    const ds2::EyeLens base{{core::FrustumFromAngles(-54 * rad, 44 * rad, -55 * rad, 55 * rad),
                             core::FrustumFromAngles(-44 * rad, 54 * rad, -55 * rad, 55 * rad)}, .063f};
    const auto pitch = [&](float a) { return core::Quat{std::sin(rad*a/2), 0, 0, std::cos(rad*a/2)}; };
    const auto yaw = [&](float a) { return core::Quat{0, std::sin(rad*a/2), 0, std::cos(rad*a/2)}; };
    const auto roll = [&](float a) { return core::Quat{0, 0, std::sin(rad*a/2), std::cos(rad*a/2)}; };
    const auto same = [&](const ds2::EyeLens& a) {
        for (int i=0; i<2; ++i) {
            const auto &x=base.fields[i], &y=a.fields[i];
            if (x.up!=y.up || x.down!=y.down || x.left!=y.left || x.right!=y.right) return false;
        }
        return a.separation==base.separation;
    };
    for (const auto mode : {0,1,2,3}) {
        ds2::TurnLens lens;
        std::int64_t time = 0;
        const auto pose = [&](float deg) {
            switch (mode) {
            case 0: return pitch(deg);
            case 1: return roll(deg);
            case 2: return core::Multiply(yaw(deg),pitch(31));
            default: return core::Multiply(yaw(deg*.6f),pitch(13+deg*.65f));
            }
        };
        const auto next = [&](core::Quat q) { return lens.FromHead(base, q, time+=11'111'111, true); };
        Check(same(next(pose(0))), "start with the exact incoming projection");
        auto drawn=base;
        for (int step=1; step<=18; ++step) drawn=next(pose(float(step)));
        for (int i=0; i<2; ++i) {
            const auto &a=base.fields[i], &b=drawn.fields[i];
            Check(b.right-b.left<=1.15f*(a.right-a.left) && b.up-b.down<=1.15f*(a.up-a.down),
                  "no extra allocation or field budget for pitch or roll");
            Check(std::abs(b.left/a.left-b.right/a.right)<.00001f &&
                  std::abs(b.down/a.down-b.up/a.up)<.00001f, "an inclined turn keeps the optical origin on both axes");
            for (const auto deg : {16.f,20.f}) {
                const auto local=core::Multiply(core::Conjugate(pose(18)),pose(deg));
                for (const auto x : {a.left,a.right})
                    for (const auto y : {a.down,a.up}) {
                        const auto q=core::Rotate(local,{x,y,-1});
                        Check(q.z<0 && q.x>=-q.z*b.left-.00001f && q.x<=-q.z*b.right+.00001f &&
                              q.y>=-q.z*b.down-.00001f && q.y<=-q.z*b.up+.00001f,
                              "both ends of the measured tilt fit the guard, including the sky corners");
                    }
            }
        }
        Check(drawn.separation==base.separation, "no baseline change while pitching");
        for (int step=0; step<55; ++step) drawn=next(pose(18));
        Check(same(drawn), "no permanent change to the lens");
        for (int step=0; step<15; ++step) drawn=next(pose(18.f-step));
        Check(!same(drawn), "both directions take the new coverage");
        Check(same(lens.FromHead(base, pose(3),time+11'111'111,false)), "lost tracking discards the entire window");
        Check(same(next(pose(1))), "tracking resumes on the original lens");
    }
    ds2::TurnLens still;
    const auto a=pitch(24);
    for (int i=1; i<20; ++i)
        Check(same(still.FromHead(base,i%2 ? a : core::Quat{-a.x,-a.y,-a.z,-a.w},i*11'111'111LL,true)),
              "switching quaternion signs must not change coverage");
}

void ClockLifetime() {
    ds2::PairClock clock;
    const auto publish = [&] { clock.Pulse(11'111'111, true); };
    for (bool requested : {false, true}) {
        for (bool generated : {false, true}) {
            clock.Start(requested, generated);
            publish();
            Check(clock.Limit() == (requested && !generated ? 45u : 0u), "half rate is per opening and never runs with generation");
            clock.Pulse(11'111'111, false);
            Check(!clock.Limit(), "a screen is not paced");
            publish();
            clock.Stop();
            publish();
            Check(!clock.Limit() && !clock.waits(), "a stopped session cannot arm a wait");
        }
    }
    for (const bool own : {false, true}) {
        clock.Start(true, false, own);
        clock.Pulse(11'111'111, true, true);
        Check(clock.Limit() == (own ? 30u : 0u), "behind the panel the pairs keep 30 a second only where the mod holds their pace");
        clock.Stop();
    }
}

void DisplayPhase() {
    constexpr std::int64_t tick = 11'111'111;
    for (int age : {1, 2}) {
        core::PairPhase phase;
        auto see = [&](std::uint64_t id, int source, int latency) {
            return phase.Presented(id, (source + latency) * tick, source * tick, tick, 1);
        };
        const int sign = age == 1 ? 1 : -1;
        int change = 0;
        for (int i = 0; i < 60; ++i) {
            const auto id = static_cast<std::uint64_t>(2*i+1);
            int source = 20 + 4*i;
            // The two consecutive source images are exactly two ticks apart.
            Check(see(id, source, age) == change, "the short display interval alone is not a missed deadline");
            Check(see(id, source, age+1) == change, "a repeat never counts towards the phase correction");
            Check(see(id, source, age+2) == change, "a second repeat is still the same picture");
            const int next = see(id+1, source+2, age+1);
            Check(next*sign > 0 && next*sign <= 1250 && std::abs(next-change) <= 125,
                  "bias away from an observed boundary, within the phase and per-pair limits");
            change = next;
        }
        Check(change == sign*1250, "bound the camera shift under persistent alternating display intervals");
        Check(phase.Presented(121, 264*tick, 262*tick, tick, 2) == 0, "a new reference space clears the learned phase");
    }
    for (int age : {1, 2, 3}) {
        core::PairPhase phase;
        for (int i = 0; i < 250; ++i) {
            const auto time = (100+i*2)*tick;
            Check(!phase.Presented(i+1, time, time-age*tick, tick, 8), "a stable one-, two- or three-tick age stays untouched");
        }
    }
    for (int fault = 0; fault < 8; ++fault) {
        core::PairPhase phase;
        phase.Presented(1, 20*tick, 18*tick, tick, 6);
        const auto next = phase.Presented(fault == 0 ? 3 : 2, (fault == 1 ? 24 : 23)*tick,
            fault == 2 ? 0 : (fault == 3 ? 21 : 20)*tick, fault == 4 ? tick*2 : fault == 5 ? 0 : tick, fault == 6 ? 8 : 6);
        if (fault == 7) {
            Check(next < 0 && !phase.Presented(0, 0, 0, 0, 0), "an interrupted display must forget its correction");
        } else Check(!next, "no training across a dropped ID, time gap, unknown pose, missed source, new rate or space");
    }
}

void HalfRate() {
    using core::PairPace, core::PairPulse;
    const auto normal = PairPulse::From(1.000, 11'111'111);
    Check(normal.Limit(1.013) == 45, "a fresh pose at 90 Hz asks for at most 45 pairs a second");
    Check(!normal.Limit(2) && !normal.Limit(.99), "a stale pose or a clock moving backwards sets no limit");
    Check(!PairPulse::From(1, 22'222'222).Limit(1) &&
              !PairPulse::From(1, 0).Limit(1) &&
              !PairPulse::From(1, -1).Limit(1) &&
              !PairPulse::From(1, 1).Limit(1), "no extra halving of a slow or invalid display");
    PairPace clock;
    Check(clock.Wait(1.003, normal) == 0, "start without delay");
    const double wait = clock.Wait(1.018, PairPulse::From(1.011111, 11'111'111));
    Check(wait > .0067 && wait < .0078, "delay only until the next pair is due");
    Check(clock.Wait(1.074, PairPulse::From(1.072, 11'111'111)) == 0,
          "a game already late does not wait");
    Check(clock.Wait(1.080, {}) == 0 && clock.Wait(1.081, PairPulse::From(1.080, 11'111'111)) == 0,
          "a gap or a menu clears the schedule");
    for (int hz : {72, 80, 90, 120, 144}) {
        const double step = 1.0 / hz;
        const auto pulse = [&](double now) {
            return PairPulse::From(5 + std::floor((now - 5) * hz) * step,
                                   static_cast<std::int64_t>(std::round(1.0e9 / hz)));
        };
        double now = 5.007;
        Check(clock.Wait(now, pulse(now)) == 0, "first pair after a change of display");
        for (int i = 0; i < 120; ++i) {
            now += .009;
            const double delay = clock.Wait(now, pulse(now));
            Check(delay >= 0 && delay <= 2 * step + 1e-7, "no wait longer than one target interval");
            now += delay;
        }
        Check(std::abs((now - 5.007) - 240 * step) < .006,
              "two refreshes per pair without accumulating the time taken by the game");
        Check(std::abs(std::remainder(now - 5 - .0031, step)) < .0002, "sample the head just after a fresh pose");
    }
}

void NoisyPulse() {
    // A notification may arrive early or late even when the period does not change.
    // Follow a sustained shift, while avoiding long/short camera intervals on alternating ticks.
    for (const int hz : {72, 80, 90, 120, 144}) {
        const auto ns = static_cast<std::int64_t>(std::round(1.0e9 / hz));
        const double refresh = static_cast<double>(ns) * 1.e-9;
        const double start = 100.0031;
        core::PairPace clock;
        double now = start;
        Check(clock.Wait(now, core::PairPulse::From(100, ns)) == 0, "the first pair is never paced");
        for (int i = 1; i <= 164; ++i) {
            const double step = start + i * 2 * refresh;
            const double jitter = i > 144 ? .0025 : (i % 2 ? -.00065 : .00065);
            const auto beat = core::PairPulse::From(step - .0031 - refresh + jitter, ns);
            const double sample = now + 1.5 * refresh;
            const double next = sample + clock.Wait(sample, beat);
            if (i <= 144) {
                Check(std::abs(next - now - 2 * refresh) <= .0003, "notification jitter must not move the camera a full tick correction");
                Check(std::abs(next - step) < .00035, "alternating wakeups do not accumulate");
            }
            now = next;
        }
        Check(std::abs(now - (start + 328 * refresh + .0025)) < .00005, "camera follows a persistent change of phase");
    }
}

void AlternatingSubmitDelay() {
    // Alternating fresh and reused frames take different amounts of CPU time.
    // An early or late notification of one display tick must not become a
    // matching long or short camera interval. A new steady phase still wins.
    for (const int hz : {72, 80, 90, 120, 144}) {
        const auto ns = static_cast<std::int64_t>(std::round(1.0e9 / hz));
        const double tick = static_cast<double>(ns) * 1.e-9;
        constexpr double origin = 100;
        double now = origin + .0031;
        core::PairPace schedule;
        Check(!schedule.Wait(now, core::PairPulse::From(origin, ns)), "no wait on the first pulse");
        for (int i = 1; i <= 80; ++i) {
            const double expected = origin + 2 * tick * i;
            const double jitter = i > 60 ? -.00175 : i % 2 ? .0009 : -.0009;
            const auto pulse = core::PairPulse::From(expected - tick + jitter, ns);
            const double start = now + tick * 1.4;
            const double next = start + schedule.Wait(start, pulse);
            if (i <= 60) {
                Check(std::abs((next - now) - 2 * tick) <= .00010,
                      "alternating display notices add at most 100 us of camera jitter");
            }
            now = next;
        }
        Check(std::abs(now - (origin + 160 * tick + .0031 - .00175)) < .00005,
              "a sustained earlier phase is recovered");
    }
}

void LateWake() {
    // If the camera woke 6 ms later than requested, the next interval starts
    // at the actual camera. It must not be six milliseconds shorter.
    for (const int hz : {72, 80, 90, 120, 144}) {
        const auto ns = static_cast<std::int64_t>(std::round(1.0e9 / hz));
        const double tick = static_cast<double>(ns) * 1.e-9;
        const auto pulse = [&](double t) {
            return core::PairPulse::From(100 + std::floor((t - 100) / tick) * tick, ns);
        };
        core::PairPace clock;
        double now = 100.0031;
        Check(clock.Wait(now, pulse(now)) == 0, "the first camera skips the timer");
        now += tick;
        now += clock.Wait(now, pulse(now)) + .006;
        clock.AfterWait(now);
        for (int i = 0; i < 8; ++i) {
            const double start = now + tick;
            const double next = start + clock.Wait(start, pulse(start));
            Check(next - now >= 1.75 * tick - 1e-8, "no fast catch-up after a late timer");
            now = next;
            clock.AfterWait(now);
        }
        Check(std::abs(now - (100.0031 + 18 * tick)) < .0002, "late wake never shifts the display phase");
        clock.AfterWait(now + .250);
        now += .250 + tick;
        Check(clock.Wait(now, pulse(now)) == 0, "a stalled timer resets the schedule");
    }
}

void BriefOverload() {
    // A run of slow pairs can lag half a period without a stall in the game or in tracking.
    for (const int hz : {72, 80, 90, 120, 144}) {
        const double tick = 1.0 / hz, period = 2 * tick;
        double origin = 10;
        const auto pulse = [&](double now) {
            return core::PairPulse::From(origin + std::floor((now - origin) * hz) * tick,
                                         static_cast<std::int64_t>(std::round(1.0e9 / hz)));
        };
        core::PairPace pace;
        double now = 10.0031;
        const auto step = [&](double work) {
            const double start = now;
            now += work;
            const double wait = pace.Wait(now, pulse(now));
            Check(wait >= 0 && wait <= period + 1.e-7, "at most one interval of pacing");
            now += wait;
            return now - start;
        };
        Check(pace.Wait(now, pulse(now)) == 0, "start the orbit immediately");
        for (int turn = 1; turn <= 10; ++turn) {
            for (int i = 0; i < 6; ++i)
                Check(std::abs(step(period * 1.105) - period * 1.105) < .00001, "a late game does not wait");
            for (int i = 0; i < 24; ++i)
                Check(step(period * .65) >= period * .85, "a recovery never emits a burst of short pairs");
            Check(std::abs(now - (10.0031 + turn * 30 * period)) < .001,
                  "repeated short slow sections do not shift the half-rate clock");
        }
        // A 37 ms slip at 90 Hz can come from many slow cameras, all less than 28 ms apart.
        const double start = now;
        for (int turn = 1; turn <= 10; ++turn) {
            for (int i = 0; i < 16; ++i)
                Check(std::abs(step(period * 1.105) - period * 1.105) < .00001, "no wait while losing phase");
            for (int i = 0; i < 29; ++i)
                Check(step(period * .65) >= period * .874, "gradual recovery across a whole pair boundary");
            Check(std::abs(now - (start + turn * 45 * period)) < .001,
                  "continuous camera updates recover a full pair of accumulated lag");
        }
        for (int i = 0; i < 80; ++i) step(period * 1.125);
        const double slow = now;
        for (int i = 0; i < 20; ++i) step(period * .5);
        Check(now - slow >= period * 18 - .00001, "recover at most two pairs after prolonged overload");
        Check(step(period * .5) > period * .95, "recovery ends even after prolonged overload");
        for (int i = 0; i < 12; ++i) step(period * 1.105);
        Check(step(period * 4) < period * 4.00001, "a true stall passes immediately");
        Check(step(period * .5) > period * .95, "no backlog after a stall");

        // A small phase advance can push an almost two-period gap over one more slot.
        for (int i = 0; i < 16; ++i) step(period * .5);
        for (int i = 0; i < 16; ++i) step(period * 1.1249);
        origin -= .00045;
        step(period * 1.999);
        const double shifted = now;
        for (int i = 0; i < 20; ++i) step(period * .5);
        Check(now - shifted >= period * 18 - .00001, "the phase adjustment cannot exceed the two-pair bound");

        for (int i = 0; i < 12; ++i) step(period * 1.105);
        now -= period * .8;
        Check(pace.Wait(now, pulse(now)) == 0, "a backward clock resets even while behind the deadline");
        Check(step(period * .5) > period * .95, "a fresh schedule after the clock moved backward");
    }
}

void KeepBothAxesOnlyThroughOneShortGap() {
    constexpr float rad = .01745329252f;
    const ds2::EyeLens base{{core::FrustumFromAngles(-54*rad,44*rad,-55*rad,55*rad),
                            core::FrustumFromAngles(-44*rad,54*rad,-55*rad,55*rad)}, .063f};
    for (int axis=0; axis<3; ++axis) for (int sign : {-1,1}) {
        const auto pose = [&](float degrees) {
            float s=std::sin(sign*degrees*rad/2), c=std::cos(sign*degrees*rad/2);
            return core::Quat{axis==0 ? s : 0,axis==1 ? s : 0,axis==2 ? s : 0,c};
        };
        const auto matches=[](const ds2::EyeLens& x, const ds2::EyeLens& y) {
            if (x.separation!=y.separation) return false;
            for(int i=0; i<2; ++i){
                const auto& a=x.fields[i];
                const auto& b=y.fields[i];
                if (std::abs(a.left-b.left)>1.e-5f || std::abs(a.right-b.right)>1.e-5f ||
                    std::abs(a.down-b.down)>1.e-5f || std::abs(a.up-b.up)>1.e-5f) return false;
            }
            return true;
        };
        std::int64_t t=0;
        ds2::TurnLens turn;
        auto covered=base;
        for (int i=1; i<=17; ++i)
            covered=turn.FromHead(base,pose(static_cast<float>(i)),t+=11'111'111,true,33'333'333);
        Check(!matches(base,covered), "a moving axis has extra coverage");
        auto moved=base;
        moved.separation=.067f;
        covered.separation=moved.separation;
        const auto gap=turn.FromHead(moved,pose(22),t+=122'000'000,true,33'333'333);
        Check(matches(gap,covered), "one short interruption keeps both axes, using the current separation");
        const auto after=turn.FromHead(moved,pose(23),t+=11'111'111,true,22'222'222);
        Check(matches(after,covered), "the first measured step after a gap must not snap the margin shut");
        Check(matches(turn.FromHead(moved,pose(35),t+174'000'000,true),moved), "a long stall drops all margins");
    }
}

void CameraDeadline() {
    double t = 30.;
    int waits = 0, spins = 0;
    auto run = [&](double delay, double overshoot, bool ok=true) {
        t = 30.;
        waits = spins = 0;
        return ds2::ShortWait::Finish(t, delay, [&]{return t;}, [&](double sec) {
            ++waits;
            Check(sec > 0 && sec <= delay, "the timer only uses the remaining interval");
            t += sec + overshoot;
            return ok;
        }, [&]{++spins; t += .000001;});
    };
    Check(run(.005, .0002) && t>=30.005 && t<30.005002 && spins<=101 && waits==1,
          "a partial late wake does not stretch the period");
    Check(run(.005, .0007) && spins==0 && waits==1, "a missed deadline never spins");
    Check(!run(.005, 0., false) && spins==0 && waits==1, "a refused timer never spins");
    Check(run(.00023,0.) && waits==0 && spins<=231 && t>=30.00023, "a short tail does not ask Windows for a zero wait");
    for (const double delay : {.035, .04, .05, .0503})
        Check(run(delay, .0002) && t>=30.+delay && waits==1 && spins<=101, "pace fast scenes for up to four 80 Hz refreshes");
    Check(!run(-.001,0.) && !run(.052,0.) && spins==0 && waits==0, "reject invalid lengths");
    Check(!run(.005,-.01) && spins==0, "a backwards clock cannot extend a wait");
    spins=0;
    Check(!ds2::ShortWait::Finish(30.,.0003, []{return 30.;}, [](double){return true;}, [&]{++spins;}) &&
          spins<=30'000, "a frozen clock cannot keep the camera waiting");
}

void Settling() {
    DrawnEyes eyes;
    Check(eyes.Showing(1000) == Drawn::Flat, "nothing drawn yet is flat");
    eyes.Drew(true, 1000);  // the consumer reports every frame
    eyes.Drew(true, 1100);
    Check(eyes.Showing(1100) == Drawn::Changing, "a pair settles first");
    eyes.Drew(true, 1000 + DrawnEyes::kSettleMs);
    Check(eyes.Showing(1000 + DrawnEyes::kSettleMs) == Drawn::Pair, "then it is a pair");
    Check(eyes.Showing(1000 + DrawnEyes::kSettleMs + DrawnEyes::kIdleMs + 1) == Drawn::Changing, "a late frame after a pair is not flat yet");
    Check(eyes.Showing(1000 + DrawnEyes::kSettleMs + DrawnEyes::kGoneMs + 1) == Drawn::Flat, "no frame for a while is flat");
    // The game holds the camera for the big screen, and gives it back: no picture of one kind may be taken for one of the other.
    for (std::uint64_t tick = 9000; tick <= 9300; tick += 50) eyes.Drew(true, tick, true);
    Check(eyes.OnScreen() && eyes.Showing(9300) == Drawn::Pair, "a pair for the screen settles as any other");
    eyes.Drew(true, 9350);
    Check(!eyes.OnScreen() && eyes.Showing(9350) == Drawn::Changing, "the player's own settle anew after it");
    eyes.Drew(false, 9400, true);
    Check(!eyes.OnScreen(), "a single picture is never one");
}

// A game at three pictures a second. Its pairs, taken for a flat picture, were both eyes side by side on one screen.
void Slow() {
    DrawnEyes eyes;
    for (std::uint64_t tick = 1000; tick <= 4000; tick += 300) {
        eyes.Drew(true, tick);
        if (tick >= 1300) Check(eyes.Showing(tick + 20) == Drawn::Pair, "a slow pair is a pair when its picture comes");
        for (std::uint64_t later = 0; later < 300; later += 50) Check(eyes.Showing(tick + later) != Drawn::Flat, "and never a flat picture between two");
    }
    eyes.Drew(false, 4100);
    Check(eyes.Showing(4100 + DrawnEyes::kLagMs) == Drawn::Flat, "a flat view after it is flat as soon as ever");
}

void Earlier() {
    // Another thread read its tick, then the consumer stored a later one before the question was asked.
    DrawnEyes eyes;
    for (std::uint64_t tick = 1000; tick <= 1300; tick += 50) eyes.Drew(true, tick);
    Check(eyes.Showing(1299) == Drawn::Pair, "a tick a little older than the last frame still sees the pair");
    eyes.Drew(false, 1400);
    Check(eyes.Showing(1399) == Drawn::Changing, "and sees a change that has just begun as one");
}

void RepeatWhileTurningWithTheStick() {
    const XrPosef pose{{0, 0, 0, 1}, {0, 0, 0}};
    const XrFovf normal{-.75f, .75f, .6f, -.6f}, guard{-.82f, .82f, .68f, -.68f};
    const std::array<XrPosef, 2> poses{pose, pose};
    const std::array<XrView, 2> views{{{XR_TYPE_VIEW, nullptr, pose, normal}, {XR_TYPE_VIEW, nullptr, pose, normal}}};
    const auto wrapped = ds2::SmoothProjection(poses, {guard, guard}, views, 179, -179, 22'222'222);
    Check(wrapped && (*wrapped)[0].y > .017f && (*wrapped)[0].y < .018f && (*wrapped)[1].y == (*wrapped)[0].y,
          "a reused image is shown left of the physical head when the thumb turns the player right across the wrap");
    Check(!ds2::SmoothProjection(poses, {normal, normal}, views, 0, 2, 22'222'222),
          "do not correct a turn when it would expose pixels beyond either drawn lens");
    Check(!ds2::SmoothProjection(poses, {guard, guard}, views, 0, 45, 22'222'222) &&
          !ds2::SmoothProjection(poses, {guard, guard}, views, 0, 2, 80'000'000),
          "neither a snap turn nor a stale picture asks the runtime to reproject");
}

}  // namespace

int main() {
    BeginAModerateTurn();
    ThreePulseTurn();
    FourPulseTurn();
    SlowTurnWithLatePairs();
    SlowTurnKeepsItsEdges();
    RepeatWhileTurningWithTheStick();
    ProjectionAtTurn();
    ProjectionAtTurnLimit();
    KeepBothAxesOnlyThroughOneShortGap();
    StableTurnCentre();
    PitchAndTiltWhileLookingAtTheSky();
    HowOldThePictureWas();
    ClockLifetime();
    CameraDeadline();
    DisplayPhase();
    HalfRate();
    NoisyPulse();
    AlternatingSubmitDelay();
    LateWake();
    BriefOverload();
    Settling();
    Earlier();
    Slow();
    std::puts("drawn eyes: all passed");
}
