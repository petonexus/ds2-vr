#include "decima/gun_ammo.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using Address = std::uintptr_t;

void Check(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "gun ammo: %s\n", message);
    std::exit(1);
}

template <std::size_t N>
struct Object {
    std::array<std::byte, N> bytes{};
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
    void Put(std::size_t offset, auto value) {
        Check(offset <= N && sizeof value <= N - offset, "field lies within the object");
        std::memcpy(bytes.data() + offset, &value, sizeof value);
    }
};

struct Fixture {
    decima::GunTables guns{11, 12};
    decima::GunAmmoTables types{21, 22, 23, {31, 32, 33, 34}};
    Object<0x5658 + 8> player;
    Object<0x73A0 + 8> controller;
    Object<0x110> parent;
    Object<0x150> attack;
    Object<0x21C8> weapon;
    Object<0x630> behavior;
    Object<0x10> ammo_mode;
    Object<0x156> parameters;
    Object<0x3E0> magazine;

    Fixture() {
        player.Put(0x5658, controller.at());
        controller.Put(0, guns.controller);
        controller.Put(0x73A0, parent.at());
        parent.Put(0x108, attack.at());
        attack.Put(0, guns.attack);
        attack.Put(0x118, std::uint8_t{8});
        attack.Put(0x148, weapon.at() + 0x20);
        weapon.Put(0, types.weapon);
        weapon.Put(0x2188, std::uint16_t{43});
        weapon.Put(0x21C0, behavior.at());
        behavior.Put(0, types.behaviors[0]);
        behavior.Put(0x50, weapon.at());
        behavior.Put(0x550, magazine.at() + 0x20);
        behavior.Put(0x590, std::uint32_t{1});
        behavior.Put(0x5B0, ammo_mode.at());
        behavior.Put(0x624, std::uint32_t{3});
        behavior.Put(0x628, std::uint32_t{41});
        ammo_mode.Put(8, parameters.at());
        parameters.Put(0, types.parameters);
        parameters.Put(0xD8, std::uint32_t{18});
        magazine.Put(0, types.magazine);
        magazine.Put(0x3D0, weapon.at());
        magazine.Put(0x3D8, behavior.at());
    }

    std::optional<decima::GunAmmo> Read() const { return decima::ReadGunAmmo(player.at(), guns, types); }
};

void LoadsTheGunInTheHand() {
    Fixture f;
    Object<83 * 8> rifle, launcher, other;  // the tables of three behaviours
    for (auto* table : {&rifle, &launcher}) table->Put(81 * 8, Address{41}), table->Put(82 * 8, Address{42});
    other.Put(81 * 8, Address{41}), other.Put(82 * 8, Address{43});
    f.types.behaviors[0] = rifle.at();
    const auto load = [&](std::uint16_t model) { return decima::LoadGun(f.player.at(), f.guns, f.types, model, f.weapon.at()); };
    const auto rounds = [&] { std::array<std::uint32_t, 2> two; std::memcpy(two.data(), f.behavior.bytes.data() + 0x624, 8); return two; };
    f.behavior.Put(0, other.at());
    Check(!load(43) && rounds()[0] == 3, "a weapon that counts otherwise is not written to");
    const auto shown = [&] { return decima::ReadGunRounds(f.player.at(), f.guns, f.types); };
    Check(!shown(), "nor are its rounds shown");
    f.behavior.Put(0, launcher.at());
    const auto of_launcher = shown();
    Check(of_launcher && of_launcher->loaded == 3 && of_launcher->reserve == 41 && of_launcher->capacity == 18, "a launcher's rounds are read for the wrist");
    Check(!f.Read(), "and it has no magazine for a hand");
    Check(!load(44) && rounds()[0] == 3, "another gun is left as it is");
    Check(load(43) == 18u && rounds()[0] == 18 && rounds()[1] == 41, "a launcher is filled with what it holds, and its reserve stays");
    std::uint32_t stored = 0;
    std::memcpy(&stored, f.behavior.bytes.data() + 0x2F8, sizeof stored);
    Check(stored == 18, "and so is the count that the game copies from when the weapon comes into the hand");
}

