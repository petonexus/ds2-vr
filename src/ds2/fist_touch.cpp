#include "ds2/fist_touch.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ds2 {
namespace {

core::Vec3 From(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return {static_cast<float>(b[0] - a[0]), static_cast<float>(b[1] - a[1]), static_cast<float>(b[2] - a[2])};
}

// Of a blow from below, how much of it goes on level: the game measures the side from that alone.
constexpr float kLevel = .35f;

// One look at one place. The game asks about its contacts one after the other, on this thread.
struct Pass {
    const std::array<double, 3>& at;
    core::Vec3 push;
    decima::HitAsked* asked;
    void* asker;
    const FistAim& aim;
    struct Nearest {
        const void* entity;
        decima::Contact contact;
        float away;
        int parts;
        bool asked;  // the game was asked about this part
    };
    std::array<Nearest, 12> bodies{};
    std::size_t count = 0;
    bool placeless = false;  // something is there that says no place
    bool any = false;        // the first part that is agreed to, as in the game
    std::optional<FistTouch> touch{};

    Nearest* Of(const void* entity) {
        const auto found = std::find_if(bodies.begin(), bodies.begin() + count, [&](const Nearest& body) { return body.entity == entity; });
        return found == bodies.begin() + count ? nullptr : &*found;
    }
    bool Wants(std::uint64_t who) const {
        return (!aim.only || *aim.only == who) && std::ranges::find(aim.spare, who) == aim.spare.end();
    }
};

// A contact whose place cannot be one of a sphere there is read wrongly, and the game's own way goes on for it.
std::optional<decima::Contact> At(const Pass& pass, const void* entity, const void* hit) {
    constexpr float kFar = 1.5f;
    const auto contact = decima::ReadContact(entity, hit);
    return contact && core::Length(From(pass.at, contact->at)) <= kFar ? contact : std::nullopt;
}

// Only finds out what is there. Every contact is refused, so nobody is hit.
std::uint64_t Look(void*, void* entity, void* hit, void* asker) {
    auto& pass = *static_cast<Pass*>(asker);
    const auto contact = At(pass, entity, hit);
    if (!contact) {
        pass.placeless = true;
        return 0;
    }
    if (!pass.Wants(contact->who)) return 0;
    const float away = core::Length(From(pass.at, contact->at));
    if (auto* body = pass.Of(entity)) {
        ++body->parts;
        if (away < body->away) body->contact = *contact, body->away = away;
    } else if (pass.count < pass.bodies.size()) pass.bodies[pass.count++] = {entity, *contact, away, 1, false};
    return 0;
}

// Pushes the body away from the side that was met, and tells where that was.
FistTouch Turn(void* entity, void* hit, const decima::Contact& contact, core::Vec3 push, const std::optional<std::array<double, 3>>& thing) {
    constexpr float kHangs = .90f;  // metres: something of his is no farther from his middle
    FistTouch touch{contact.who, contact.part};
    decima::BodyRead body;
    const auto stance = decima::ReadStance(entity, contact, &body);
    if (!stance || stance->large) touch.body = body;
    if (!stance) return touch;
    constexpr double kHead = .20;  // from the middle of the head down to the neck
    const auto from_middle = [&](const std::array<double, 3>& at) {
        return core::Vec3{static_cast<float>(at[0] - stance->middle[0]), static_cast<float>(at[1] - stance->middle[1]), 0};
    };
    auto met = from_middle(contact.at);
    if (thing && core::Length(from_middle(*thing)) <= kHangs) met = from_middle(*thing);
    auto turned = PushAway(push, met, HalfWidth(*stance, contact.at[2] >= stance->top - kHead));
    const auto& faces = stance->faces;
    const auto from_side = [&](core::Vec3 way) { return std::abs(faces.x * way.y - faces.y * way.x) / std::hypot(way.x, way.y); };
    // A hook comes from his side already, and so does any blow at one who stands turned away: never more from ahead than the fist.
    const float level = std::hypot(push.x, push.y);
    if (level >= kLevel * core::Length(push) && from_side(push) > from_side(turned)) turned = push;
    if (!decima::PushContact(hit, push, turned)) return touch;
    if (level > 0) touch.beside = (met.x * push.y - met.y * push.x) / level;
    touch.below = static_cast<float>(stance->top - contact.at[2]);
    touch.angle = std::atan2(faces.x * turned.y - faces.y * turned.x, faces.x * turned.x + faces.y * turned.y) * 180 / std::numbers::pi_v<float>;
    return touch;
}

std::uint64_t Strike(void* attack, void* entity, void* hit, void* asker) {
    auto& pass = *static_cast<Pass*>(asker);
    const auto contact = At(pass, entity, hit);
    std::optional<FistTouch> touch;
    if (contact ? !pass.Wants(contact->who) : pass.aim.only.has_value()) return 0;
    if (contact) {
        if (auto* body = pass.Of(entity); body && !pass.any) {
            if (body->contact.at != contact->at || body->contact.part != contact->part) return 0;
            body->asked = true;
        }
        touch = Turn(entity, hit, *contact, pass.push, pass.aim.met);
    }
    const auto answer = pass.asked ? pass.asked(attack, entity, hit, pass.asker) : 1;
    if ((answer & 0xFF) && touch && (!pass.touch || pass.touch->Thing())) pass.touch = touch;
    return answer;
}

std::optional<FistTouch> Nearest(const Pass& pass) {
    const auto nearest = std::min_element(pass.bodies.begin(), pass.bodies.begin() + pass.count, [](const auto& a, const auto& b) { return a.away < b.away; });
    if (!pass.count) return {};
    return FistTouch{nearest->contact.who, nearest->contact.part};
}

}  // namespace

