#include "decima/vitals.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace {
using Block = std::vector<char>;
using Address = std::uintptr_t;
Address At(const Block& block) { return reinterpret_cast<Address>(block.data()); }
void Put(Block& block, std::size_t offset, auto value) { std::memcpy(block.data() + offset, &value, sizeof value); }
void Check(bool value, const char* what) {
    if (value) return;
    std::fprintf(stderr, "vitals: %s\n", what);
    std::exit(1);
}

struct Fixture {
    Block player = Block(0x57C0), params = Block(0x7080), control = Block(0xA530), life = Block(0x670);
    decima::VitalTables tables{100, 200, 300};
    Fixture() {
        Put(player, 0x5658, At(control));
        Put(player, 0x56C8, At(params));
        Put(control, 0, tables.controller);
        Put(control, 0x7548, 1);
        Put(params, 0, tables.parameters);
        Put(params, 0x2D0, At(life));
        Put(life, 0, tables.life);
        Put(life, 0xA0, At(player));
        Put(life, 0xA8, At(control));
        Put(life, 0xB0, At(params));
        Put(life, 0xD8, 675.f);
        Put(life, 0xDC, 900.f);
        Put(life, 0x130, 10000.f);
        Put(life, 0x134, 8000.f);
        Put(life, 0x13C, 6000.f);
        Put(life, 0x158, 10000.f);
        Put(life, 0x15C, 7500.f);
        Put(life, 0x16C, 35.f);
        Put(life, 0x170, 50.f);
    }
    auto Read() const { return decima::ReadVitals(At(player), tables); }
};
}  // namespace

int main() {
    Fixture f;
    const auto copy = f.life;
    const auto data = f.Read();
    Check(data && data->blood && data->blood->value == 675 && data->blood->maximum == 900, "real blood, without the spare bag");
    Check(data->stamina && data->stamina->value == 6000 && data->stamina->maximum == 10000 && data->stamina_ceiling == 8000,
          "current stamina, total capacity and present ceiling are separate");
    Check(data->breath && data->breath->value == 35 && data->breath->maximum == 50, "lung capacity is independent from fatigue");
    Check(data->Levels() == core::Vitals{75, 60, 70, 80} && f.life == copy, "the watch uses percentages and never writes");
    Put(f.life, 0x16C, 0.f);
    Put(f.life, 0x13C, std::numeric_limits<float>::quiet_NaN());
    Put(f.life, 0xDC, -1.f);
    const auto empty = f.Read();
    Check(empty && !empty->stamina && !empty->blood && empty->breath && empty->Levels().breath == 0 &&
          empty->Levels().Visible(), "empty lungs are valid, broken gauges vanish independently");
    Put(f.life, 0x16C, 50.1f);
    Check(!f.Read(), "no valid fraction, no display");
    Put(f.life, 0xD8, 0.f);
    Put(f.life, 0xDC, 0.f);
    Check(!f.Read(), "zero maximum cannot become a percentage");
    for (const auto offset : {0, 0xA0, 0xA8, 0xB0}) {
        Fixture other;
        Put(other.life, offset, Address{1});
        Check(!other.Read(), "the exact life table, player, controller and parameter owner must agree");
    }
    Fixture actor;
    Put(actor.control, 0x7548, 14);
    Check(actor.Read() && actor.Read()->Levels() == core::Vitals{75, 60, 70, 80}, "the same body drives, so its gauges stay on the wrist");
    for (const int other : {0, 2, 7, 13, 15, -1}) {
        Put(actor.control, 0x7548, other);
        Check(!actor.Read(), "no gauges in an action that was never checked");
    }
    Put(actor.control, 0x7548, 1);
    Put(actor.params, 0x2D0, UINTPTR_MAX);
    Check(!actor.Read() && !decima::ReadVitals(0, f.tables), "unavailable native data is not extrapolated");
    using State = core::StaminaState;
    Fixture climate;
    Block ui(0x180), aim(0x400);
    Address slot = At(ui);
    climate.tables.hud_slot = reinterpret_cast<Address>(&slot);
    climate.tables.aim_controller = 400;
    climate.tables.aim_info = 500;
    Put(climate.player, 0x56E8, At(climate.life));
    Put(ui, 0x158, At(aim));
    Put(aim, 0, climate.tables.aim_controller);
    Put(aim, 0x28, climate.tables.aim_info);
    for (const auto [code, wanted] : {std::pair{2, State::Cold}, {3, State::Heat}, {1, State::Water}, {0, State::Normal},
                                     {4, State::Unknown}, {255, State::Unknown}}) {
        Put(aim, 0x9D, static_cast<unsigned char>(code));
        Check(climate.Read()->Levels().condition == wanted, "use only the actual stamina state icon selected by the HUD");
    }
    Put(aim, 0x9D, static_cast<unsigned char>(2));
    Put(climate.player, 0x56E8, Address{0});
    Check(climate.Read()->Levels().condition == State::Unknown, "the HUD cannot lend cold status to another actor");
    Put(climate.player, 0x56E8, At(climate.life));
    Put(aim, 0x28, Address{1});
    Check(climate.Read()->Levels().condition == State::Unknown, "wrong HUD info table hides the icon without losing blood");
    Put(aim, 0x28, climate.tables.aim_info);
    Put(climate.life, 0xDC, 0.f);
    Put(climate.life, 0x130, 0.f);
    Put(climate.life, 0x170, 0.f);
    const auto condition_only = climate.Read();
    Check(condition_only && condition_only->Levels().condition == State::Cold && !condition_only->Levels().Visible(),
          "a confirmed native condition survives independent gauge failures");
}
