// The mod's own magazine in a picture that is made between two pairs: it has to stay in the glove, which is on its way there too.
#include "core/magazines.h"
#include "core/magazine_fit.h"
#include "core/reload_motion.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: magazines: %s\n", why);
    std::exit(1);
}

// A hand that goes to the right at 1 m/s and turns at 300 degrees/s, and what it holds.
core::Pose Hand(float seconds) {
    const float half = 300 * .01745329f * seconds / 2;
    return {{0, 0, std::sin(half), std::cos(half)}, {seconds, 1.2f, -.4f}};
}
core::Magazines Held(float seconds) {
    const auto hand = Hand(seconds);
    core::Magazines out{7, false, core::Pose{hand.orientation, hand.position + core::Rotate(hand.orientation, {.013f, .056f, -.008f})}, {}};
    out.empty = core::Pose{{}, {.3f, 1 - 4.905f * seconds * seconds, -.5f}};
    return out;
}

// Hold the gun level. Specify the unconstrained centre of the spare relative to the fully seated magazine.
struct Lift {
    bool rifle;
    core::ReloadMotion reload;
    core::GripSample hands{1000};
    core::Pose right{{.70710678f, 0, 0, .70710678f}, {.10f, -.20f, -.42f}};
    core::Vec3 hip{-.24f, -.68f, -.10f};
    core::Vec3 Well() const { return right.position + (rifle ? core::Vec3{0, -.084f, -.102f} : core::Vec3{0, -.062f, 0}); }
    core::Vec3 Palm() const { return rifle ? core::Vec3{.026f, .038f, -.008f} : core::Vec3{.013f, .056f, -.008f}; }
    bool physical = false;
    bool Send(core::Vec3 at, float grip, core::Quat twist = {}) {
        hands.grips[0] = core::Pose{core::Multiply(twist, right.orientation), at};
        hands.grips[1] = right;
        hands.curls[0].grip = grip;
        hands.time += 20;
        return reload.Press(hands.time, {12, rifle}, {}, hands, true, false, true, true, true, physical);
    }
    explicit Lift(bool long_gun, bool firm = false) : rifle(long_gun), physical(firm) {
        Send(hip, 0);
        Send(hip, 1);
        const auto end = Well() - Palm() + core::Vec3{0, -.12f, 0};
        for (int i = 1; i <= 20; ++i) Check(!Send(hip + (end - hip) * (i / 20.f), 1), "the lift does not load the gun");
        reload.TakeTick();
    }
    core::Vec3 Hold(core::Vec3 offset) {
        Check(!Send(Well() - Palm() + offset, 1), "a closed hand never commits the reload");
        const auto shown = reload.Show(*hands.grips[0], right);
        Check(shown.fresh && !reload.motion().seat, "one spare stays visible until released");
        return shown.fresh->position - Well();
    }
};

void Contact(bool rifle) {
    Lift p(rifle);
    const float depth = rifle ? .086f : .061f;
    const auto blocked = p.Hold({.060f, -.025f, 0});
    Check(blocked.y <= -depth + .001f && blocked.x > .050f, "off axis the tip stops against the gun");
    Check(p.reload.TakeTick().Any(), "first contact is felt");
    p.Hold({.060f, -.021f, 0});
    Check(!p.reload.TakeTick().Any(), "the same contact does not buzz repeatedly");
    const auto half = p.Hold({.012f, -depth / 2, 0});
    Check(std::abs(half.x) < .001f && half.y > -depth && half.y < -depth / 2, "alignment guides the spare with resistance");
    Check(core::Length(p.Hold({0, .018f, 0})) < .001f, "pushing beyond the stop leaves it flush");
    Check(p.reload.TakeTick().Any(), "the end of travel clicks once");
    Check(core::Length(p.Hold({.007f, -.008f, 0})) < .001f && !p.reload.TakeTick().Any(), "a small tremor keeps it in place");
    Check(p.Send(p.hands.grips[0]->position, 0) && p.reload.Seated(p.hands.time), "release still requests the reload");
    p.right.position.x += .05f;
    const auto shown = p.reload.Show({{}, p.hip}, p.right);
    Check(shown.fresh && core::Length(shown.fresh->position - p.Well()) < .001f, "the seated spare follows the gun, not the returning hand");
}