float HalfWidth(const decima::Stance& stance, bool head) {
    constexpr float kHead = .07f, kChest = .11f, kPerson = .20f;  // the last: how far a person's parts are from his middle at most
    if (!stance.large) return head ? kHead : kChest;
    return kChest * std::max(1.f, static_cast<float>(stance.spread) / kPerson);
}

core::Vec3 PushAway(core::Vec3 way, core::Vec3 met, float half) {
    // As far as a blow at the edge is turned. Then it comes from his side, and no longer from ahead, also for one who faces the fist.
    constexpr float kMost = 90 * std::numbers::pi_v<float> / 180;
    const float whole = core::Length(way), out = std::hypot(met.x, met.y);
    if (!(whole > 0) || !std::isfinite(whole) || !std::isfinite(out)) return way;
    core::Vec3 ahead{way.x, way.y, 0};
    float level = core::Length(ahead);
    if (level < kLevel * whole) {
        if (out > .01f) ahead = {-met.x, -met.y, 0};  // towards his middle
        else if (!(level > 0)) return way;
    }
    ahead = ahead * (1 / core::Length(ahead));
    level = std::max(level, kLevel * whole);
    const core::Vec3 right{ahead.y, -ahead.x, 0};
    const float turn = kMost * std::clamp((met.x * right.x + met.y * right.y) / half, -1.f, 1.f);
    const auto level_push = (ahead * std::cos(turn) - right * std::sin(turn)) * level;
    return {level_push.x, level_push.y, way.z};
}

std::int32_t HitNearest(const std::array<double, 3>& at, core::Vec3 push, decima::HitAsked* asked, void* asker, const FistQuery& query,
                        std::optional<FistTouch>& touch, const FistAim& aim) {
    Pass pass{at, push, asked, asker, aim};
    query(&Look, &pass);
    if (!pass.count && !pass.placeless) return 0;
    auto hits = query(&Strike, &pass);
    // The nearest part may be out of the game's sight, behind another one of his, or he has moved between the two looks.
    if (!hits && std::any_of(pass.bodies.begin(), pass.bodies.begin() + pass.count, [](const auto& body) { return body.parts > 1 || !body.asked; })) {
        pass.any = true;
        hits += query(&Strike, &pass);
    }
    if (pass.touch) touch = pass.touch;
    else if (!hits) touch = Nearest(pass).value_or(FistTouch{}), touch->denied = true;
    return hits;
}

std::optional<FistTouch> SeeNearest(const std::array<double, 3>& at, const FistQuery& query) {
    const FistAim all;
    Pass pass{at, {}, nullptr, nullptr, all};
    query(&Look, &pass);
    return Nearest(pass);
}

}  // namespace ds2
