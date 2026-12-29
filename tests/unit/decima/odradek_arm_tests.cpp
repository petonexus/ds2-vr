// The Odradek's arm in a stand-in for the game's memory: the copy of the flag of first person, down for one call, the direction
// it takes from its parent, turned for one call, and what is drawn of the body it hangs from.
#include "decima/odradek_arm.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

#include "decima/record.h"

namespace {
using namespace decima;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "odradek arm: %s\n", why);
    std::exit(1);
}

void Put(auto& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
std::uintptr_t At(const void* where) { return reinterpret_cast<std::uintptr_t>(where); }

void Parent(auto& arm, const OdradekArmType& type) {
    static std::array<std::byte, 0x100> entity{};
    static int parent = 0, other = 0;
    const auto own = [&] {
        core::Quat q;
        std::memcpy(&q, arm.data() + 0x340, sizeof q);
        return q;
    };
    Put(arm, 0x48, entity.data());
    Put(entity, 0x80, &parent);
    Put(arm, 0x340, core::Quat{0.6f, 0, 0, 0.8f});
    Put(arm, 0xC8, std::uint8_t{0x24});
    auto whole = arm;
    constexpr float kRight = 1.5707964f;
    const auto ahead = core::Rotate(own(), {0, 1, 0});
    {
        const ParentTurned turned(arm.data(), type, &parent, kRight);
        const auto now = core::Rotate(own(), {0, 1, 0});
        Check(core::Length(now - core::Vec3{-ahead.y, ahead.x, ahead.z}) < 1e-5f, "a turn to the left is about the parent's vertical");
        auto rest = arm;
        Put(rest, 0x340, core::Quat{0.6f, 0, 0, 0.8f});
        Check(rest == whole, "and nothing else of the arm changes");
    }
    Check(arm == whole, "the arm's own rotation is back after it, to the bit");

    const auto left_alone = [&](const void* above, float left, const char* why) {
        whole = arm;
        const ParentTurned turned(arm.data(), type, above, left);
        Check(arm == whole, why);
    };
    left_alone(&other, kRight, "the arm of another parent is left alone");
    left_alone(nullptr, kRight, "and of one nobody knows");
    left_alone(&parent, std::numeric_limits<float>::quiet_NaN(), "a direction that is no number turns nothing");
    Put(arm, 0xC8, std::uint8_t{0x44});
    left_alone(&parent, kRight, "nor is an arm turned that goes with its joint");
    Put(arm, 0xC8, std::uint8_t{0x24});
    Put(arm, 0x340, core::Quat{0, 0, 0, 0});
    left_alone(&parent, kRight, "nor one without a rotation of its own");
    Put(arm, 0x340, core::Quat{0.6f, 0, 0, 0.8f});
    Put(arm, 0x48, std::uintptr_t{0});
    left_alone(&parent, kRight, "nor one without an entity");
    Put(arm, 0x48, entity.data());
    Put(arm, 0, At(&entity));
    left_alone(&parent, kRight, "nor an object of another type");
}

void Body() {
    alignas(8) static std::array<std::byte, 0x5800> player{};
    alignas(8) static std::array<std::byte, 0x2200> model{};
    const auto table = At(GetModuleHandleW(nullptr)) + 0x324B8D8;
    Put(player, 0x5720, model.data());
    Put(model, 0, table);
    Put(model, 0x48, player.data());
    Check(BodyDrawn(player.data()), "a body that nothing hides is drawn");
    Put(model, 0x2138, std::uint64_t{0x800});
    Check(BodyDrawn(player.data()), "also when only a request says otherwise, as while the mod draws a rider of the board");
    const auto not_drawn = [&](std::size_t at, std::uint64_t value, const char* why) {
        const auto whole = model;
        Put(model, at, value);
        Check(!BodyDrawn(player.data()), why);
        model = whole;
        Check(BodyDrawn(player.data()), "and is drawn again without it");
    };
    not_drawn(0x2140, 0x800, "a body that is there only as a shadow is not drawn");
    not_drawn(0x5A0, 1ull << 40, "nor one that is hidden");
    not_drawn(0, table + 8, "an object of another type says nothing");
    not_drawn(0x48, At(model.data()), "nor the part of another body");
    not_drawn(0, 0, "nor one that is gone");
    Put(player, 0x5720, std::uintptr_t{0});
    Check(!BodyDrawn(player.data()) && !BodyDrawn(nullptr), "without that part, or a player, nothing is known");
}

// The mover multiplies its offset with the joint: the arm's place is the shift along the joint's axes, from the joint.
void Hangs(auto& arm, OdradekArmType type) {
    static Record record{};
    record.kind = 4;
    record.size = 0x280;
    alignas(8) static std::array<std::uint8_t, 8> method{0x48, 0x8D, 0x05, 0, 0, 0, 0, 0xC3};
    const auto reach = static_cast<std::int32_t>(At(&record) - (At(method.data()) + 7));
    std::memcpy(method.data() + 3, &reach, sizeof reach);
    static std::uintptr_t table[2]{At(method.data()), 0};
    alignas(8) static std::array<std::byte, 0x280> mover{};
    alignas(8) static std::array<std::byte, 0x140> entity{}, end{}, sensor{};
    type.mover = At(&record);
    Put(arm, 0, type.table);
    Put(mover, 0, At(table));
    Put(entity, 0xC0, mover.data());
    Put(sensor, 0x48, end.data());
    Put(arm, 0x48, entity.data());
    Put(arm, 0xF8, sensor.data());

    using Axes = std::array<core::Vec3, 3>;
    const auto turned = [](core::Quat q) { return Axes{core::Rotate(q, {1, 0, 0}), core::Rotate(q, {0, 1, 0}), core::Rotate(q, {0, 0, 1})}; };
    const auto along = [](const Axes& axes, core::Vec3 v) { return axes[0] * v.x + axes[1] * v.y + axes[2] * v.z; };
    const auto joint = turned({.5f, .5f, -.5f, .5f}), own = turned({0, .6f, 0, .8f});
    const auto offset = [&](core::Vec3 place) {
        for (std::size_t row = 0; row < 3; ++row) Put(mover, 0x60 + 0x10 * row, own[row]);
        Put(mover, 0x90, place);
        Put(mover, 0x9C, 1.f);
    };
    const auto stand = [&](std::array<std::byte, 0x140>& who, std::array<double, 3> at) {
        Put(who, 0xE8, at);
        for (std::size_t row = 0; row < 3; ++row) Put(who, 0x100 + 0xC * row, along(joint, own[row]));
    };
    const std::array<double, 3> spot{1234.5, -987.25, 55.5};
    stand(entity, {1234, -987, 55});
    stand(end, spot);
    offset({});
    const auto plain = OdradekHang::Read(arm.data(), type);
    Check(plain && plain->sensor() == spot && core::Length(plain->shift()) == 0, "an arm that hangs from its joint, and where its sensor is");
    const core::Vec3 back{-.3f, .2f, .1f};
    Put(mover, 0xA0, std::uint8_t{1});
    plain->Shift(back);
    core::Vec3 place;
    std::memcpy(&place, mover.data() + 0x90, sizeof place);
    Check(core::Length(along(joint, place) - back) < 1e-5f && mover[0xA0] == std::byte{0}, "is moved so spot in the world, and its offset counts");
    const auto moved = OdradekHang::Read(arm.data(), type);
    Check(moved && core::Length(moved->shift() - back) < 1e-5f, "which is read again as the same");
    auto whole = mover;
    plain->Shift({std::numeric_limits<float>::quiet_NaN(), 0, 0});
    Check(mover == whole, "a shift that is no number moves nothing");

    const auto unknown = [&](const char* why) { Check(!OdradekHang::Read(arm.data(), type), why); };
    Put(mover, 0, At(&entity));
    unknown("a mover of another type is left alone");
    mover = whole;
    Put(mover, 0x60, core::Vec3{2, 0, 0});
    unknown("and one whose offset is no turn");
    mover = whole;
    Put(arm, 0xF8, std::uintptr_t{0});
    unknown("and an arm without a sensor");
    Put(arm, 0xF8, sensor.data());
    type.mover = 0;
    unknown("and one of a game where the mover is not known");
    type.mover = At(&record);
    Check(OdradekHang::Read(arm.data(), type).has_value(), "the arm is as before");

    // What the game has the sensor look at.
    const auto ahead = along(joint, own[1]), up = along(joint, own[2]);
    const auto look = [&](core::Vec3 way) {
        Put(arm, 0x280, std::array{spot[0] + way.x, spot[1] + way.y, spot[2] + way.z});
        return ReadOdradekArm(arm.data(), type);
    };
    Put(arm, 0xC8, std::uint8_t{0x24});
    Check(!look(ahead * 9)->aims && !look(ahead * 9)->off, "a sensor that is to look at nothing misses nothing");
    Put(arm, 0xC8, std::uint8_t{0x84});
    Check(look(ahead * 9)->aims && *look(ahead * 9)->off < .1f, "one that looks at its target");
    Check(std::abs(*look(ahead * 5 + up * 5)->off - 45) < .1f, "and one that looks half a right angle past it");
}

}  // namespace

