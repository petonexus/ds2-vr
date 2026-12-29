#include "core/magazines.h"

#include <algorithm>

namespace core {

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

Magazines MagazineMotion::Sample(std::uint64_t now, bool long_gun, const Pose& left, const Pose& right) {
    if (!pickup || now < pickup) return {};
    // The grip points along -Y with -Z up. Model axes are +Y up, -Z forward.
    constexpr Quat upright{-.70710678f, 0, 0, .70710678f};
    const auto gun = Multiply(right.orientation, upright);
    const Pose well{gun, right.position + Rotate(gun, {0, long_gun ? -.084f : -.062f, long_gun ? -.102f : 0})};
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
    if (!seat || !last) {
        const auto palm = Multiply(left.orientation, upright);
        // It is drawn over the hand, so a small one stands with its base inside the fist and comes out past the thumb.
        last = Pose{palm, left.position + Rotate(palm, long_gun ? Vec3{.026f, .038f, -.008f} : Vec3{.013f, .056f, -.008f})};
    }
    if (!seat) show.fresh = last;
    else if (now >= seat && now - seat < 90) {
        // Finish from the last closed grip, even if the hand is already on its way back.
        const float part = std::clamp(float(now - seat) / 85.f, 0.f, 1.f);
        const float t = part * part * (3 - 2 * part);
        show.fresh = Pose{Between(last->orientation, well.orientation, t), last->position + (well.position - last->position) * t};
    }
    return show.empty || show.fresh ? show : Magazines{};
}

}  // namespace core