void NativeSeat(bool long_gun) {
    // Independent pivots and a common rotation. The old piece gives the mount, the new one gives the palm offset.
    const core::Pose room{{0, .6f, 0, .8f}, {.2f, .1f, 1.6f}};
    const core::Pose right{{.70710678f, 0, 0, .70710678f}, {.12f, -.19f, -.42f}};
    const auto end = core::MagazineMotion::Contact{{}, true}.DrawGrip(long_gun, {});
    const auto closed = core::Placed(right, end);
    const core::Pose in_hand{{.6f, 0, 0, .8f}, {.031f, -.025f, .06f}};
    const core::Pose fitted{{0, 0, .1f, .99498744f}, end.position + core::Vec3{.015f, -.04f, -.08f}};
    const auto mounted = core::Placed(room, core::Placed(right, core::Placed(fitted, in_hand)));
    core::MagazineReading seen{12, 1000, mounted, core::Placed(room, core::Placed(closed, in_hand))};
    core::MagazineFit fit;
    auto draw = [&](unsigned tick, core::Pose left) {
        seen.tick = tick;
        fit.Draw(tick, seen, room, right, left, long_gun);
        return left;
    };
    Check(core::Length(draw(1000, closed).position - closed.position) < .0001f, "one sample cannot pull the glove");
    for (unsigned t = 1020; t <= 1220; t += 20) {
        const auto shown = draw(t, closed);
        seen.spare = core::Placed(room, core::Placed(shown, in_hand));
    }
    Check(core::Length(seen.spare.position - mounted.position) < .0001f &&
          std::abs(core::Multiply(core::Conjugate(mounted.orientation), seen.spare.orientation).w) > .99999f,
          "at the stop the whole spare reaches the native mount without leaving the glove");
    const core::Pose turned{{0, .8f, 0, .6f}, {.05f, .08f, -.1f}};
    auto moved = core::Placed(turned, closed);
    fit.Draw(1240, seen, room, core::Placed(turned, right), moved, long_gun);
    Check(core::Length(moved.position - core::Placed(turned, core::Placed(right, fitted)).position) < .0001f,
          "the measured fit follows the gun without feeding its last correction back");
    auto opening = fit;
    auto empty = closed;
    opening.Open(1260, right, empty);
    const auto midway = core::Length(empty.position - closed.position);
    Check(midway > 0 && midway < core::Length(fitted.position - end.position), "the empty glove comes away smoothly");
    empty = closed;
    opening.Open(1350, right, empty);
    Check(core::Length(empty.position - closed.position) == 0, "no sustained change to the empty glove");
    auto stale = closed;
    opening = fit;
    opening.Draw(1500, seen, room, right, stale, long_gun);
    Check(core::Length(stale.position - closed.position) == 0, "a tracking gap cannot retain a fitted palm");
    auto halfway = closed;
    halfway.position.y -= core::MagazineMotion::Depth(long_gun) * .5f;
    // A stable grip partway into the rifle can give the mount before the player opens at the click.
    core::MagazineFit early;
    auto sample = seen;
    for (unsigned t = 1000; t <= 1140; t += 20) {
        sample.tick = t;
        sample.spare = core::Placed(room, core::Placed(halfway, in_hand));
        auto hand = halfway;
        early.Draw(t, sample, room, right, hand, long_gun, true);
        Check(core::Length(hand.position - halfway.position) <= .5f * core::Length(fitted.position - end.position) + .0001f,
              "an early fit may not draw a half-inserted spare past half the correction");
    }
    auto click = closed;
    early.Draw(1160, sample, room, right, click, long_gun, true);
    Check(core::Length(core::Placed(room, core::Placed(click, in_hand)).position - mounted.position) < .0001f,
          "after a measured approach, the first sample at the stop reaches the real mount");
    // Two delayed weapon samples can arrive almost together just as the palm stops one centimetre higher.
    core::MagazineFit delayed;
    auto low = halfway;
    low.position.y -= .01f;
    sample.spare = core::Placed(room, core::Placed(low, in_hand));
    for (const auto tick : {1000u, 1031u}) {
        sample.tick = tick;
        auto hand = halfway;
        delayed.Draw(tick == 1000 ? 1030 : 1031, sample, room, right, hand, long_gun, true);
    }
    for (unsigned t = 1040; t <= 1240; t += 10) {
        sample.tick = t;
        sample.spare = core::Placed(room, core::Placed(halfway, in_hand));
        auto hand = halfway;
        delayed.Draw(t, sample, room, right, hand, long_gun, true);
    }
    auto settled = closed;
    delayed.Draw(1250, sample, room, right, settled, long_gun, true);
    Check(core::Length(core::Placed(room, core::Placed(settled, in_hand)).position - mounted.position) < .0001f,
          "a one-frame palm pause cannot freeze the preceding joint transform for this pickup");
    const auto part = core::Length(draw(1250, halfway).position - halfway.position);
    Check(std::abs(part - .5f * core::Length(fitted.position - end.position)) < .0001f,
          "the glove gives back the fit as the hand pulls down the guide");
    auto away = closed;
    away.position.y -= .125f;
    Check(core::Length(draw(1260, away).position - away.position) < .0001f, "pull clear without an opening");
    auto twist = closed;
    twist.orientation = core::Multiply(twist.orientation, {0, 1, 0, 0});
    Check(core::Length(draw(1280, twist).position - twist.position) < .0001f, "a reversed spare never gets the correction");
    seen.cycle++;
    seen.spare = core::Placed(room, core::Placed(closed, in_hand));
    seen.mount.orientation = core::Multiply(mounted.orientation, {0, 0, 1, 0});
    for (unsigned t = 1300; t < 1500; t += 20)
        Check(core::Length(draw(t, closed).position - closed.position) < .0001f, "a new pickup cannot inherit a fit or use a reversed joint");
    seen.mount = mounted;
    seen.mount.position.x += 1;
    for (unsigned t = 1500; t < 1700; t += 20)
        Check(core::Length(draw(t, closed).position - closed.position) < .0001f, "ignore an implausible mount");
    auto above = end;
    above.position.z = -.01f;
    seen.mount = core::Placed(room, core::Placed(right, core::Placed(above, in_hand)));
    for (unsigned t = 1700; t < 1900; t += 20)
        Check(core::Length(draw(t, closed).position - closed.position) < .0001f, "the magazine hand cannot cross above the shooting grip");
}

