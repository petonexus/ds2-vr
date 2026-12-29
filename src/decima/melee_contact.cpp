#include "decima/melee_contact.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

// The damage of one contact.
constexpr std::size_t kPush = 0x10, kPart = 0x68, kAt = 0x98, kHasPlace = 0xB0;
// An entity, its model, and the hit locations of that model with the place of each in the world.
constexpr std::size_t kHandle = 0x320, kForward = 0x10C, kModel = 0xC8, kParts = 0x58, kPartList = 0x60, kPartStride = 0x140, kPartAt = 0x40;
constexpr std::int32_t kMostParts = 192;

bool Finite(const std::array<double, 3>& place) {
    return std::ranges::all_of(place, [](double v) { return std::isfinite(v); });
}

}  // namespace

std::optional<Contact> ReadContact(const void* entity, const void* hit) noexcept {
    const auto damage = reinterpret_cast<Address>(hit);
    Contact contact;
    std::uint8_t placed = 0;
    if (!entity || !hit || !ReadMemory(reinterpret_cast<Address>(entity) + kHandle, contact.who) || !ReadMemory(damage + kHasPlace, placed) ||
        placed != 1 || !ReadMemory(damage + kAt, contact.at) || !ReadMemory(damage + kPart, contact.part) || !Finite(contact.at)) return {};
    return contact;
}

bool PushContact(void* hit, core::Vec3 given, core::Vec3 push) noexcept {
    core::Vec3 there;
    const float whole = core::Length(given);
    if (!hit || !(whole > 0) || !ReadMemory(reinterpret_cast<Address>(hit) + kPush, there)) return false;
    // The game may send it weaker or stronger, but the same way.
    const float share = core::Length(there) / whole;
    if (!(share > 0) || !std::isfinite(share) || !(core::Length(there * (1 / share) - given) <= .01f * whole)) return false;
    push = push * share;
    if (!std::isfinite(core::Length(push))) return false;
    const std::array<float, 4> turned{push.x, push.y, push.z, push.z};  // the game fills the fourth with the third
    std::memcpy(static_cast<std::byte*>(hit) + kPush, turned.data(), sizeof turned);
    return true;
}

std::optional<Stance> ReadStance(const void* entity, const Contact& contact, BodyRead* read) noexcept {
    // A person first, and then a machine on legs. Metres: from the contact to any part of the same body, level and up or down.
    struct Size { std::int32_t most; double reach, tall; };
    constexpr Size kSizes[]{{64, 1.3, 2}, {kMostParts, 3.5, 3.5}};
    constexpr std::int32_t kLeast = 6;
    constexpr double kStands = .9;  // from the feet to the head
    const auto at = reinterpret_cast<Address>(entity);
    Address model = 0, list = 0;
    std::int32_t count = 0;
    Stance stance{};
    if (!entity || !ReadMemory(at + kForward, stance.faces) || !ReadMemory(at + kModel, model) || !model || !ReadMemory(model + kParts, count)) return {};
    if (read) *read = {count};
    if (count < kLeast || count > kMostParts || !ReadMemory(model + kPartList, list) || !list) return {};
    if (!(std::abs(core::Length(stance.faces) - 1) < .05f)) return {};
    std::array<std::array<double, 3>, kMostParts> places;
    for (std::int32_t i = 0; i < count; ++i)
        if (!ReadMemory(list + static_cast<Address>(i) * kPartStride + kPartAt, places[i])) return {};
    for (const auto& size : kSizes) {
        if (count > size.most) continue;
        const auto here = [&](const std::array<double, 3>& place) {
            return Finite(place) && std::hypot(place[0] - contact.at[0], place[1] - contact.at[1]) <= size.reach && std::abs(place[2] - contact.at[2]) <= size.tall;
        };
        std::array<double, 2> sum{};
        double low = INFINITY, high = -INFINITY, away = 0;
        int seen = 0;
        for (std::int32_t i = 0; i < count; ++i) {
            if (!here(places[i])) continue;
            sum[0] += places[i][0], sum[1] += places[i][1];
            low = std::min(low, places[i][2]), high = std::max(high, places[i][2]);
            ++seen;
        }
        if (read) *read = {count, seen, seen ? high - low : 0};
        if (seen < kLeast || seen * 2 < count || high - low < kStands) continue;
        stance.middle = {sum[0] / seen, sum[1] / seen};
        stance.top = high;
        for (std::int32_t i = 0; i < count; ++i)
            if (here(places[i])) away += std::hypot(places[i][0] - stance.middle[0], places[i][1] - stance.middle[1]);
        stance.spread = away / seen;
        stance.large = &size != &kSizes[0];
        return stance;
    }
    return {};
}

}  // namespace decima
