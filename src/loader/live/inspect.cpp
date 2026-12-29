#include "loader/live/command.h"

#include <array>
#include <charconv>
#include <cmath>
#include <optional>
#include <span>

#include "decima/locate.h"
#include "decima/record.h"
#include "decima/stereo.h"
#include "decima/stereo_sites.h"
#include "decima/render_stereo.h"
#include "loader/secondary_views.h"
#include "loader/gate.h"
#include "loader/live/watch.h"

namespace ds2vr {
namespace {
using Ptr = std::uintptr_t;
using namespace std::chrono_literals;

bool Number(std::string_view word, Ptr& value) {
    const bool hex = word.starts_with("0x");
    if (hex) word.remove_prefix(2);
    auto end = word.data() + word.size();
    const auto parsed = std::from_chars(word.data(), end, value, hex ? 16 : 10);
    return parsed.ptr == end && parsed.ec == std::errc{};
}

std::string List(const std::vector<Ptr>& items) {
    std::string list = "[";
    for (auto address : items) {
        if (list.size() > 1) list += ", ";
        list += std::to_string(address);
    }
    return list + "]";
}

const Register stereo("stereo", "check all stereo sites without changing the game", [](Live& live, const Words& args) {
    if (!args.empty()) return Refuse("stereo takes no arguments");
    const Range image = RangeOf(GetModuleHandleW(nullptr));
    if (!image.from || !image.size) return Refuse("no game image");
    std::string why;
    if (secondary_views_prepared) {
        const std::span data{reinterpret_cast<const std::uint8_t*>(image.from), image.size};
        if (!decima::stereo::QualityMatches(data, true)) return Refuse("secondary renderer quality changed");
        const auto state = decima::RendererRestoration();
        return core::Json().Add("ok", true).Add("sites", decima::stereo::kSiteCount)
            .Add("secondary_views", true).Add("renderer_busy", decima::RendererBusy())
            .Add("native_graphics", native_graphics_requested).Add("graphics_loads", graphics_trial.loads.load())
            .Add("advanced_graphics", advanced_graphics_requested)
            .Add("graphics_applied", graphics_trial.applied.load()).Add("graphics_suppressed", graphics_trial.suppressed.load())
            .Add("restored", state == decima::RenderLeaseState::Restored)
            .Add("released", state == decima::RenderLeaseState::Idle || state == decima::RenderLeaseState::Restored)
            .Add("target_lost", state == decima::RenderLeaseState::TargetLost).Text();
    }
    std::array<decima::Signature, std::size(decima::stereo::kSignatures)> check;
    std::size_t remaining = 0;
    // The host verified an owned site before placing its hook. Check the other patterns in the image.
    for (const auto& site : decima::stereo::kSignatures) {
        if (!live.host.Hooked(site.name)) check[remaining++] = site;
    }
    const auto found = decima::LocateAll({reinterpret_cast<const std::uint8_t*>(image.from), image.size},
                                         {check.data(), remaining}, why);
    if (found.empty()) return Refuse(why);
    return core::Json().Add("ok", true).Add("sites", check.size()).Text();
});

const Register view("view", "[build] [start|stop] observe the camera, or pair [sample|pulse [ms [lens]]|off] for stereo trials",
                    [](Live& live, const Words& args) {
    const bool build = !args.empty() && args.front() == "build";
    const bool pair = !args.empty() && args.front() == "pair";
    const auto action = std::span<const std::string>{args}.subspan(build || pair ? 1 : 0);
    const bool timed = pair && (action.size() == 2 || action.size() == 3) && action.front() == "pulse";
    if ((action.size() > 1 && !timed) || (!action.empty() &&
            (pair ? action.front() != "sample" && action.front() != "pulse" && action.front() != "off" :
                    action.front() != "start" && action.front() != "stop"))) {
        return Refuse("view [build] [start|stop] or view pair [sample|pulse [ms [lens]]|off]");
    }
    std::string answer;
    std::string request = build ? "view build" : pair ? "view pair" : "view";
    for (const auto& word : action) request += " " + word;
    return live.host.Ask(request, answer) ? answer : Refuse("the running mod has no view probe");
});

const Register describe("type", "<name> compound, size, fields and primary tables", [](Live&, const Words& args) {
    if (args.size() != 1) return Refuse("give one type name");
    auto type = decima::DescribeType(args[0]);
    if (!type.address) return Refuse("no unique record");
    core::Json fields;
    for (const auto& [name, at] : type.fields) fields.Add(name, at);
    return core::Json().Add("ok", true).Add("address", type.address).Add("size", type.size)
        .Raw("tables", List(type.tables)).Raw("fields", fields.Text()).Text();
});

const Register find("find", "<type> [start bytes] up to 64 candidates in .data or a selected region", [](Live&, const Words& args) {
    Ptr start = 0, bytes = 0;
    if (args.size() != 1 && (args.size() != 3 || !Number(args[1], start) || !Number(args[2], bytes) ||
                             !start || start % 8 || !bytes || bytes > (64 << 20)))
        return Refuse("give a name and optionally an aligned start and up to 64 MiB");
    auto type = decima::DescribeType(args[0]);
    if (type.tables.empty()) return Refuse("no verified primary table for this type");
    return core::Json().Add("ok", true).Raw("candidates", List(decima::Instances(type, start, bytes))).Text();
});

bool Data(Ptr address, Ptr width, bool writable) {
    if ((width != 1 && width != 2 && width != 4 && width != 8) || address % width) return false;
    MEMORY_BASIC_INFORMATION region{};
    if (!VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof region) || region.State != MEM_COMMIT ||
        (region.Protect & PAGE_GUARD)) return false;
    return region.Protect == PAGE_READWRITE || region.Protect == PAGE_WRITECOPY ||
           (!writable && region.Protect == PAGE_READONLY);
}

// All side effects run between frames. A timed-out callback owns every value it uses.
std::string Between(Live& live, std::function<std::optional<Ptr>()> action) {
    auto answer = std::make_shared<std::optional<Ptr>>();
    std::string why;
    if (!live.host.OnFrame([answer, action] { *answer = action(); }, 1500ms, why)) return Refuse(why);
    if (!*answer) return Refuse("unavailable in this build or frame");
    return core::Json().Add("ok", true).Add("value", **answer).Text();
}

std::string Field(Live& live, const Words& args, bool write) {
    Ptr address = 0, value = 0, width = 4;
    const std::size_t n = write ? 2 : 1;
    if (args.size() < n || args.size() > n + 1 || !Number(args[0], address) || (write && !Number(args[1], value)) ||
        (args.size() > n && !Number(args[n], width)) || !Data(address, width, write) ||
        (width < 8 && value >> (8 * width))) return Refuse("invalid data address, value or width");
    return Between(live, [=]() -> std::optional<Ptr> {
        if (!Data(address, width, write)) return {};
        Ptr result = 0;
        if (write) std::memcpy(reinterpret_cast<void*>(address), &value, width);
        std::memcpy(&result, reinterpret_cast<void*>(address), width);
        return result;
    });
}
const Register read("read", "<address> [bytes]", [](Live& l, const Words& a) { return Field(l, a, false); });
const Register write("write", "<address> <value> [bytes]", [](Live& l, const Words& a) { return Field(l, a, true); });

const Register call("call", "camera [0|1 seconds] or GameAdd <n> in the lab", [](Live& live, const Words& args) {
    Ptr n = 0;
    if (args.size() == 2 && args[0] == "GameAdd" && Number(args[1], n) && n <= UINT_MAX) {
        const auto add = GetProcAddress(GetModuleHandleW(nullptr), "GameAdd");
        if (add) return Between(live, [=] { return reinterpret_cast<unsigned (*)(unsigned)>(add)(static_cast<unsigned>(n)); });
    }
    if ((args.size() != 1 && args.size() != 3) || args[0] != "camera") return Refuse("unknown call");
    float seconds = 0;
    int enable = -1;
    if (args.size() == 3) {
        auto end = args[2].data() + args[2].size();
        auto result = std::from_chars(args[2].data(), end, seconds);
        if (!Number(args[1], n) || n > 1 || result.ptr != end || result.ec != std::errc{} ||
            !std::isfinite(seconds) || seconds < 0 || seconds > 10) return Refuse("camera [0|1 seconds]");
        enable = static_cast<int>(n);
    }
    void *setter = nullptr, *getter = nullptr;
    for (auto& place : live.host.places()) {
        if (place.name == "DSCameraService SetEnableForceSubjectiveCameraMode, implementation") setter = place.address;
        if (place.name == "DSCameraService IsForceSubjectiveCamera, implementation") getter = place.address;
    }
    return Between(live, [=]() -> std::optional<Ptr> {
        bool value = false;
        if (!decima::Camera(setter, getter, enable, seconds, value)) return {};
        return value;
    });
});

const Register watch("watch", "<address> [bytes] [ms] [access] frame thread, writes by default", [](Live& l, const Words& a) {
    Ptr address = 0, width = 4, ms = 1000;
    if (a.empty() || a.size() > 4 || !Number(a[0], address) || (a.size() > 1 && !Number(a[1], width)) ||
        (a.size() > 2 && !Number(a[2], ms)) || !ms || ms > 5000 || (a.size() == 4 && a[3] != "access") ||
        !Data(address, width, false)) return Refuse("invalid watch address, width or timeout");
    return Watch(l.host, address, width, ms, a.size() == 4);
});

const Register arms("arms", "[start|stop|begin|sample|end] measure the animated arms or move them with tracked hands",
                    [](Live& live, const Words& args) {
    if (args.size() > 30) return Refuse("arms [start|stop|begin|sample|end]");
    std::string request = "arms";
    for (const auto& word : args) request += " " + word;
    std::string answer;
    return live.host.Ask(request, answer) ? answer : Refuse("the running mod has no arm probe");
});

}  // namespace
}  // namespace ds2vr
