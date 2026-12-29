// What a sphere attack of the game touches. It asks a function about every contact that its query gives, body part by body
// part, in an order that says nothing. The first one that is not refused is hit, once for each body, and a refused one leaves
// the next part of the same body to be asked about. The damage that belongs to the contact is already made out then.
//
// Somebody who is hit plays his reaction from two values of that damage: the part of his body, which comes from the contact,
// and the level angle between the way he faces and the push. So the push says from which side the blow came.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace decima {

// `hit` is the damage, on the stack of the attack. An answer of 0 in the low byte refuses the contact.
using HitAsked = std::uint64_t(void* attack, void* entity, void* hit, void* asker);

struct Contact {
    std::uint64_t who = 0;       // the game's handle of the body
    std::array<double, 3> at{};  // in the world
    std::int32_t part = -1;      // which of that body's hit locations
};
// Nothing without a place, or for a body that is no longer whole in memory.
std::optional<Contact> ReadContact(const void* entity, const void* hit) noexcept;
// Turns the push that the game sends for this contact from `given`, which the attack was asked with, to `push`, both in the world.
// False, with nothing changed, where the damage does not carry `given`: then this build has it elsewhere.
bool PushContact(void* hit, core::Vec3 given, core::Vec3 push) noexcept;

// How a body stands around one of its contacts.
struct Stance {
    std::array<double, 2> middle;  // of all its parts, seen from above
    double top;                    // the middle of its highest part
    core::Vec3 faces;
    double spread;                 // how far its parts are from the middle on average, seen from above: some .15 m for a person
    bool large;                    // more than a person: no head on top of a chest is meant then
};
// What was read of a body, also of one that has no stance. For the log.
struct BodyRead {
    std::int32_t parts = 0;  // it has
    int around = 0;           // of them at the contact
    double tall = 0;         // metres from the lowest of those to the highest
};
// Nothing for one who lies, or whose parts are not as this build has them.
std::optional<Stance> ReadStance(const void* entity, const Contact& contact, BodyRead* read = nullptr) noexcept;

}  // namespace decima