int main() {
    // The type's own record, and a table whose first method is `lea rax, [record]; ret`, as the game's are.
    static Record record{};
    record.kind = 4;
    record.size = 0x420;
    alignas(8) static std::array<std::uint8_t, 8> method{0x48, 0x8D, 0x05, 0, 0, 0, 0, 0xC3};
    const auto reach = static_cast<std::int32_t>(At(&record) - (At(method.data()) + 7));
    std::memcpy(method.data() + 3, &reach, sizeof reach);
    static std::uintptr_t table[2]{At(method.data()), 0};
    const OdradekArmType type{At(table), At(&record)};

    alignas(8) static std::array<std::byte, 0x420> arm{}, sensor{};
    const auto flag = [&] { return std::to_integer<int>(arm[0x417]); };
    int entity = 0, end = 0;
    Put(arm, 0, At(table));
    Put(arm, 0x48, &entity);
    Put(arm, 0x9C, std::int32_t{0x57});
    Put(arm, 0xF8, sensor.data());
    Put(sensor, 0x48, &end);
    Put(arm, 0x413, std::uint8_t{3});
    Put(arm, 0x417, std::uint8_t{1});
    Put(arm, 0x418, std::uint8_t{9});
    const auto whole = arm;
    {
        const FirstPersonAside aside(arm.data(), type);
        Check(aside && flag() == 0, "the copy of the flag is down while the arm is placed");
        auto now = arm;
        Put(now, 0x417, std::uint8_t{1});
        Check(now == whole, "and nothing else of the arm changes");
    }
    Check(arm == whole, "the flag is back after it, for whoever reads it next");

    Put(arm, 0x417, std::uint8_t{0});
    {
        const FirstPersonAside aside(arm.data(), type);
        Check(!aside && flag() == 0, "outside first person there is nothing to put down");
    }
    Check(flag() == 0, "nor to put back");
    Put(arm, 0x417, std::uint8_t{1});

    auto state = ReadOdradekArm(arm.data(), type);
    Check(state && !state->at_camera && state->first_person && state->animation == 0x57 && state->arm == &entity && state->sensor == &end,
          "the arm says its animation, its entity and that of the sensor at its end");
    Put(arm, 0x416, std::uint8_t{1});
    Put(arm, 0xF8, std::uintptr_t{0});
    state = ReadOdradekArm(arm.data(), type);
    Check(state && state->at_camera && !state->sensor, "that it hangs from the camera, and that it has no sensor");

    const auto refused = [&](const char* why) {
        const FirstPersonAside aside(arm.data(), type);
        Check(!aside && flag() == 1 && !ReadOdradekArm(arm.data(), type), why);
    };
    Put(arm, 0, At(table) + 8);
    refused("an object that begins with another table is left alone");
    Put(arm, 0, At(table));
    record.size = 0x418;
    refused("and one whose type has another size");
    record.size = 0x420;
    method[0] = 0x49;
    refused("and one whose table does not lead to its record");
    method[0] = 0x48;
    Check(FirstPersonAside(arm.data(), type) && ReadOdradekArm(arm.data(), type), "the stand-in is an arm again once its type is right");
    Check(!FirstPersonAside(nullptr, type) && !ReadOdradekArm(nullptr, type), "nothing at all is no arm");
    Check(!FirstPersonAside(arm.data(), GameOdradekArm()), "outside the game there is no such type");

    Put(arm, 0xC8, std::uint8_t{0x64});
    state = ReadOdradekArm(arm.data(), type);
    Check(state && state->to_parent && state->turned, "the arm says that it has turned to where its parent faces");
    Parent(arm, type);
    Hangs(arm, type);
    Body();
    std::puts("odradek arm: all passed");
}
