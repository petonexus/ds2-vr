#include "core/magazines.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace core {
namespace {

// The grip points along -Y with -Z up. Model axes are +Y up, -Z forward.
constexpr Quat kUpright{-.70710678f, 0, 0, .70710678f};

Vec3 InPalm(bool rifle) { return rifle ? Vec3{.026f, .038f, -.008f} : Vec3{.013f, .056f, -.008f}; }

Pose InHand(bool rifle, const Pose& left) {
    const auto palm = Multiply(left.orientation, kUpright);
    return {palm, left.position + Rotate(palm, InPalm(rifle))};
}

Pose Well(bool rifle, const Pose& right) {
    const auto gun = Multiply(right.orientation, kUpright);
    return {gun, right.position + Rotate(gun, rifle ? Vec3{0, -.084f, -.102f} : Vec3{0, -.062f, 0})};
}

}  // namespace

Magazines Between(const Magazines& before, const Magazines& newest, float part) {
    auto out = newest;
    if (before.pickup != newest.pickup) return out;
    const auto go = [part](const std::optional<Pose>& from, std::optional<Pose>& to) {
        if (from && to) to = Pose{Between(from->orientation, to->orientation, part), from->position + (to->position - from->position) * part};
    };
    go(before.fresh, out.fresh);
    go(before.empty, out.empty);
    return out;
}

void MagazineMotion::Guide(bool long_gun, const Pose& left, const Pose& right, bool physical) {
    const bool touching = contact.has_value();
    const bool flush = contact && contact->flush;
    bool entered = contact && contact->entered;
    contact.reset();
    const auto from = std::exchange(approach, std::nullopt);
    if (!ready) return;
    const auto well = Well(long_gun, right), held = InHand(long_gun, left);
    const auto back = Conjugate(well.orientation);
    const auto delta = Rotate(back, held.position - well.position);
    const auto turn = Multiply(back, held.orientation);
    // Approximate the underside around the opening, using the half lengths of the rendered magazines.
    const float depth = Depth(long_gun);
    const float radial = std::hypot(delta.x, delta.z);
    constexpr float radius = .085f;
    if (delta.y < -depth) {
        approach = delta;
        entered = false;
    }
    if (!(radial <= radius && delta.y >= -depth - .010f)) return;
    // A quick lift can pass the entire opening in one update. Test where the centre crossed the rim.
    bool crossed = false;
    if (from && delta.y >= -depth) {
        const auto entry = *from + (delta - *from) * ((-depth - from->y) / (delta.y - from->y));
        const float at = std::hypot(entry.x, entry.z);
        crossed = at <= radius;
        entered = at <= .055f;
    }
    if (!touching && delta.y > .025f && !crossed) return;
    // Cosine of the full relative rotation. A twist can leave the top pointing up while the feed faces backwards.
    const float facing = 2.f * turn.w * turn.w - 1.f;
    const float align = std::clamp((.055f - radial) / .030f, 0.f, 1.f) * std::clamp((facing - .4f) / .4f, 0.f, 1.f);
    // Take up a little slack at full travel. Pulling clear with the hand still closed always gives the spare back.
    if (physical) {
        // A blocked tip may slide along the underside. To start again after a side entry or twist,
        // lower it to the rim before pushing up. A mid-air recenter above it cannot seat the spare.
        if (align < .8f) entered = false;
        else if (delta.y >= -depth && delta.y <= -depth + .012f) entered = true;
    }
    const bool allowed = !physical || entered;
    if (allowed && ((align == 1 && delta.y >= -.001f) || (flush && radial <= .040f && delta.y >= -.018f && facing > .65f))) {
        contact = Contact{Pose{}, true, entered};
        return;
    }
    // Outside the opening the tip stops below the gun. Inside, the first part advances less than the hand.
    const float push = std::clamp(1 + delta.y / depth, 0.f, 1.f);
    const float travel = depth * push * (.45f + .55f * push);
    const float guide = align * std::clamp((delta.y + depth + .010f) / .010f, 0.f, 1.f);
    const float insert = allowed ? std::clamp((guide - .80f) * 5, 0.f, 1.f) : 0.f;
    // Keep all eight corners under the lip while blocked. A tilted box reaches further up than its centre line.
    // Once inside, keep the magazine square to the well, even if the hand tilts against the guide.
    const auto shown = Between(turn, {}, physical && insert > 0 ? 1.f : guide);
    const auto up = Rotate(Conjugate(shown), {0, 1, 0});
    const float height = std::abs(up.x) * (long_gun ? .017f : .013f) + std::abs(up.y) * depth +
                         std::abs(up.z) * (long_gun ? .036f : .021f);
    const float stop = physical ? std::max(depth, height) : depth;
    const Vec3 centre{delta.x * (1 - guide), -stop - .010f * (1 - guide) + travel * insert, delta.z * (1 - guide)};
    contact = Contact{{shown, centre}, false, entered};
}

// Invert the palm offset so the game's glove and its attached magazine stop together, without moving the controller.
Pose MagazineMotion::Contact::DrawGrip(bool long_gun, const Pose& right) const {
    const auto held = Placed(Well(long_gun, right), local);
    return {Multiply(held.orientation, Conjugate(kUpright)), held.position - Rotate(held.orientation, InPalm(long_gun))};
}

Magazines MagazineMotion::Sample(std::uint64_t now, bool long_gun, const Pose& left, const Pose& right) {
    if (!pickup || now < pickup) return {};
    const auto well = Well(long_gun, right);
    Magazines show{pickup, long_gun};
    if (drop && now >= drop && now - drop < 520) {
        // Save the release in tracking space once. Neither later head motion nor the gun pulls the empty along.
        if (!origin) origin = well;
        const float t = float(now - drop) * .001f;
        const Quat roll{0, 0, std::sin(3.2f * t), std::cos(3.2f * t)};
        const Quat pitch{std::sin(1.9f * t), 0, 0, std::cos(1.9f * t)};
        show.empty = Pose{Multiply(origin->orientation, Multiply(roll, pitch)),
            origin->position + Rotate(origin->orientation, {.16f, -.38f, -.08f}) * t + Vec3{0, -4.905f * t * t, 0}};
    }
    if (contact) last = Placed(well, contact->local);
    else if (!seat || !last) last = InHand(long_gun, left);
    if (!seat) show.fresh = last;
    else if (now >= seat && now - seat < 90) {
        // Finish from the last closed grip, even if the hand is already on its way back.
        const float part = std::clamp(float(now - seat) / 85.f, 0.f, 1.f);
        const float t = part * part * (3 - 2 * part);
        // Preserve the original forgiving release. If the tip was blocked, centre it below the gun before sliding it in.
        if (contact && (std::hypot(contact->local.position.x, contact->local.position.z) > .008f ||
                        std::abs(contact->local.orientation.w) < .99999f)) {
            const auto delta = contact->local.position;
            const float side = std::max(0.f, 1 - 2 * t), down = std::min(1.f, 2 - 2 * t);
            show.fresh = Placed(well, {Between({}, contact->local.orientation, side), {delta.x * side, delta.y * down, delta.z * side}});
        } else show.fresh = Pose{Between(last->orientation, well.orientation, t), last->position + (well.position - last->position) * t};
    }
    return show.empty || show.fresh ? show : Magazines{};
}

}  // namespace core