void ReserveForANewTrialGun() {
    Fixture f;
    Object<83 * 8> rifle;
    rifle.Put(81 * 8, Address{41});
    rifle.Put(82 * 8, Address{42});
    f.types.behaviors[0] = rifle.at();
    f.behavior.Put(0, rifle.at());
    f.attack.Put(0x118, std::uint8_t{2});
    f.weapon.Put(0x2188, std::uint16_t{19});
    f.behavior.Put(0x590, std::uint32_t{0});
    alignas(8) Object<0x204> reserves;
    f.behavior.Put(0x2F0, std::int32_t{2});
    f.behavior.Put(0x68 + 2 * 0x28 + 2, std::uint8_t{13});
    f.behavior.Put(0x300, reserves.at());
    reserves.Put(0x200, std::int32_t{2});
    reserves.Put(0, std::uint8_t{17});
    reserves.Put(4, std::uint32_t{81});
    reserves.Put(8, std::uint8_t{13});
    const auto empty = [&] {
        for (auto offset : {0x2F8, 0x624, 0x628}) f.behavior.Put(offset, std::uint32_t{0});
        reserves.Put(12, std::uint32_t{0});
    };
    const auto spare = [&](std::size_t offset = 12) {
        std::uint32_t count;
        std::memcpy(&count, reserves.bytes.data() + offset, sizeof count);
        return count;
    };
    const auto load = [&] { return decima::LoadGun(f.player.at(), f.guns, f.types, 19, f.weapon.at(), true); };
    empty();
    Check(!decima::LoadGun(f.player.at(), f.guns, f.types, 19, f.controller.at(), true) && !f.Read()->loaded && !f.Read()->reserve,
          "a different copy of the same model receives no ammunition");
    f.attack.Put(0x118, std::uint8_t{1});
    Check(load() && spare() == 3 && f.Read()->loaded == 18 && f.Read()->reserve == 3,
          "seed both stored counts during the draw before an empty gun drops its magazine");
    std::uint32_t saved_rounds = 0;
    std::memcpy(&saved_rounds, f.behavior.bytes.data() + 0x2F8, sizeof saved_rounds);
    f.behavior.Put(0x624, saved_rounds);
    f.behavior.Put(0x628, spare());
    Check(!load() && f.Read()->loaded == 18 && f.Read()->reserve == 3,
          "a refresh after drawing cannot cause a second stock transfer");
    f.attack.Put(0x118, std::uint8_t{2});
    empty();
    Check(load() && f.Read()->loaded == 18 && f.Read()->reserve == 3, "a newly made reload trial gun has stock for both reloads");
    Check(spare() == 3 && spare(4) == 81, "the game still sees the test rounds when it refreshes from its tagged inventory");
    Check(!load() && spare() == 3, "the same trade cannot top itself up");
    empty();
    reserves.Put(12, std::uint32_t{9});
    Check(!load() && spare() == 9 && !f.Read()->loaded && !f.Read()->reserve, "an existing tagged reserve cannot be touched");
    empty();
    for (auto tag : {13, 18}) {
        reserves.Put(tag == 13 ? 0 : 8, static_cast<std::uint8_t>(tag));
        Check(!load() && !spare() && spare(4) == 81 && !f.Read()->loaded, "a missing or ambiguous reserve fails before any fill");
        reserves.Put(0, std::uint8_t{17});
        reserves.Put(8, std::uint8_t{13});
    }
    for (auto count : {-1, 0, 1, 65}) {
        reserves.Put(0x200, static_cast<std::int32_t>(count));
        Check(!load() && !spare() && !f.Read()->loaded, "reject an invalid reserve range or a match past its end");
    }
    reserves.Put(0x200, std::int32_t{2});
    f.behavior.Put(0x300, Address{0});
    Check(!load() && !f.Read()->loaded, "no stock without a readable inventory");
    f.behavior.Put(0x300, reserves.at());
    f.behavior.Put(0x2F0, std::int32_t{-1});
    Check(!load() && !f.Read()->loaded, "an unknown active mode has no reserve");
    f.behavior.Put(0x2F0, std::int32_t{2});
    empty();
    Check(decima::LoadGun(f.player.at(), f.guns, f.types, 19, f.weapon.at()) && !f.Read()->reserve && !spare(),
          "ordinary trials leave the reserve alone");
    empty();
    f.behavior.Put(0x628, std::uint32_t{1});
    Check(!load() && f.Read()->reserve == 1 && !f.Read()->loaded, "never change a weapon with an existing reserve");
    empty();
    f.attack.Put(0x118, std::uint8_t{8});
    Check(!load() && !f.Read()->reserve && !f.Read()->loaded, "no stock while a reload is running");
    f.attack.Put(0x118, std::uint8_t{2});
    empty();
    f.behavior.Put(0x590, std::uint32_t{1});
    Check(!load() && !f.Read()->reserve && !f.Read()->loaded, "no stock with loose pieces");
    f.behavior.Put(0x590, std::uint32_t{0});
    for (auto offset : {0x2F8, 0x624}) {
        empty();
        f.behavior.Put(offset, std::uint32_t{1});
        Check(!load() && !f.Read()->reserve && f.Read()->loaded == (offset == 0x624 ? 1u : 0u), "leave existing ammunition alone");
    }
    for (auto offset : {0x154, 0x155}) {
        empty();
        f.parameters.Put(offset, std::uint8_t{1});
        Check(!load() && !f.Read()->reserve && !f.Read()->loaded, "infinite modes are not test stock");
        f.parameters.Put(offset, std::uint8_t{0});
    }
    empty();
    f.weapon.Put(0x2188, std::uint16_t{22});
    Check(!load() && !f.Read()->reserve && !f.Read()->loaded, "a different model cannot receive test ammunition");
}

