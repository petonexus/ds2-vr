// Which part of somebody a blow of the tracked fists hits, and from which side it comes to him.
//
// The game's sphere hits the first part that its query names, and that can be the chest for a fist at the jaw. So the look at
// one place first only asks what is there, and then hits the part nearest to the fist. And a straight blow pushes straight on,
// also at his left cheek, where the game would show one from ahead. So the push goes away from the side that the fist met.
//
// What somebody carries is a target of its own for the game: it has no body, so no side either, and whoever carries it does not
// feel the blow. So a look may be told where the fist met such a thing, and pushes him from there.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>

#include "core/pose.h"
#include "decima/melee_contact.h"

namespace ds2 {

// Where a blow was given. For the log.
struct FistTouch {
    std::uint64_t who = 0;       // the game's handle of whom it hit. Its top byte is the kind
    std::int32_t part = -1;      // the game's hit location
    std::optional<float> beside{};  // metres from his middle, to the right of the blow's own way
    std::optional<float> below{};   // metres below the middle of his highest part
    std::optional<float> angle{};   // degrees from the way he faces to the push, as the game measures it: 180 for one from ahead
    std::optional<decima::BodyRead> body{};  // one that is no person: too large, or not read, and then without an angle
    bool denied = false;  // it was there, and the game did not agree to a hit. Nothing else is known of it then

    // No body at all. What the machines of the headset session S011 have at one side has two parts.
    bool Thing() const { return body && !angle && body->parts < 6; }
    unsigned Kind() const { return static_cast<unsigned>(who >> 56); }  // 3 is cargo
};

// What else one look is told.
struct FistAim {
    std::span<const std::uint64_t> spare{};         // these are not hit: the blow has hit them before, and the game would do it again
    std::optional<std::uint64_t> only{};            // and nobody but this one is
    std::optional<std::array<double, 3>> met{};     // where the fist met something of his, in the world
};

// Half of a head, of a chest, and of whatever has its parts further apart than a person.
float HalfWidth(const decima::Stance& stance, bool head);
// The level part of a push along `way` for a blow that met him at `met`, from his middle: turned away from that side, by as much
// as the fist was off the middle, and as far as it goes at `half` of his width.
core::Vec3 PushAway(core::Vec3 way, core::Vec3 met, float half);

// The game's own look at one place, which asks `asked` about everything there.
using FistQuery = std::function<std::int32_t(decima::HitAsked* asked, void* asker)>;
// Looks around `at` and hits whom `asked` agrees to, each at the part nearest to `at`. Without one that is agreed to there, the
// others count as they do in the game. `push` is the way of the fist times how hard, in the world. `touch` is of a body if one was
// hit, of a thing if nobody else was, and of the nearest that was denied if there was no hit at all.
std::int32_t HitNearest(const std::array<double, 3>& at, core::Vec3 push, decima::HitAsked* asked, void* asker, const FistQuery& query,
                        std::optional<FistTouch>& touch, const FistAim& aim = {});
// Whom it would hit there, the nearest to `at`. The game is not asked, and nobody is hit.
std::optional<FistTouch> SeeNearest(const std::array<double, 3>& at, const FistQuery& query);

}  // namespace ds2
