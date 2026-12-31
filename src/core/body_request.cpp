#include "core/body_request.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string_view>

#include "core/json.h"

namespace core {
namespace {

std::string Start(std::string_view command, const std::string& id, std::uint64_t time) {
    return std::string(command) + " sample " + id + " " + std::to_string(time);
}

void Append(std::string& request, float value) {
    char text[32];
    const auto converted = std::to_chars(text, text + sizeof text, value);
    request += ' ';
    request.append(text, converted.ptr);
}

void Append(std::string& request, Vec3 value) {
    for (const float part : {value.x, value.y, value.z}) Append(request, part);
}

void Append(std::string& request, Quat value) {
    for (const float part : {value.x, value.y, value.z, value.w}) Append(request, part);
}

}  // namespace

std::string PadRequest(const std::string& id, const PadSample& sample) {
    const auto& [left, right] = sample.sticks;
    auto request = Start("pad xr", id, sample.time) + " " + std::to_string(left.x) + " " + std::to_string(left.y) + " " +
                   std::to_string(right.x) + " " + std::to_string(right.y);
    const auto& [buttons, left_trigger, right_trigger] = sample.keys;
    if (sample.keys != PadKeys{}) {
        request += " " + std::to_string(buttons) + " " + std::to_string(left_trigger) + " " + std::to_string(right_trigger);
    }
    return request;
}

std::string HeadRequest(const std::string& id, const HeadSample& sample) {
    auto request = Start("head", id, sample.time) + " " + std::to_string(sample.serial);
    if (!sample.rotation) return request + " neutral";
    Append(request, *sample.rotation);
    if (sample.position) {
        Append(request, *sample.position);
        if (sample.turned) Append(request, sample.turned);
    }
    return request;
}

std::string ArmsRequest(const std::string& id, const GripSample& sample) {
    auto request = Start("arms", id, sample.time);
    if (!sample.head && !sample.grips[0] && !sample.grips[1]) return request + " neutral";
    const auto pose = [&](const std::optional<Pose>& part) {
        if (part) {
            Append(request, part->position);
            Append(request, part->orientation);
        } else {
            request += " lost";
        }
        return part.has_value();
    };
    pose(sample.head);
    for (std::size_t hand = 0; hand < sample.grips.size(); ++hand) {
        if (!pose(sample.grips[hand])) continue;
        const auto& curls = sample.curls[hand];
        for (const float curl : {curls.index, curls.grip, curls.thumb}) Append(request, curl);
    }
    if (sample.floor && (sample.grips[0] || sample.grips[1])) {
        request += " floor";
        Append(request, *sample.floor);
    }
    if (sample.paused) request += " pause " + std::to_string(sample.paused);
    if (sample.lever && sample.grips[1]) request += " lever";
    else if (const unsigned bars = sample.bars & ((sample.grips[0] ? 1u : 0u) | (sample.grips[1] ? 2u : 0u))) request += " bars " + std::to_string(bars);
    const auto holds = [&](std::size_t side) { return sample.ladder[side] && sample.grips[side]; };
    if (holds(0) || holds(1)) {
        request += " ladder";
        for (std::size_t side = 0; side < sample.ladder.size(); ++side) {
            if (!holds(side)) {
                request += " lost";
                continue;
            }
            const auto& [rail, along, aside, way] = *sample.ladder[side];
            request += rail ? " rail" : " rung";
            Append(request, along);
            Append(request, aside);
            request += way < 0 ? " -1" : " 1";
        }
    }
    // Whatever else a hand holds goes first: the mod refuses a sample that has one hand in two places.
    const unsigned elsewhere = sample.lever || sample.ladder[0] || sample.ladder[1] ? 3u : sample.bars;
    if (const unsigned straps = sample.straps & ~elsewhere & ((sample.grips[0] ? 1u : 0u) | (sample.grips[1] ? 2u : 0u)))
        request += " straps " + std::to_string(straps);
    if (const unsigned raised = sample.raised & ~(elsewhere | sample.straps) & ((sample.grips[0] ? 1u : 0u) | (sample.grips[1] ? 2u : 0u)))
        request += " raised " + std::to_string(raised);
    if (sample.magazine && sample.grips[0]) request += " magazine";
    if (sample.aim_right && sample.grips[1]) {
        request += " aim";
        pose(sample.aim_right);
    }
    if (sample.swings[0] || sample.swings[1]) {
        request += " swing";
        for (const auto& swing : sample.swings) {
            if (!swing) request += " lost";
            else {
                request += " " + std::to_string(swing->tick);
                Append(request, swing->velocity);
            }
        }
    }
    const auto spinning = [](const std::optional<Swing>& swing) { return swing && Length(swing->spin) > 0; };
    if (spinning(sample.swings[0]) || spinning(sample.swings[1])) {
        request += " spin";
        for (const auto& swing : sample.swings) {
            if (spinning(swing)) Append(request, swing->spin);
            else request += " lost";
        }
    }
    return request;
}

std::uint64_t LeaseId(const std::string& reply) {
    constexpr std::string_view accepted = "{\"ok\": true, ", key = "\"id\": ";
    const auto at = reply.find(key);
    if (!reply.starts_with(accepted) || at == std::string::npos) return 0;
    const char* end = reply.data() + reply.size();
    std::uint64_t id = 0;
    const auto number = std::from_chars(reply.data() + at + key.size(), end, id);
    return number.ec == std::errc{} && number.ptr != end && (*number.ptr == '}' || *number.ptr == ',') ? id : 0;
}

static std::array<bool, 2> EachHand(std::string_view reply, std::string_view key) {
    const auto at = reply.find(key);
    if (!reply.starts_with("{\"ok\": true") || at == std::string_view::npos) return {};
    const auto list = reply.substr(at + key.size());
    const auto comma = list.find(", ");
    if (comma == std::string_view::npos) return {};
    return {list.starts_with("true"), list.substr(comma + 2).starts_with("true")};
}

std::array<bool, 2> CargoNear(std::string_view reply) { return EachHand(reply, "\"near\": ["); }
std::array<bool, 2> CargoOffered(std::string_view reply) { return EachHand(reply, "\"offered\": ["); }

std::optional<bool> Armed(std::string_view reply) {
    if (!reply.starts_with("{\"ok\": true")) return {};
    if (reply.find("\"weapon\": true") != std::string_view::npos) return true;
    if (reply.find("\"weapon\": false") != std::string_view::npos) return false;
    return {};
}

std::optional<bool> Aiming(std::string_view reply) {
    if (!reply.starts_with("{\"ok\": true")) return {};
    if (reply.find("\"aim\": true") != std::string_view::npos) return true;
    if (reply.find("\"aim\": false") != std::string_view::npos) return false;
    return {};
}

static std::optional<bool> ActionAnswer(std::string_view reply, std::string_view key) {
    const auto at = reply.find(key);
    if (!reply.starts_with("{\"ok\": true, ") || at == std::string_view::npos) return {};
    const auto value = reply.substr(at + key.size());
    if (value.starts_with("true,") || value == "true}") return true;
    if (value.starts_with("false,") || value == "false}") return false;
    return {};
}

// Three numbers and the bracket that ends them, less than four metres from the eyes.
static std::optional<Vec3> Place(std::string_view fields) {
    Vec3 cap;
    for (float* part : {&cap.x, &cap.y, &cap.z}) {
        fields.remove_prefix(std::min(fields.find_first_not_of(' '), fields.size()));
        if (fields.empty()) return {};
        const auto end = fields.data() + fields.size();
        const auto parsed = std::from_chars(fields.data(), end, *part);
        if (parsed.ec != std::errc{} || parsed.ptr == end || *parsed.ptr != (part == &cap.z ? ']' : ',')) return {};
        fields.remove_prefix(parsed.ptr - fields.data() + 1);
    }
    return Length(cap) < 4 ? std::optional(cap) : std::nullopt;
}

static std::string_view After(std::string_view reply, std::string_view key) {
    const auto at = reply.find(key);
    return at == std::string_view::npos ? std::string_view{} : reply.substr(at + key.size());
}

std::optional<Vec3> TruckHandle(std::string_view reply) {
    return TruckRide(reply) ? Place(After(reply, "\"truck_handle\": [")) : std::nullopt;
}

std::optional<BarPlaces> Handlebar(std::string_view reply) {
    if (!MotorcycleRide(reply)) return {};
    const auto left = After(reply, "\"left_handle\": "), right = After(reply, "\"right_handle\": ");
    if (left.empty() || right.empty()) return {};
    BarPlaces places;
    for (std::size_t side = 0; side < places.size(); ++side) {
        const auto field = side ? right : left;
        if (field.starts_with("null")) continue;
        if (!field.starts_with("[") || !(places[side] = Place(field.substr(1)))) return {};
    }
    return places;
}

std::optional<bool> InVehicle(std::string_view reply) {
    return ActionAnswer(reply, "\"vehicle\": ");
}

bool WheeledRide(std::string_view reply) {
    return InVehicle(reply) == true && ActionAnswer(reply, "\"board\": ") == false;
}

bool BoardRide(std::string_view reply) {
    return InVehicle(reply) == true && ActionAnswer(reply, "\"board\": ") == true;
}

bool CarrierRide(std::string_view reply) {
    return ActionAnswer(reply, "\"carrier\": ") == true && InVehicle(reply) == false;
}

bool TruckRide(std::string_view reply) {
    return WheeledRide(reply) && ActionAnswer(reply, "\"truck\": ") == true;
}

bool MotorcycleRide(std::string_view reply) {
    return WheeledRide(reply) && ActionAnswer(reply, "\"motorcycle\": ") == true && !TruckRide(reply);
}

bool RopeActive(std::string_view reply) {
    return ActionAnswer(reply, "\"rope\": ") == true && InVehicle(reply) == false && Armed(reply) == false &&
           ActionAnswer(reply, "\"zipline\": ") != true && ActionAnswer(reply, "\"ladder\": ") != true;
}

bool RopeVertical(std::string_view reply) {
    return RopeActive(reply) && ActionAnswer(reply, "\"rope_vertical\": ") == true;
}

std::optional<RopeSpot> RopePlace(std::string_view reply) {
    constexpr std::string_view key = "\"rope_spot\": [";
    const auto at = reply.find(key);
    if (at == std::string_view::npos || !RopeActive(reply)) return {};
    auto fields = reply.substr(at + key.size());
    std::array<double, 6> values;
    for (auto& value : values) {
        const auto end = fields.data() + fields.size();
        const auto parsed = std::from_chars(fields.data(), end, value);
        if (parsed.ec != std::errc{} || !std::isfinite(value) || parsed.ptr == end ||
            *parsed.ptr != (&value == &values.back() ? ']' : ',')) return {};
        fields.remove_prefix(parsed.ptr - fields.data() + 1);
    }
    const auto [mode, x, y, up, across, ahead] = values;
    if (mode != std::floor(mode) || mode < 0 || mode > 3 || !(std::hypot(across, ahead) <= 1.01)) return {};
    return RopeSpot{static_cast<int>(mode), {x, y, up}, static_cast<float>(across), static_cast<float>(ahead)};
}

std::optional<Ledge> LedgeBefore(std::string_view reply) {
    auto fields = After(reply, "\"ledge\": [");
    if (fields.empty() || InVehicle(reply) != false || !Armed(reply)) return {};
    std::array<float, 6> values;
    for (auto& value : values) {
        const auto end = fields.data() + fields.size();
        const auto parsed = std::from_chars(fields.data(), end, value);
        if (parsed.ec != std::errc{} || !std::isfinite(value) || parsed.ptr == end ||
            *parsed.ptr != (&value == &values.back() ? ']' : ',')) return {};
        fields.remove_prefix(parsed.ptr - fields.data() + 1);
    }
    const Ledge ledge{{values[0], values[1], values[2]}, {values[3], values[4], values[5]}, ActionAnswer(reply, "\"ledge_climb\": ") == true,
                      ActionAnswer(reply, "\"ledge_offered\": ") != false};
    return Length(ledge.at) < 6 && std::abs(Length(ledge.along) - 1) < .02f ? std::optional(ledge) : std::nullopt;
}

bool LadderActive(std::string_view reply) {
    return ActionAnswer(reply, "\"ladder\": ") == true && ActionAnswer(reply, "\"rope\": ") != true &&
           InVehicle(reply) == false && Armed(reply) == false;
}

std::optional<LadderSpot> LadderAt(std::string_view reply) {
    constexpr std::string_view key = "\"ladder_spot\": [";
    const auto at = reply.find(key);
    if (at == std::string_view::npos || !LadderActive(reply)) return {};
    auto fields = reply.substr(at + key.size());
    LadderSpot spot;
    float* const parts[]{&spot.foot.x, &spot.foot.y, &spot.foot.z, &spot.across.x, &spot.across.y, &spot.across.z,
                         &spot.up.x,   &spot.up.y,   &spot.up.z,   &spot.width,    &spot.first,    &spot.top,      &spot.body};
    for (float* part : parts) {
        const auto end = fields.data() + fields.size();
        const auto parsed = std::from_chars(fields.data(), end, *part);
        if (parsed.ec != std::errc{} || !std::isfinite(*part) || parsed.ptr == end ||
            *parsed.ptr != (part == &spot.body ? ']' : ',')) return {};
        fields.remove_prefix(parsed.ptr - fields.data() + 1);
    }
    const auto unit = [](Vec3 axis) { return std::abs(Length(axis) - 1) < .01f; };
    if (!unit(spot.across) || !unit(spot.up) || !(std::abs(Dot(spot.across, spot.up)) < .02f) || !(Length(spot.foot) < 200) ||
        !(spot.width >= 0 && spot.width < 2 && spot.first >= 0 && spot.first <= kRungGap && spot.top > 0 && spot.top < 200)) return {};
    return spot;
}

bool LadderRefused(std::string_view reply) {
    return LadderActive(reply) && ActionAnswer(reply, "\"ladder_refused\": ") == true;
}

std::optional<bool> ZiplineActive(std::string_view reply) {
    const auto vehicle = InVehicle(reply);
    if (!vehicle) return {};
    if (ActionAnswer(reply, "\"zipline\": ") != true) return false;
    if (*vehicle || Armed(reply) != false || LadderActive(reply) || ActionAnswer(reply, "\"rope\": ") == true) return {};
    return true;
}

bool BalanceWarning(std::string_view reply) {
    return ActionAnswer(reply, "\"unstable\": ") == true && InVehicle(reply) == false &&
           ActionAnswer(reply, "\"ladder\": ") != true && ActionAnswer(reply, "\"rope\": ") != true;
}

bool Clung(std::string_view reply) { return ActionAnswer(reply, "\"clung\": ") == true && InVehicle(reply) == false; }

std::array<HandUse, 2> HandUses(std::string_view reply) {
    constexpr std::string_view key = "\"hands\": [";
    const auto at = reply.find(key);
    if (!reply.starts_with("{\"ok\": true, ") || at == reply.npos) return {};
    auto list = reply.substr(at + key.size());
    const auto comma = list.find(", "), end = list.find(']');
    if (comma == list.npos || end == list.npos || comma + 2 >= end) return {};
    const auto parse = [](std::string_view word) {
        if (word == "\"free\"") return HandUse::Free;
        if (word == "\"cargo\"") return HandUse::Cargo;
        if (word == "\"strap\"") return HandUse::Strap;
        if (word == "\"busy\"") return HandUse::Busy;
        return HandUse::Unknown;
    };
    return {parse(list.substr(0, comma)), parse(list.substr(comma + 2, end - comma - 2))};
}

std::optional<CargoHold> StrikeCargo(std::string_view reply, std::array<bool, 2> shielding) {
    if (InVehicle(reply) != false || Armed(reply) != false || ActionAnswer(reply, "\"ladder\": ") == true ||
        ActionAnswer(reply, "\"rope\": ") == true || ActionAnswer(reply, "\"zipline\": ") == true) return {};
    const auto uses = HandUses(reply);
    const std::size_t side = uses[0] == HandUse::Cargo ? 0 : 1;
    if (uses[side] != HandUse::Cargo || (uses[1 - side] != HandUse::Free && !shielding[1 - side])) return {};
    constexpr std::string_view key = "\"held_piece\": [";
    const auto at = reply.find(key);
    if (at == reply.npos) return {};
    const auto values = reply.substr(at + key.size());
    const auto comma = values.find(", "), end = values.find(']');
    if (comma == values.npos || end == values.npos || comma + 2 >= end) return {};
    const auto first = values.substr(0, comma), second = values.substr(comma + 2, end - comma - 2);
    if ((side ? first : second) != "null") return {};
    const auto word = side ? second : first;
    if (word.size() < 3 || word.front() != '"' || word.back() != '"') return {};
    std::uint64_t id = 0;
    const auto read = std::from_chars(word.data() + 1, word.data() + word.size() - 1, id);
    if (!id || id == UINT64_MAX || read.ec != std::errc{} || read.ptr != word.data() + word.size() - 1) return {};
    return CargoHold{side, id};
}

bool BackpackOn(std::string_view reply) {
    return InVehicle(reply) == false && Armed(reply) == false && ActionAnswer(reply, "\"backpack\": ") == true;
}

std::optional<std::size_t> BalanceCorrection(std::string_view reply) {
    constexpr std::string_view key = "\"correction\": ";
    const auto at = reply.find(key);
    if (!BackpackOn(reply) || at == reply.npos) return {};
    const auto side = reply.substr(at + key.size());
    if (side.starts_with("\"left\",") || side == "\"left\"}") return 0;
    if (side.starts_with("\"right\",") || side == "\"right\"}") return 1;
    return {};
}

std::optional<float> BalanceLean(std::string_view reply) {
    constexpr std::string_view key = "\"lean\": ";
    const auto at = reply.find(key);
    if (at == reply.npos || InVehicle(reply) != false) return {};
    float value = 0;
    const auto end = reply.data() + reply.size();
    const auto result = std::from_chars(reply.data() + at + key.size(), end, value);
    if (result.ec != std::errc{} || !(std::abs(value) <= 1) || result.ptr == end || (*result.ptr != ',' && *result.ptr != '}')) return {};
    return value;
}

static std::optional<unsigned> WaterLevel(std::string_view reply, std::string_view key) {
    const auto at = reply.find(key);
    if (at == reply.npos) return {};
    unsigned value = 0;
    const auto end = reply.data() + reply.size();
    const auto result = std::from_chars(reply.data() + at + key.size(), end, value);
    if (result.ec != std::errc{} || value > 100 || result.ptr == end || (*result.ptr != ',' && *result.ptr != '}')) return {};
    return value;
}

WaterLevels WaterEffort(std::string_view reply) {
    if (InVehicle(reply) != false || Armed(reply) != false) return {};
    return {WaterLevel(reply, "\"water_stamina\": "), WaterLevel(reply, "\"water_breath\": ")};
}

static bool ClearForHands(std::string_view reply) {
    return InVehicle(reply) == false && Armed(reply) == false && ActionAnswer(reply, "\"ladder\": ") != true &&
           ActionAnswer(reply, "\"zipline\": ") != true && ActionAnswer(reply, "\"rope\": ") != true &&
           ActionAnswer(reply, "\"cargo_pending\": ") != true &&
           reply.find("\"near\": [false, false]") != std::string_view::npos;
}

// Free, on a strap, or busy with nothing but the triggers that the closed hands press themselves: the game marks a hand that tries to
// guard some frames before it has a strap. Whoever lets the triggers go for that frees the hands, and presses again.
std::array<bool, 2> AtStraps(std::string_view reply) {
    const auto uses = HandUses(reply);
    const auto tries = EachHand(reply, "\"guard\": [");
    const auto at = [&](std::size_t side) { return uses[side] == HandUse::Strap || (uses[side] == HandUse::Busy && tries[side]); };
    return {at(0), at(1)};
}

static bool FreeForStraps(std::string_view reply) {
    const auto uses = HandUses(reply);
    const auto at = AtStraps(reply);
    return (uses[0] == HandUse::Free || at[0]) && (uses[1] == HandUse::Free || at[1]);
}

bool StrapsClear(std::string_view reply) {
    if (ActionAnswer(reply, "\"backpack\": ") == false || !ClearForHands(reply)) return false;
    const auto offered = CargoOffered(reply);
    if (offered[0] || offered[1]) return false;  // the prompt may precede the hand coming near
    return reply.find("\"hands\": ") == reply.npos || FreeForStraps(reply);
}

bool BareHands(std::string_view reply) {
    if (reply.find("\"hands\": ") != reply.npos)
        return HandUses(reply) == std::array{HandUse::Free, HandUse::Free} && ClearForHands(reply);
    return ActionAnswer(reply, "\"bare\": ") == true && ClearForHands(reply);
}

bool FistHands(std::string_view reply) {
    if (reply.find("\"hands\": ") == reply.npos) return BareHands(reply);
    // A finger on a strap trigger is what a fist looks like to the game: nothing carried. A blow lets the triggers go first.
    return FreeForStraps(reply) && ClearForHands(reply);
}

bool Hurt(std::string_view reply) { return ActionAnswer(reply, "\"hurt\": ") == true && ClearForHands(reply); }

std::array<bool, 2> ShieldHands(std::string_view reply, std::array<bool, 2> held) {
    if (InVehicle(reply) != false || Armed(reply) != false || ActionAnswer(reply, "\"cargo_pending\": ") == true) return {};
    for (const auto climb : {"\"ladder\": ", "\"zipline\": ", "\"rope\": "})
        if (ActionAnswer(reply, climb) == true) return {};
    const auto uses = HandUses(reply);
    const auto near = CargoNear(reply), offered = CargoOffered(reply);
    const auto may = [&](std::size_t side) {
        const auto use = uses[side];
        return !near[side] && !offered[side] && (use == HandUse::Free || use == HandUse::Strap || (held[side] && use != HandUse::Cargo));
    };
    return {may(0), may(1)};
}

static std::optional<std::uint16_t> FirearmId(std::string_view reply, std::string_view key) {
    const auto at = reply.find(key);
    if (at == std::string_view::npos || InVehicle(reply) != false || Armed(reply) != true) return {};
    std::uint16_t weapon = 0;
    const auto end = reply.data() + reply.size();
    const auto id = std::from_chars(reply.data() + at + key.size(), end, weapon);
    if (id.ec == std::errc{} && id.ptr != end && (*id.ptr == ',' || *id.ptr == '}')) return weapon;
    return {};
}

std::optional<std::uint16_t> ReadyGrenade(std::string_view reply) {
    const auto id = FirearmId(reply, "\"grenade\": ");
    return id && *id ? id : std::nullopt;
}

std::optional<BuildEquipment> BuildTool(std::string_view reply) {
    const auto id = FirearmId(reply, "\"builder\": ");
    if (!id || !*id) return {};
    return BuildEquipment{*id, ActionAnswer(reply, "\"builder_ready\": ") == true,
                          ActionAnswer(reply, "\"builder_changed\": ") == true,
                          ActionAnswer(reply, "\"builder_hand\": ") == true,
                          FirearmId(reply, "\"builder_angle\": ").value_or(0),
                          ActionAnswer(reply, "\"builder_accepts\": ") == true, ActionAnswer(reply, "\"builder_long\": ")};
}

bool GrenadesSpent(std::string_view reply) { return ActionAnswer(reply, "\"grenades_spent\": ") == true; }
std::optional<bool> SprayOut(std::string_view reply) { return ActionAnswer(reply, "\"spray_self\": "); }
bool GrenadeChanged(std::string_view reply) { return ActionAnswer(reply, "\"grenade_changed\": ") == true; }
bool GrenadeAway(std::string_view reply) { return ActionAnswer(reply, "\"grenade_away\": ") == true; }
bool GrenadeBack(std::string_view reply) { return ActionAnswer(reply, "\"grenade_back\": ") == true; }

std::optional<Firearm> ReadyFirearm(std::string_view reply) {
    if (ReadyGrenade(reply)) return {};
    const auto id = FirearmId(reply, "\"firearm\": ");
    constexpr std::string_view key = "\"sight\": ";
    const auto at = reply.find(key);
    if (!id || at == reply.npos) return {};
    const auto word = reply.substr(at + key.size());
    const bool charging = ActionAnswer(reply, "\"charging\": ") == true;
    if (word.starts_with("true,") || word == "true}") return Firearm{*id, true, charging};
    if (word.starts_with("false,") || word == "false}") return Firearm{*id, false, charging};
    return {};
}

std::optional<GunShape> GunShapeOf(std::string_view reply) {
    if (ActionAnswer(reply, "\"cord\": ") == true) return GunShape::Cord;
    if (!ReadyFirearm(reply)) return {};
    if (ActionAnswer(reply, "\"heavy_gun\": ") == true) return GunShape::Heavy;
    if (ActionAnswer(reply, "\"long_gun\": ") != true) return GunShape::Pistol;
    return ActionAnswer(reply, "\"upright_handle\": ") == true ? GunShape::Handle : GunShape::Long;
}

std::optional<std::uint16_t> UnreadyFirearm(std::string_view reply) {
    return ReadyGrenade(reply) ? std::nullopt : FirearmId(reply, "\"firearm_unready\": ");
}

bool ReloadHandBusy(std::string_view reply) {
    return ActionAnswer(reply, "\"reload_blocked\": ") == true || ActionAnswer(reply, "\"cargo_pending\": ") == true;
}

std::optional<ReloadTarget> AimedFirearm(std::string_view reply, bool allow_support) {
    if (ReadyGrenade(reply)) return {};
    const auto id = FirearmId(reply, "\"magazine\": ");
    const auto support = ActionAnswer(reply, "\"aim\": ");
    if (!id || !*id || !support || ReloadHandBusy(reply)) return {};
    const auto gun = ReadyFirearm(reply);
    const bool long_gun = ActionAnswer(reply, "\"long_gun\": ") == true;
    if (gun && gun->id != *id) return {};
    if ((long_gun && !gun) || (*support && !(allow_support && long_gun))) return {};
    const bool drum = LoadsADrum(reply);
    return ReloadTarget{*id, long_gun, drum, long_gun && !drum && ActionAnswer(reply, "\"rear_magazine\": ") == true};
}

std::optional<bool> HandFed(std::string_view reply) {
    if (UnreadyFirearm(reply)) return {};
    // A pistol only when the game says that a hand can load it.
    const auto launcher = ActionAnswer(reply, "\"launcher\": ");
    return ReadyFirearm(reply) && (ActionAnswer(reply, "\"long_gun\": ") == true ? launcher != true : launcher == false);
}

bool LoadsADrum(std::string_view reply) { return ActionAnswer(reply, "\"drum\": ") == true; }

bool DropsItsOwn(std::string_view reply) { return ReadyFirearm(reply) && ActionAnswer(reply, "\"own_empty\": ") == true; }

std::optional<OwnMagazine> OwnMagazineOf(std::string_view reply) {
    if (HandFed(reply) != true) return {};
    const auto place = JsonString(reply, "own_magazine");
    const auto spare = ActionAnswer(reply, "\"spare\": ");
    if (!spare) return {};
    const bool drawn = ActionAnswer(reply, "\"drawn\": ") == true;
    if (place == "in") return OwnMagazine{MagazinePlace::In, *spare, drawn};
    if (place == "out") return OwnMagazine{MagazinePlace::Out, *spare, drawn};
    if (place == "hand") return OwnMagazine{MagazinePlace::Hand, *spare, drawn};
    if (place == "bolt") return OwnMagazine{MagazinePlace::Bolt, *spare, drawn};
    return {};
}

std::optional<bool> Crouched(std::string_view reply) {
    constexpr std::string_view key = "\"crouched\": ";
    const auto at = reply.find(key);
    if (!reply.starts_with("{\"ok\": true") || at == std::string_view::npos) return {};
    const auto word = reply.substr(at + key.size());
    if (word.starts_with("true")) return true;
    if (word.starts_with("false")) return false;
    return {};
}

}  // namespace core