void ReadsNativeCountsAndPartSlots() {
    Fixture f;
    auto sample = f.Read();
    Check(sample && sample->id == 43 && sample->state == 8 && sample->loaded == 3 && sample->reserve == 41 &&
          sample->capacity == 18 && sample->consumes_rounds && sample->consumes_reserve,
          "read the actual counts of the selected native behavior");
    Object<0x10> another_mode;
    another_mode.Put(8, f.parameters.at());
    f.behavior.Put(0x5B0, another_mode.at());
    Check(f.Read() && f.Read() != sample, "a different ammunition mode remains distinct even at identical counts");
    f.behavior.Put(0x5B0, f.ammo_mode.at());
    Check(f.Read() == sample, "the same ammunition mode and parameters restore the original reading");
    Check(sample->magazine_count == 1u && sample->magazine[0] == true && sample->magazine[1] == false,
          "one active native slot has a positively owned piece");
    f.behavior.Put(0x590, std::uint32_t{0});
    sample = f.Read();
    Check(sample && sample->magazine_count == 0u && sample->magazine[0] == false && sample->magazine[1] == false,
          "zero active slots are known even with a stale handle still in their storage");
    f.behavior.Put(0x624, std::uint32_t{0});
    f.behavior.Put(0x628, std::uint32_t{0});
    f.parameters.Put(0x155, std::uint8_t{1});
    sample = f.Read();
    Check(sample && !sample->loaded && !sample->reserve && sample->consumes_rounds && !sample->consumes_reserve,
          "reported zero is distinct from a failed read and the native exemption is explicit");
}

void UnknownOwnerAndBoundsAreRejected() {
    Fixture f;
    f.behavior.Put(0x50, f.player.at());
    Check(!f.Read(), "a different entity cannot supply the selected weapon's ammunition");
    f.behavior.Put(0x50, f.weapon.at());
    f.behavior.Put(0, Address{99});
    Check(!f.Read(), "no offsets are read on an unknown behavior table");
    f.behavior.Put(0, f.types.behaviors[1]);
    f.behavior.Put(0x624, std::uint32_t{19});
    Check(!f.Read(), "an inconsistent loaded count is unavailable");
    f.behavior.Put(0x624, std::uint32_t{18});
    f.magazine.Put(0x3D8, f.controller.at());
    const auto sample = f.Read();
    Check(sample && !sample->magazine[0] && sample->magazine[1] == false, "a piece of another behavior is unknown even with the same weapon owner");
    f.attack.Put(0x118, std::uint8_t{0});
    Check(!f.Read(), "an inactive attack carries no current weapon sample");
}

}  // namespace

int main() {
    LoadsTheGunInTheHand();
    ReserveForANewTrialGun();
    ReadsNativeCountsAndPartSlots();
    UnknownOwnerAndBoundsAreRejected();
}
