// A truck and a motorcycle beside the player, in made-up memory laid out as in DS2.exe 1.10.89.0: which vehicle the pad's list names,
// where its bed is, the count of all pieces, and the release of a held box onto it.
#include "decima/vehicle_cargo.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <vector>

namespace {

using namespace decima;
using Block = std::vector<unsigned char>;
using Address = std::uintptr_t;
Address At(const Block& b) { return reinterpret_cast<Address>(b.data()); }
void Put(Block& b, std::size_t at, auto value) { std::memcpy(b.data() + at, &value, sizeof value); }
template <typename T>
T Get(const Block& b, std::size_t at) {
    T value;
    std::memcpy(&value, b.data() + at, sizeof value);
    return value;
}
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "vehicle cargo: %s\n", why);
    std::exit(1);
}

constexpr VehicleTables kTables{0xA010, 0xB020, 0xC030, 0xD040, 0xE050, {0xF060, 0xF170}};
constexpr HandTables kHands{100, 200, 300};
constexpr std::uint64_t kHeld = (1ull << 62) + 5, kFirst = kHeld + 1, kSecond = kHeld + 2, kOnBack = kHeld + 3;

// A slot with one stack of pieces.
struct Slot {
    Block entries = Block(8), entry = Block(0x118), items = Block(8 * 8);
    std::vector<std::unique_ptr<Block>> pieces;
    void Fill(Block& owner, std::size_t at, std::initializer_list<std::uint64_t> ids) {
        const auto slot = At(owner) + at;
        pieces.clear();
        for (const auto id : ids) {
            auto& piece = *pieces.emplace_back(std::make_unique<Block>(0xA8));
            Put(piece, 0x18, id);
            Put(piece, 0x98, slot);
            Put(items, 8 * (pieces.size() - 1), At(piece));
        }
        const auto count = static_cast<std::uint16_t>(ids.size());
        Put(entries, 0, At(entry));
        Put(entry, 0x108, static_cast<std::int32_t>(count));
        Put(entry, 0x110, At(items));
        Put(owner, at + 0x10, static_cast<std::int32_t>(count != 0));
        Put(owner, at + 0x18, At(entries));
        Put(owner, at + 0x20, count);
        Put(owner, at + 0x24, count);
    }
};

struct Vehicle {
    Block entity = Block(0x14A0), component = Block(0x1B0), load = Block(0x60), slots = Block(2 * 0x1D0), record = Block(0xB0);
    Block model = Block(0x3E0), skeleton = Block(0xA0), joints = Block(2 * 0x20), pose = Block(2 * 0x30), places = Block(4 * 0x60);
    Slot bed;
    Vehicle(bool motorcycle, std::array<double, 3> at) {
        Put(entity, 0, kTables.vehicles[motorcycle]);
        Put(entity, 0xE8, at);
        Put(entity, 0x100, std::array{0.f, 1.f, 0.f, -1.f, 0.f, 0.f, 0.f, 0.f, 1.f});  // its right is the world's y: it looks along -x
        Put(entity, 0xC8, At(model));
        Put(entity, 0x5F8, At(component));
        Put(component, 0, kTables.carrier);
        Put(component, 0x48, At(entity));
        Put(component, 0x50, At(load));
        Put(load, 0x10, static_cast<unsigned char>(motorcycle ? 5 : 6));
        Put(load, 0x28, 2);
        Put(load, 0x30, At(slots));
        Put(slots, 0, std::uint8_t{3});  // another slot comes first
        for (const std::size_t one : {0x0, 0x1D0}) Put(slots, one + 0x08, At(load));
        Put(slots, 0x1D0 + 0xB0, 4);
        Put(slots, 0x1D0 + 0xB8, At(places));
        bed.Fill(slots, 0x1D0, {kFirst, kSecond});
        Put(record, 0x8, std::uint64_t{0x77});
        Put(record, 0xA0, At(entity));
        Put(model, 0, kTables.model);
        Put(model, 0x48, At(entity));
        Put(model, 0xF0, At(skeleton));
        Put(model, 0x110, At(pose));
        Put(model, 0x118, At(pose) + pose.size());
        Put(skeleton, 0, kTables.skeleton);
        Put(skeleton, 0x30, 2);
        Put(skeleton, 0x34, 2);
        Put(skeleton, 0x38, At(joints));
        for (int joint = 0; joint < 2; ++joint) {
            Put(joints, joint * 0x20, static_cast<std::uint64_t>(joint) + 1);
            Put(joints, joint * 0x20 + 0x1C, std::int16_t{-1});
            Put(pose, joint * 0x30, std::array{1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, -2.f * static_cast<float>(joint), 0.f, 0.f, 1.f, 1.f});
        }
        // Two places at the second joint, 2 m behind the middle and 1 m up, and two given in the model itself.
        const float across[]{-.7f, .7f, -.7f, .7f}, along[]{-.4f, -.4f, -.3f, -.3f};
        for (int i = 0; i < 4; ++i) {
            const bool joint = i < 2;
            if (joint) Put(places, i * 0x60 + 0x10, std::uint64_t{2});
            Put(places, i * 0x60 + 0x20 + 48, std::array{across[i], along[i], joint ? 0.f : 1.f, 1.f});
        }
    }
    Address slot() const { return At(slots) + 0x1D0; }
};