void TwistAtTheStop(bool rifle) {
    for (const auto twist : {core::Quat{0, .70710678f, 0, .70710678f}, core::Quat{0, 1, 0, 0}}) {
        Lift p(rifle);
        // Keep the spare centred. Only its orientation changes, by a quarter or half turn around the insertion axis.
        const auto centre = p.Well() + core::Vec3{0, .002f, 0};
        const auto crossed = centre - core::Rotate(twist, p.Palm());
        Check(!p.Send(crossed, 1, twist), "a twisted spare held at the well does not load");
        const auto blocked = p.reload.Show(*p.hands.grips[0], p.right);
        const auto touch = p.reload.TakeTick();
        Check(blocked.fresh && blocked.fresh->position.y < p.Well().y - .06f && touch.Any() && touch.amplitude < .60f,
              "a sideways or reversed spare stops below the opening with contact feedback only");
        Check(core::Length(p.Hold({0, .002f, 0})) < .001f && p.reload.TakeTick().amplitude >= .60f,
              "straightening the spare earns the seating click");
        Check(!p.Send(crossed, 1, twist) && p.reload.motion().contact && !p.reload.motion().contact->flush,
              "the retention allowance cannot keep a twisted spare flush");
        Check(p.Send(crossed, 0, twist) && p.reload.Seated(p.hands.time), "the usual release assist is still available");
        for (int i = 1; i <= 4; ++i) {
            p.Send(p.hip, 0);
            const auto shown = p.reload.Show(*p.hands.grips[0], p.right);
            Check(shown.fresh.has_value(), "the turning spare remains visible during the release");
            const auto offset = shown.fresh->position - p.Well();
            const bool straight = std::abs(shown.fresh->orientation.w) > .99999f;
            Check(straight || offset.y <= -core::MagazineMotion::Depth(rifle), "untwist below the opening before sliding in");
            if (i == 4) Check(straight && core::Length(offset) < .002f, "assisted insertion finishes on time");
        }

        // Turning both controllers together leaves the same fit, regardless of the world heading.
        const core::Pose turn{twist, {}};
        const auto gun = core::Placed(turn, p.right);
        const auto hand = core::Placed(turn, {p.right.orientation, centre - p.Palm()});
        core::MagazineMotion motion;
        motion.ready = true;
        motion.Guide(rifle, hand, gun);
        Check(motion.contact && motion.contact->flush, "a common rotation preserves alignment");
    }
}

