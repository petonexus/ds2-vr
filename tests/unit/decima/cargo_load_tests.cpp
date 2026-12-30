#include "decima/cargo_load.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {
using Block = std::vector<char>;
using Address = std::uintptr_t;
Address At(const auto& block) { return reinterpret_cast<Address>(block.data()); }
void Put(Block& block, std::size_t offset, auto value) { std::memcpy(block.data() + offset, &value, sizeof value); }
void Check(bool value, const char* what) {
    if (value) return;
    std::fprintf(stderr, "cargo load: %s\n", what);
    std::exit(1);
}

struct Fixture {
    Block player = Block(0x57C0), params = Block(0x7080), control = Block(0xA530), load = Block(0xF0);
    Block manager = Block(0x68), remote = Block(0x480), local = Block(0x480);
    std::array<Address, 2> entries{At(remote), At(local)};
    Address slot = At(manager);
    decima::CargoLoadTables tables{100, 200, reinterpret_cast<Address>(&slot), 300, 400};
    Fixture() {
        Put(player, 0x5658, At(control));
        Put(player, 0x56C8, At(params));
        Put(control, 0, tables.controller);
        Put(control, 0x7548, 1);
        Put(params, 0, tables.parameters);
        Put(params, 0x2C0, At(player));
        Put(params, 0x1340, At(load));
        Put(load, 0, 55.25f);
        Put(load, 0xC0, 55.25f);
        Put(load, 0x04, 120.f);
        Put(load, 0xC4, 120.f);
        Put(load, 0x08, 127.f);
        Put(load, 0xC8, 127.f);
        Put(load, 0x0C, 57.75f);
        Put(load, 0xCC, 57.75f);
        Put(manager, 0, tables.manager);
        Put(manager, 0x38, 2);
        Put(manager, 0x40, At(entries));
        Put(remote, 0x70, 2);
        Put(remote, 0x460, 800.f);
        Put(local, 0, tables.profile);
        Put(local, 0x460, 2.5f);
    }
    auto Read() const { return decima::ReadCargoLoad(At(player), tables); }
};
}  // namespace

int main() {
    Fixture f;
    Check(f.Read().weight == 57.75f, "published total weight differs from the effective action weight");
    Check(f.Read().warning_at == 57.75f, "the on-foot HUD adds the local allowance to the lower limit too");
    Put(f.load, 0, 64.f);
    Check(!f.Read().warning_at && f.Read().capacity == 122.5f && f.Read().weight == 57.75f,
          "a torn lower limit keeps the two independently valid readings");
    Put(f.load, 0xC0, 64.f);
    Check(f.Read().warning_at == 66.5f, "accept the next settled limit");
    Put(f.load, 0, std::numeric_limits<float>::infinity());
    Put(f.load, 0xC0, std::numeric_limits<float>::infinity());
    Check(!f.Read().warning_at && f.Read().capacity == 122.5f, "matching infinities cannot supply a limit");
    Put(f.load, 0, 64.f);
    Put(f.load, 0xC0, 64.f);
    Put(f.load, 0x0C, 61.25f);
    Check(!f.Read().weight, "discard an old weight until the new load reaches its native publication");
    Put(f.load, 0xCC, 61.25f);
    Check(f.Read().capacity == 122.5f, "the effective capacity includes the local profile allowance");
    Put(f.load, 0x04, 150.f);
    Check(f.Read().weight == 61.25f && !f.Read().capacity, "an unsettled capacity does not hide the new weight");
    Put(f.load, 0xC4, 150.f);
    Put(f.local, 0x460, 3.f);
    Put(f.control, 0x7548, 8);
    Check(f.Read().capacity == 153.f && f.Read().warning_at == 67.f, "one allowance updates both limits in action 8");
    Put(f.load, 0xC4, 0.f);
    Put(f.load, 0x04, 0.f);
    Check(f.Read().weight == 61.25f && !f.Read().capacity, "an uninitialized cap cannot become the small profile allowance");
    Put(f.load, 0xC4, 150.f);
    Put(f.load, 0x04, 150.f);
    Put(f.local, 0, Address{0});
    Check(!f.Read().capacity && !f.Read().warning_at && f.Read().weight, "a broken profile leaves only weight");
    f.slot = 0;
    Put(f.load, 0xCC, 0.f);
    Put(f.load, 0x0C, 0.f);
    Check(f.Read().weight == 0.f && !f.Read().capacity, "valid zero weight and absent capacity remain distinct");
    Put(f.load, 0xCC, std::numeric_limits<float>::quiet_NaN());
    Check(!f.Read().weight, "invalid native weight is absent");
    Put(f.load, 0xCC, 0.f);
    Put(f.params, 0x2C0, Address{1});
    Check(!f.Read().weight, "old parameter owner cannot lend cargo to a new actor");
    Put(f.params, 0x2C0, At(f.player));
    Put(f.control, 0x7548, 14);
    Check(!f.Read().weight && !f.Read().warning_at, "a vehicle never lends its cargo data to the on-foot wrist");
}