struct Player {
    Block player = Block(0x57C0), pad = Block(0x25120), parameters = Block(0x7080), controller = Block(0x7550);
    Block carrier = Block(0x60), carried = Block(0x60), slots = Block(3 * 0x1D0), holding = Block(0x140);
    std::array<Slot, 3> load;
    explicit Player(std::initializer_list<const Vehicle*> beside) {
        Put(player, 0x56E0, At(pad));
        Put(player, 0x5658, At(controller));
        Put(player, 0x56C8, At(parameters));
        Put(player, 0x56D8, At(carrier));
        Put(controller, 0, kHands.controller);
        Put(controller, 0x7548, 1);
        Put(parameters, 0, kHands.parameters);
        Put(carrier, 0, kHands.carrier);
        Put(carrier, 0x50, At(carried));
        Put(carried, 0x28, 3);
        Put(carried, 0x30, At(slots));
        Put(slots, 0, HandSlotKind(1));
        Put(slots, 0x1D0, HandSlotKind(0));
        Put(slots, 2 * 0x1D0, kBackSlot);
        load[0].Fill(slots, 0, {kHeld});
        load[1].Fill(slots, 0x1D0, {});
        load[2].Fill(slots, 2 * 0x1D0, {kOnBack});
        Flag(207, true);  // the right hand holds
        Put(holding, 0x28, At(player));
        Put(holding, 0x70, std::uint8_t{1});
        Put(holding, 0xD0, kHeld);
        Put(pad, 0, kTables.pad);
        Put(pad, 0x50, kTables.listed);
        std::uint32_t count = 0;
        for (const auto* vehicle : beside) Put(pad, 0x60 + 8 * count++, At(vehicle->record));
        Put(pad, 0x1E0, count);
    }
    void Flag(unsigned number, bool on) {
        const std::size_t at = 0x5D0 + number / 32 * 4;
        const auto word = Get<std::uint32_t>(parameters, at), bit = 1u << number % 32;
        Put(parameters, at, on ? word | bit : word & ~bit);
    }
    auto Near() const { return ReadVehiclesNear(At(player), kTables); }
};

bool Close(core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < .001f; }

