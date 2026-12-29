#include "ds2/world_probe.h"

#include <charconv>
#include <cstdio>
#include <string>

#include "core/json.h"
#include "decima/arm_pose.h"
#include "decima/structures.h"
#include "ds2/near_people.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

std::string Structures(double metres) {
    constexpr std::size_t kMost = 24;
    static const auto list = decima::ResolveStructures();
    const auto player = reinterpret_cast<std::uintptr_t>(PlayerEntity());
    const auto here = player ? decima::ReadWorldFrame(player + 0xE8) : std::nullopt;
    const auto found = here ? decima::ReadStructures(list, here->position, metres, kMost) : std::nullopt;
    if (!found) return core::Json().Add("ok", true).Add("read", false).Add("why", !list ? "another build" : !here ? "no player" : "no list").Text();
    std::string rows = "[";
    for (const auto& one : found->nearest) {
        if (rows.size() > 1) rows += ',';
        rows += core::Json().Add("category", one.category).Add("number", one.number).Add("away", one.away)
                    .Add("up", one.place[2] - here->position[2]).Text();
    }
    return core::Json().Add("ok", true).Add("read", true).Add("known", found->known).Add("left_out", found->left_out)
        .Raw("nearest", rows + "]").Text();
}

std::string Weapons() {
    const auto guns = RideWeapons();
    core::Json json;
    json.Add("ok", true).Add("ride", guns.has_value());
    if (!guns) return json.Text();
    for (std::size_t side = 0; side < guns->size(); ++side) {
        const auto& gun = (*guns)[side];
        core::Json one;
        if (gun) {
            one.Add("kind", gun->kind).Add("state", gun->state).Add("due", gun->due).Add("aimed", gun->aimed).Add("model", gun->model);
            if (gun->loaded) one.Add("loaded", *gun->loaded);
        }
        json.Raw(side ? "right" : "left", gun ? one.Text() : "null");
    }
    return json.Text();
}

}  // namespace

bool WorldProbeCommand(std::string_view request, char* answer, std::size_t size) {
    constexpr std::string_view kStructures = "world structures";
    std::string reply;
    if (request == "world weapons") reply = Weapons();
    else if (request.starts_with(kStructures)) {
        double metres = 300;
        const auto rest = request.substr(kStructures.size());
        if (!rest.empty()) {
            const auto* end = rest.data() + rest.size();
            const auto read = std::from_chars(rest.data() + 1, end, metres);
            if (rest.front() != ' ' || read.ec != std::errc{} || read.ptr != end || !(metres > 0 && metres <= 20000)) return false;
        }
        reply = Structures(metres);
    } else return false;
    std::snprintf(answer, size, "%s", reply.size() < size ? reply.c_str() : R"({"ok":false,"why":"the answer is too long"})");
    return true;
}

}  // namespace ds2
