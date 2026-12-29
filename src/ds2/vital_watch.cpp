#include "ds2/vital_watch.h"

#include "core/json.h"

namespace ds2 {

std::optional<decima::LifeGauges> PlayerVitals(const void* player) {
    static const auto tables = decima::ResolveVitalTables();
    if (!tables || !player) return {};
    return decima::ReadVitals(reinterpret_cast<std::uintptr_t>(player), *tables);
}

std::string LevelsJson(core::Vitals levels) {
    const auto percent = [](unsigned value) { return value <= 100 ? std::to_string(value) : "null"; };
    core::Json row;
    row.Raw("blood", percent(levels.blood)).Raw("stamina", percent(levels.stamina))
        .Raw("breath", percent(levels.breath)).Raw("ceiling", percent(levels.ceiling));
    switch (levels.condition) {
        case core::StaminaState::Normal: row.Add("stamina_state", "none"); break;
        case core::StaminaState::Cold: row.Add("stamina_state", "cold"); break;
        case core::StaminaState::Heat: row.Add("stamina_state", "heat"); break;
        case core::StaminaState::Water: row.Add("stamina_state", "water"); break;
        default: row.Raw("stamina_state", "null"); break;
    }
    return row.Text();
}

std::string VitalsJson(const std::optional<decima::LifeGauges>& values) {
    if (!values) return core::Json().Add("ok", false).Add("why", "no fresh on-foot life gauges").Text();
    const auto gauge = [](const std::optional<decima::Gauge>& part) {
        return part ? core::Json().Add("current", part->value).Add("maximum", part->maximum).Text() : "null";
    };
    core::Json report;
    report.Add("ok", true).Raw("blood", gauge(values->blood)).Raw("stamina", gauge(values->stamina))
        .Raw("breath", gauge(values->breath)).Raw("percent", LevelsJson(values->Levels()));
    if (values->stamina_ceiling) report.Add("stamina_ceiling", *values->stamina_ceiling);
    return report.Text();
}

}  // namespace ds2