void FastInsertion(bool rifle) {
    for (const float side : {0.f, .060f}) {
        Lift p(rifle);
        p.Hold({side, -.105f, 0});
        p.hands.time += 30;
        const auto at = p.Hold({side, .030f, 0});
        const auto& contact = p.reload.motion().contact;
        Check(contact && p.reload.TakeTick().Any(), "a fast lift cannot skip the opening between samples");
        if (!side) Check(contact->flush && core::Length(at) < .001f, "an aligned push stops flush");
        else Check(!contact->flush && at.y <= -core::MagazineMotion::Depth(rifle), "a fast offset push stays below the gun");
        p.Hold({side, .032f, 0});
        Check(!p.reload.TakeTick().Any(), "a sustained fast push does not repeat the contact pulse");
        p.Hold({side, -.105f, 0});
        Check(!p.reload.motion().contact, "the spare can still be withdrawn");
    }
    // The gun can move across the spare in the same interval. Test the actual crossing, not only the endpoint.
    Lift beside(rifle);
    beside.Hold({.13f, -.105f, 0});
    beside.hands.time += 30;
    Check(beside.Hold({.02f, .030f, 0}).y > .025f && !beside.reload.motion().contact,
          "passing beside the opening from outside cannot pull the palm onto the gun");
    for (const bool lost : {false, true}) {
        Lift stale(rifle);
        stale.Hold({0, -.105f, 0});
        if (lost) {
            stale.hands.grips[0].reset();
            stale.hands.time += 20;
            Check(stale.reload.Wait(stale.hands.time, stale.hands, true), "the closed grip survives a brief loss");
        } else stale.hands.time += 70;
        Check(stale.Hold({0, .030f, 0}).y > .025f && !stale.reload.motion().contact,
              "no crossing inferred through missing tracking or a long frame");
    }
}

void LostContact(bool rifle) {
    for (int side : {0, 1}) {
        Lift p(rifle);
        p.Hold({0, -.05f, 0});
        p.Hold({0, .005f, 0});
        p.hands.grips[side].reset();
        p.hands.time += 20;
        Check(p.reload.Wait(p.hands.time, p.hands, true), "a brief loss preserves the held spare");
        Check(!p.reload.motion().ready && !p.reload.motion().seat, "the lost pose gives no permission to seat");
        p.right.position.x += .08f;
        Check(!p.Send(p.hip, 1), "returning at the hip sends no reload");
        const auto shown = p.reload.Show(*p.hands.grips[0], p.right);
        Check(shown.fresh && core::Length(shown.fresh->position - p.hip - p.Palm()) < .001f, "the recovered hand owns the spare again");
        Check(!p.Send(p.hip, 0) && !p.reload.Carrying(p.hands.time), "opening there cannot use the old contact");
    }
}

void ReleaseBesideTheSlot(bool rifle) {
    Lift p(rifle);
    const auto stop = p.Hold({.06f, -.025f, 0});
    const auto here = p.hands.grips[0]->position;
    Check(p.Send(here, 0), "a release near the gun still uses the existing assist");
    for (int i = 1; i <= 4; ++i) {
        p.Send(p.hip, 0);
        const auto shown = p.reload.Show(*p.hands.grips[0], p.right);
        Check(shown.fresh.has_value(), "the spare is visible during insertion");
        const auto delta = shown.fresh->position - p.Well();
        Check(std::abs(delta.x) < .001f || delta.y <= stop.y + .001f, "centre before entering the gun");
        if (i == 4) Check(core::Length(delta) < .002f, "the assist finishes in the well");
    }
}

void PhysicalRelease(bool rifle) {
    const float depth = core::MagazineMotion::Depth(rifle);
    for (const auto offset : {core::Vec3{.060f, -.025f, 0}, core::Vec3{0, -.025f, 0}, core::Vec3{.110f, -.060f, 0}}) {
        Lift p(rifle, true);
        p.Hold(offset);
        Check(!p.Send(p.hands.grips[0]->position, 0) && !p.reload.motion().seat && !p.reload.Carrying(p.hands.time),
              "in physical mode an offset or partly inserted spare does not load on opening");
    }
    Lift twist(rifle, true);
    const core::Quat reversed{0, 1, 0, 0};
    const auto wrong = twist.Well() - core::Rotate(reversed, twist.Palm());
    twist.Send(wrong, 1, reversed);
    Check(!twist.Send(wrong, 0, reversed) && !twist.reload.motion().seat, "no assisted turn in physical mode");

    Lift tilted(rifle, true);
    const core::Quat pitched{.19f, 0, 0, .9817841f};
    const auto beside = tilted.Well() + core::Vec3{.060f, -.045f, 0} - core::Rotate(pitched, tilted.Palm());
    tilted.Send(beside, 1, pitched);
    const auto blocked = tilted.reload.Show(*tilted.hands.grips[0], tilted.right).fresh;
    const auto corner = core::Rotate(pitched, {0, depth, rifle ? -.036f : -.021f});
    Check(blocked && blocked->position.y + corner.y <= tilted.Well().y, "tilting cannot push a corner through the rim");

    Lift stale(rifle, true);
    stale.Hold({0, -.04f, 0});
    stale.Hold({0, 0, 0});
    stale.hands.time += 90;
    Check(!stale.Send(stale.hands.grips[0]->position, 0), "a stale stop cannot load after a tracking gap");

    Lift immediate(rifle, true);
    immediate.Hold({0, -depth / 2, 0});
    immediate.reload.TakeTick();
    const auto end = immediate.Well() - immediate.Palm();
    Check(immediate.Send(end, 0) && immediate.reload.Seated(immediate.hands.time) && immediate.reload.TakeTick().amplitude >= .60f,
          "the last push and the release can be in the very same sample");
    const auto first = immediate.reload.motion().seat;
    immediate.right.position.x += .06f;
    immediate.Send(immediate.hip, 0);
    const auto shown = immediate.reload.Show(*immediate.hands.grips[0], immediate.right);
    Check(shown.fresh && core::Length(shown.fresh->position - immediate.Well()) < .001f &&
          immediate.reload.motion().seat == first && !immediate.reload.TakeTick().Any(), "one click and retention on the moving gun");

    Lift back(rifle, true);
    back.Hold({0, -depth / 2, 0});
    back.Hold({0, 0, 0});
    back.Hold({0, -.11f, 0});
    Check(!back.Send(back.hands.grips[0]->position, 0), "pulling back invalidates the previous stop immediately");

    Lift missed(rifle, true);
    missed.Hold({.110f, -.110f, 0});
    missed.hands.time += 40;
    missed.Hold({0, .010f, 0});
    Check(!missed.Send(missed.hands.grips[0]->position, 0), "a sideways shortcut past the rim cannot earn a seat");
}