void Finds() {
    Vehicle truck(false, {10, 20, 5}), motorcycle(true, {12, 20, 5});
    Player he({&truck, &motorcycle});
    const auto found = he.Near();
    Check(found && found->count == 2, "both vehicles of the pad's list");
    const auto &first = found->all[0], &second = found->all[1];
    Check(!first.motorcycle && first.entity == At(truck.entity) && first.load == At(truck.load) && first.slot == truck.slot() && first.id == 0x77,
          "the truck, with its load and its bed, which is not its first slot");
    Check(second.motorcycle && second.slot == motorcycle.slot(), "the motorcycle and its rack");
    Check(ReadVehicle(first, kTables).has_value(), "it is still the same one");

    const auto bed = ReadBed(first, kTables);
    Check(bed && Close(bed->low, {-.7f, -2.4f, 1}) && Close(bed->high, {.7f, -.3f, 1}), "the bed spans its places, each at its joint");
    // He stands with his front to the world's y, 2 m along the world's x from the truck, which looks along -x: behind it.
    const BodyFrame body{{12, 20, 5}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    Check(Close(InVehicle(body, {.5f, .3f, 1.2f}, first.frame), {.3f, -2.5f, 1.2f}), "a palm of his in the truck's axes");

    Put(truck.component, 0x50, At(motorcycle.load));
    Check(!ReadVehicle(first, kTables), "another load is another vehicle");
}

void Rejects() {
    for (int bad = 0; bad < 7; ++bad) {
        Vehicle truck(false, {10, 20, 5});
        Player he({&truck});
        switch (bad) {
        case 0: Put(truck.entity, 0, Address{0x1234}); break;          // a vehicle of another kind
        case 1: Put(truck.component, 0, Address{0x1234}); break;       // no carrier
        case 2: Put(truck.component, 0x48, At(he.player)); break;      // of somebody else
        case 3: Put(truck.load, 0x10, std::uint8_t{4}); break;         // the load of a floating carrier
        case 4: Put(truck.slots, 0x1D0 + 0x08, At(he.carried)); break; // a slot of another load
        case 5: Put(truck.record, 0xA0, Address{0}); break;
        case 6: Put(truck.entity, 0x100, 5.f); break;                  // no place in the world
        }
        const auto found = he.Near();
        Check(found && !found->count, "nothing that is not a whole vehicle");
    }
    Vehicle truck(false, {10, 20, 5});
    for (int bad = 0; bad < 4; ++bad) {
        Player he({&truck});
        switch (bad) {
        case 0: Put(he.pad, 0x2510E, std::uint8_t{1}); break;  // the game fills the list
        case 1: Put(he.pad, 0x1E0, 6u); break;                 // more than it can hold
        case 2: Put(he.pad, 0x50, Address{0x1234}); break;
        case 3: Put(he.pad, 0, Address{0x1234}); break;
        }
        Check(!he.Near(), "no list to go by");
    }
    Player he({&truck});
    const auto vehicle = he.Near()->all[0];
    for (const std::size_t place : {0x0, 0x60}) Put(truck.places, place + 0x10, std::uint64_t{9});
    const auto bed = ReadBed(vehicle, kTables);
    Check(bed && Close(bed->low, {-.7f, -.3f, 1}), "places at a joint that this model does not have are left out");
    Put(truck.model, 0x48, Address{0});
    Check(!ReadBed(vehicle, kTables), "no bed from the model of something else");
}

void Counts() {
    Vehicle truck(false, {10, 20, 5});
    Player he({&truck});
    const auto count = CountLoad(At(he.player), 1, truck.slot(), kHands);
    Check(count && count->vehicle == std::vector{kFirst, kSecond} && count->hand == std::vector{kHeld} && count->others == std::vector{kOnBack},
          "every piece by its number, on both sides and elsewhere on him");
    Put(*truck.bed.pieces[1], 0x18, kFirst);
    Check(!CountLoad(At(he.player), 1, truck.slot(), kHands), "a load that cannot be read whole is no count");
}

int g_calls = 0;
Address g_given = 0;
bool g_takes = true;
void Release(void* holding) {  // 0x10DC9B0 reads the vehicle there, and clears it once the box is on it
    auto& into = *reinterpret_cast<Address*>(static_cast<unsigned char*>(holding) + 0x130);
    ++g_calls;
    g_given = into;
    if (g_takes) into = 0;
}

void Releases() {
    const auto release = [](Player& he, const VehicleNear& vehicle, std::uint64_t id = kHeld) {
        g_calls = 0;
        return ReleaseInto(&Release, he.holding.data(), At(he.player), 1, id, vehicle, kHands);
    };
    Vehicle truck(false, {10, 20, 5});
    for (const bool takes : {true, false}) {
        Player he({&truck});
        g_takes = takes;
        const auto vehicle = he.Near()->all[0];
        Check(release(he, vehicle) && g_calls == 1 && g_given == At(truck.load), "the game's release is given the load of the truck");
        Check(Get<Address>(he.holding, 0x130) == 0, "and nothing of it stays for a later put-down");
    }
    for (int bad = 0; bad < 8; ++bad) {
        Player he({&truck});
        auto vehicle = he.Near()->all[0];
        auto id = kHeld;
        switch (bad) {
        case 0: id = kFirst; break;                                  // another piece than the one in the hand
        case 1: Put(he.holding, 0, std::uint8_t{1}); break;          // already going down
        case 2: Put(he.holding, 0xCC, std::uint8_t{4}); break;       // asked to put it down
        case 3: Put(he.holding, 0xCC, std::uint8_t{2}); break;       // or to stow it
        case 4: Put(he.holding, 0x130, Address{0x1234}); break;      // the game has a vehicle of its own in mind
        case 5: he.Flag(207, false); break;                          // the hand is not in its holding state
        case 6: he.Flag(205, true); break;                           // it puts something down
        case 7: vehicle.load = 0; break;
        }
        Check(!release(he, vehicle, id) && !g_calls, "a hand that is busy with something else is left alone");
    }
}

}  // namespace

int main() {
    Finds();
    Rejects();
    Counts();
    Releases();
    Check(!ResolveVehicleTables(), "a test executable is not the game");
    return 0;
}
