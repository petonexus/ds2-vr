// The part that a blow hits and the side it comes from, at a body laid out as the game has it. The query is a stand-in: it names
// the parts in the game's order, a refused one leaves the next, and the first that is agreed to is hit.
#include "ds2/fist_touch.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "decima/melee.h"

namespace {

void Check(bool ok, const std::string& failure) {
    if (ok) return;
    std::fprintf(stderr, "fist touch: %s\n", failure.c_str());
    std::exit(1);
}

bool Same(core::Vec3 a, core::Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

using Address = std::uintptr_t;
using Place = std::array<double, 3>;
constexpr decima::MeleeTables kTables{0x1111, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666, 0x7777, 0x8888, 0x9999};

struct Block {
    explicit Block(std::size_t size) : bytes(size) {}
    std::vector<std::byte> bytes;
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
    void Put(std::size_t offset, const auto& value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
    template <class T>
    T Get(std::size_t offset) const {
        T value;
        std::memcpy(&value, bytes.data() + offset, sizeof value);
        return value;
    }
};

// Somebody who stands at (10, 20, 5) and faces the player, who looks along y. The chest comes first in the game's order.
struct Foe {
    Block entity{0x400}, model{0x100}, list;
    std::vector<Place> parts;
    struct Hit { int part; core::Vec3 push; };
    std::vector<Hit> hits;
    std::vector<int> refused;  // parts that the game itself does not agree to
    int asked = 0;
    core::Vec3 sends{};  // instead of the push that the attack was asked with
    double moved = 0;    // the place in the damage is off by so much
    Block* filter = nullptr;  // of the look, where it takes notes
    bool seen = false;        // its notes
    bool mended = true;       // the detour has it take none

    explicit Foe(std::uint64_t handle = 7) : list(0x140 * 8) {
        parts = {{10, 20, 6.3}, {10, 20, 6.0}, {10, 20, 6.65}, {9.75, 20, 6.3}, {10.25, 20, 6.3}, {9.9, 20, 5.5}, {10.1, 20, 5.5}, {10, 20, 5.1}};
        entity.Put(0x320, handle);
        entity.Put(0x10C, core::Vec3{0, -1, 0});
        entity.Put(0xC8, model.at());
        model.Put(0x58, static_cast<std::int32_t>(parts.size()));
        model.Put(0x60, list.at());
        for (std::size_t i = 0; i < parts.size(); ++i) list.Put(i * 0x140 + 0x40, parts[i]);
    }
    static std::uint64_t Agree(void*, void*, void* hit, void* asker) {
        auto& foe = *static_cast<Foe*>(asker);
        ++foe.asked;
        int part = 0;
        std::memcpy(&part, static_cast<std::byte*>(hit) + 0x68, sizeof part);
        for (const int no : foe.refused) if (no == part) return 0;
        return 1;
    }
    // The parts are balls of 12 cm, and the contact is on the side of the ball that is nearest to the fist.
    std::int32_t Query(const Place& at, float radius, core::Vec3 push, decima::HitAsked* ask, void* asker, bool placed = true) {
        // The filter of a glove's blow, as 0xACDB60 has it: he passes once, with all his parts, and not again while it lives.
        if (filter && filter->Get<Address>(0x60) == kTables.once && std::exchange(seen, true)) return 0;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const core::Vec3 to{static_cast<float>(at[0] - parts[i][0]), static_cast<float>(at[1] - parts[i][1]), static_cast<float>(at[2] - parts[i][2])};
            const float away = core::Length(to), skin = std::min(away, .12f);
            if (away > radius + .12f) continue;
            Block hit{0xC0};
            if (core::Length(sends) > 0) push = sends;
            hit.Put(0x10, std::array{push.x, push.y, push.z, push.z});
            hit.Put(0x68, static_cast<std::int32_t>(i));
            const auto on = away > 0 ? to * (skin / away) : core::Vec3{};
            hit.Put(0x98, Place{parts[i][0] + on.x + moved, parts[i][1] + on.y, parts[i][2] + on.z});
            hit.Put(0xB0, static_cast<std::uint8_t>(placed));
            if (!(ask(nullptr, entity.bytes.data(), hit.bytes.data(), asker) & 0xFF)) continue;
            const auto given = hit.Get<std::array<float, 4>>(0x10);
            Check(given[2] == given[3], "the fourth of a push is the third");  // as the game has it
            hits.push_back({static_cast<int>(i), {given[0], given[1], given[2]}});
            return 1;
        }
        return 0;
    }
    std::optional<ds2::FistTouch> Punch(const Place& at, core::Vec3 push, float radius = .20f, bool placed = true) {
        std::optional<ds2::FistTouch> touch;
        const auto count = ds2::HitNearest(at, push, &Agree, this, [&](decima::HitAsked* ask, void* asker) {
            const auto look = [&] { return Query(at, radius, push, ask, asker, placed); };
            return filter && mended ? decima::LookAfresh(filter->bytes.data(), kTables, look) : look();
        }, touch);
        Check(count == static_cast<std::int32_t>(hits.size()), "it says how many were hit");
        return touch;
    }
    float Angle() const { return std::atan2(hits.back().push.x, hits.back().push.y) * 57.2958f; }  // to the player's right, from straight on
};

constexpr core::Vec3 kOn{0, 30, 0};

void Nearest() {
    Foe foe;
    const auto touch = foe.Punch({10, 19.85, 6.53}, kOn);
    Check(touch && touch->part == 2 && foe.hits.size() == 1 && foe.hits[0].part == 2, "a fist at the head hits the head, and not the chest that the game names first");
    Check(std::abs(foe.Angle()) < 3 && std::abs(core::Length(foe.hits[0].push) - 30) < .01f, "one in the middle pushes straight on, as hard as the game does");
    Foe low;
    Check(low.Punch({10, 19.85, 6.08}, kOn)->part == 1, "a low one hits the belly");
    Foe hidden;
    hidden.refused = {2};
    const auto other = hidden.Punch({10, 19.85, 6.5}, kOn);
    Check(other && other->part == 0 && hidden.hits.size() == 1, "where the game does not agree to the nearest part another one counts");
    Foe again;
    again.refused = {0, 1, 2, 3, 4, 5, 6, 7};
    const auto denied = again.Punch({10, 19.85, 6.5}, kOn);
    Check(again.hits.empty() && denied && denied->denied && denied->who == 7, "whom the game does not agree to is not hit, and the log can name him");
    Check(!touch->denied && !other->denied, "but a hit is none of those");
    Foe nowhere;
    nowhere.refused = {0, 1, 2, 3, 4, 5, 6, 7};
    const auto unplaced = nowhere.Punch({10, 19.85, 6.5}, kOn, .20f, false);
    Check(unplaced && unplaced->denied && !unplaced->who, "nor is something that says no place, and the log tells that it was there");
    Foe gone;
    Check(!gone.Punch({10, 18, 6.5}, kOn) && !gone.asked, "with nobody there the game is not asked");
}

void Sides() {
    for (const float side : {-1.f, 1.f}) {
        Foe head, chest;
        Check(head.Punch({10 + side * .10, 19.9, 6.65}, kOn).has_value(), "a cheek is hit");
        Check(-side * head.Angle() > 80 && -side * head.Angle() < 91, "a straight one at one cheek comes from that side: " + std::to_string(head.Angle()));
        const auto touch = chest.Punch({10 + side * .2, 19.9, 6.3}, kOn);
        Check(touch && touch->part == (side < 0 ? 3 : 4) && -side * chest.Angle() > 80, "and one at the ribs too");
        Check(side * *touch->beside > .1f && std::abs(core::Length(chest.hits[0].push) - 30) < .01f, "the log has the side, and the push its strength");
    }
    Foe foe;
    Check(foe.Punch({10.02, 19.85, 6.6}, kOn) && std::abs(foe.Angle()) < 25, "a little off the middle still comes from ahead");
    // Off-centre blows should deflect to opposite sides.
    const auto turned = [](float beside) {
        const auto push = ds2::PushAway(kOn, {beside, -.1f, 0}, .11f);
        return std::atan2(push.x, push.y) * 57.2958f;
    };
    Check(turned(.10f) < -80 && turned(-.13f) > 80, "both blows follow the side they hit: " + std::to_string(turned(.10f)));
    Check(std::abs(turned(0)) < 1 && std::abs(turned(-.01f)) < 12, "and those in the middle from ahead");
    // A hook goes across already.
    Foe hook;
    Check(hook.Punch({10.1, 19.95, 6.65}, {-29, 7, 0}) && hook.Angle() < -70, "a hook from the right pushes to the left");
    // One from below has hardly a level way, and the game measures the side from that alone.
    Foe up;
    Check(up.Punch({10, 19.85, 6.55}, {.5f, 1, 29.9f}) && up.hits[0].push.y > 8 && std::abs(up.Angle()) < 25 && up.hits[0].push.z > 25, "one from below comes from ahead and goes up");
}

// A four-legged machine has more parts than a human and they are farther apart.
void Machine() {
    const auto machine = [](Foe& foe, double lies = 1) {
        constexpr int kParts = 70;
        foe.list = Block{0x140 * kParts};
        foe.parts.clear();
        for (int i = 0; i < kParts; ++i) {
            const double side = i % 2 ? .55 : -.55, along = (i / 2 % 5) * .5, up = (i / 10) * .25 * lies;
            foe.parts.push_back({10 + side, 20 + along, 5.1 + up});
        }
        foe.model.Put(0x58, static_cast<std::int32_t>(foe.parts.size()));
        foe.model.Put(0x60, foe.list.at());
        for (std::size_t i = 0; i < foe.parts.size(); ++i) foe.list.Put(i * 0x140 + 0x40, foe.parts[i]);
    };
    for (const float side : {-1.f, 1.f}) {
        Foe foe;
        machine(foe);
        const auto touch = foe.Punch({10 + side * .5, 19.85, 6.1}, kOn);
        Check(touch && touch->angle && -side * foe.Angle() > 60, "a blow at one flank of a machine comes from that side: " + std::to_string(foe.Angle()));
        Check(touch->body && touch->body->parts == 70 && touch->body->around == 70 && touch->body->tall > 1.4, "and the log says that it is no person");
    }
    Foe lies;
    machine(lies, .2);
    const auto touch = lies.Punch({10.5, 19.85, 5.2}, kOn);
    Check(touch && !touch->angle && touch->body && touch->body->around == 70 && touch->body->tall < .9 && Same(lies.hits[0].push, kOn), "one that lies says why it has no side");
    Foe person;
    Check(!person.Punch({10.1, 19.9, 6.65}, kOn)->body, "a person needs no such word");
}

// Whatever is not as this build has it leaves the blow as the game gives it.
void Unknown() {
    Foe placeless;
    Check(!placeless.Punch({10.1, 19.9, 6.53}, kOn, .20f, false) && placeless.hits.size() == 1 && placeless.hits[0].part == 0 && Same(placeless.hits[0].push, kOn),
          "a contact without a place is the game's own");
    const auto same = [](Foe& foe, const char* what) {
        const auto touch = foe.Punch({10.1, 19.9, 6.65}, kOn);
        Check(touch && !touch->angle && foe.hits.size() == 1 && Same(foe.hits[0].push, kOn), what);
    };
    Foe few, none, wild, lies, turned, other;
    few.model.Put(0x58, 2);
    same(few, "two parts are no body");
    none.model.Put(0x60, Address{0});
    same(none, "nor is one without a list");
    wild.model.Put(0x58, 100000);
    same(wild, "nor one with too many");
    for (std::size_t i = 0; i < lies.parts.size(); ++i) lies.list.Put(i * 0x140 + 0x40, Place{10 + .2 * static_cast<double>(i), 20, 6.6});
    same(lies, "one who lies has no sides");
    turned.entity.Put(0x10C, core::Vec3{0, 3, 0});
    same(turned, "a facing that is none");
    other.sends = {5, 5, 5};
    const auto touch = other.Punch({10.1, 19.9, 6.65}, kOn);
    Check(touch && !touch->angle && Same(other.hits[0].push, other.sends), "a damage that has something else in the place of the push keeps it");
    Foe weak;
    weak.sends = kOn * .5f;
    Check(weak.Punch({10.1, 19.9, 6.65}, kOn)->angle && std::abs(core::Length(weak.hits[0].push) - 15) < .01f, "a weaker one stays as weak");
    Foe away;
    away.moved = 500;
    Check(!away.Punch({10.1, 19.9, 6.53}, kOn) && away.hits.size() == 1 && away.hits[0].part == 0 && Same(away.hits[0].push, kOn), "nor is a place far off read as one of this contact");
}

// The host's fence catches a fault like this one, and no C++ destructor of the mod runs then.
bool Faults(Block& filter) {
    __try {
        decima::LookAfresh(filter.bytes.data(), kTables, [](void*) -> std::int32_t { return RaiseException(0xE0000123, 0, 0, nullptr), 0; }, nullptr);
    } __except (GetExceptionCode() == 0xE0000123 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return true;
    }
    return false;
}

// A glove hit should count when the game has identified the target.
void Glove() {
    const auto noted = [] {
        Block filter{0x70};
        filter.Put(0, kTables.filter);
        filter.Put(0x58, filter.at());
        filter.Put(0x60, kTables.once);
        return filter;
    };
    auto filter = noted();
    Foe before;
    before.filter = &filter, before.mended = false;
    const auto denied = before.Punch({10, 19.85, 6.53}, kOn);
    Check(before.hits.empty() && !before.asked && denied && denied->denied && denied->who == 7, "the look that only asks uses him up, and the log says denied");
    Foe foe;
    foe.filter = &filter;
    const auto touch = foe.Punch({10, 19.85, 6.53}, kOn);
    Check(touch && !touch->denied && touch->part == 2 && foe.hits.size() == 1 && !foe.seen, "the glove hits the part nearest to it, as a bare fist does");
    Check(filter.Get<Address>(0x60) == kTables.once, "and the game's own look has its filter back");
    const auto stays = [&](std::size_t offset, Address value, const char* what) {
        auto other = noted();
        other.Put(offset, value);
        const auto asks = other.Get<Address>(0x60);
        const auto found = decima::LookAfresh(other.bytes.data(), kTables, [&] { return other.Get<Address>(0x60) == asks ? 7 : 0; });
        Check(found == 7 && other.Get<Address>(0x60) == asks, what);
    };
    stays(0, 0x1234, "another filter is left alone");
    stays(0x58, 0x1234, "one whose function is given something else");
    stays(0x60, 0x1234, "and one with a function of its own");
    auto unknown = kTables;
    unknown.filter = unknown.once = 0;
    auto left = noted();
    const auto kept = [&] { return left.Get<Address>(0x60) == kTables.once ? 1 : 0; };
    Check(decima::LookAfresh(left.bytes.data(), unknown, kept) && decima::LookAfresh(nullptr, kTables, kept), "in another build nothing is touched");
    // A look within a look, and a function that the game puts there meanwhile.
    const auto empty = [&] { return left.Get<Address>(0x60) == 0 ? 1 : 0; };
    Check(decima::LookAfresh(left.bytes.data(), kTables, [&] { return decima::LookAfresh(left.bytes.data(), kTables, empty) && empty(); }) && kept(),
          "one inside another leaves it empty for the outer one, which gives it back");
    decima::LookAfresh(left.bytes.data(), kTables, [&] { return left.Put(0x60, Address{0x1234}), 0; });
    Check(left.Get<Address>(0x60) == 0x1234, "what the game wrote there stays");
    // After a fault in the look the fence lets the game make its own, with this filter and in the same update.
    left = noted(), left.Put(0x58, left.at());
    Check(Faults(left) && left.Get<Address>(0x60) == kTables.once, "a fault in the look gives it back too, before the game goes on by itself");
}

}  // namespace

int main() {
    Glove();
    Nearest();
    Sides();
    Machine();
    Unknown();
}