void Glove(bool rifle) {
    Lift p(rifle);
    const auto stop = p.Hold({.06f, -.025f, 0});
    auto drawn = p.hands;
    drawn.magazine = true;
    // Draw after a body turn, in a different space from the controllers.
    const core::Pose turn{{0, .70710678f, 0, .70710678f}, {.3f, .1f, -.5f}};
    for (auto& pose : drawn.grips) pose = core::Placed(turn, *pose);
    const auto original = drawn;
    p.reload.GuideMagazine(drawn);
    const auto expected = core::Placed(turn, {{}, p.Well() + stop - p.Palm()});
    Check(core::Length(drawn.grips[0]->position - expected.position) < .001f, "the game glove and the overlay share the stop after turning");
    Check(core::Length(drawn.grips[1]->position - original.grips[1]->position) == 0, "the firing hand never moves");
    drawn = original;
    drawn.paused = 1;
    p.reload.GuideMagazine(drawn);
    Check(core::Length(drawn.grips[0]->position - original.grips[0]->position) == 0, "no correction on interrupted tracking");
    Check(core::Length(p.Hold({0, .01f, 0})) < .001f, "align after contact");
    p.Hold({0, -.08f, 0});
    const auto loose = p.Hold({0, -.14f, 0});
    Check(std::abs(loose.y + .14f) < .001f && !p.reload.motion().seat, "a closed hand can pull back without loading");
}

}  // namespace

int main() {
    for (const bool rifle : {false, true}) {
        Contact(rifle);
        FastInsertion(rifle);
        TwistAtTheStop(rifle);
        LostContact(rifle);
        ReleaseBesideTheSlot(rifle);
        PhysicalRelease(rifle);
        Glove(rifle);
    }
    NativeSeat(true);
    NativeSeat(false);
    constexpr float kPair = 1 / 28.f;
    const auto before = Held(0), newest = Held(kPair);
    float newest_off = 0, off = 0;
    for (const float part : {1 / 3.f, 2 / 3.f, 1.f}) {
        const auto there = *Held(part * kPair).fresh;
        const auto shown = core::Between(before, newest, part);
        off = std::max(off, core::Length(shown.fresh->position - there.position));
        newest_off = std::max(newest_off, core::Length(newest.fresh->position - there.position));
        Check(std::abs(shown.empty->position.y - Held(part * kPair).empty->position.y) < .003f, "the one that falls goes on falling");
        Check(shown.pickup == 7, "it is the same magazine");
    }
    std::printf("from the glove: %.1f mm at most, and %.1f where the newest pair has it\n", off * 1000, newest_off * 1000);
    Check(off < .001f, "a magazine stays in a quick hand");

    auto other = before;
    other.pickup = 6;
    Check(core::Length(core::Between(other, newest, .5f).fresh->position - newest.fresh->position) == 0, "another magazine is not drawn out into this one");
    other = before;
    other.fresh.reset();
    Check(core::Length(core::Between(other, newest, .5f).fresh->position - newest.fresh->position) == 0, "one that was just taken is where the hand is");
    other = newest;
    other.fresh.reset();
    Check(!core::Between(before, other, .5f).fresh, "one that is gone does not come back");
    return 0;
}
