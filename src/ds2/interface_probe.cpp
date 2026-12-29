#include "ds2/interface_probe.h"

#include <algorithm>
#include <atomic>
#include <cstdio>

#include "core/json.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

InterfaceLog g_log;
std::atomic<bool> g_hooked = false, g_armed = false;
std::atomic<std::uintptr_t> g_slot = 0;  // the global of the default scale, zero when it was not proven

// The game calls this when an entity with one of these panels comes to the world. Only the read comes before its work.
std::uint64_t OnTextureSize(live::Original<decima::InterfaceTextureSize>& original, void* component) {
    if (g_armed.load(std::memory_order_relaxed)) {
        if (const auto target = decima::ReadInterfaceTarget(component, g_slot.load(std::memory_order_relaxed))) {
            g_log.Note(*target);
        } else {
            g_log.NoteUnread();
        }
    }
    return original(component);
}

}  // namespace

void InterfaceLog::Clear() {
    const std::lock_guard lock(lock_);
    calls_ = unread_ = 0;
    kinds_.clear();
}

void InterfaceLog::Note(const decima::InterfaceTarget& target) {
    const std::lock_guard lock(lock_);
    ++calls_;
    const auto same = [&target](const Kind& kind) {
        const auto& seen = kind.target;
        return seen.width == target.width && seen.height == target.height && seen.scale == target.scale &&
               seen.own_scale == target.own_scale;
    };
    if (const auto found = std::ranges::find_if(kinds_, same); found != kinds_.end()) {
        ++found->count;
        return;
    }
    if (kinds_.size() == kKinds) kinds_.erase(kinds_.begin());
    kinds_.push_back({target, 1});
}

void InterfaceLog::NoteUnread() {
    const std::lock_guard lock(lock_);
    ++calls_;
    ++unread_;
}

std::string InterfaceLog::Json(bool armed, std::optional<float> default_scale) const {
    const std::lock_guard lock(lock_);
    std::string textures = "[";
    for (const auto& [target, count] : kinds_) {
        textures += (textures.size() > 1 ? ", " : "") + core::Json()
                                                           .Add("width", target.width)
                                                           .Add("height", target.height)
                                                           .Add("scale", target.scale)
                                                           .Add("own_scale", target.own_scale)
                                                           .Add("created_width", target.created_width)
                                                           .Add("created_height", target.created_height)
                                                           .Add("count", count)
                                                           .Text();
    }
    core::Json json;
    json.Add("ok", true).Add("armed", armed).Add("calls", calls_).Add("unread", unread_);
    if (default_scale) json.Add("default_scale", *default_scale);
    else json.Raw("default_scale", "null");
    return json.Raw("textures", textures + "]").Text();
}

void StartInterfaceProbe(const live::Host& host) {
    g_armed = false;
    void* place = Find(host, decima::kInterfaceTextureSize);
    g_slot = decima::DefaultScaleSlotAt(place);
    g_hooked = place && live::Hook<OnTextureSize>::Set(host, place);
    // From the start: the panels come into the world as a save loads, before anyone could ask for them.
    g_armed = g_hooked.load();
    if (!g_hooked) host.log("3D interface: the size of its texture is not recorded, ui3d says nothing");
}

void StopInterfaceProbe() { g_armed = false; }

bool InterfaceProbeCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "ui3d" && request != "ui3d start" && request != "ui3d stop") return false;
    std::string text;
    if (!g_hooked) {
        text = core::Json().Add("ok", false).Add("why", "this build has no function that sizes the 3D interface's texture").Text();
    } else {
        if (request == "ui3d start") {
            g_log.Clear();
            g_armed = true;
        } else if (request == "ui3d stop") {
            g_armed = false;
        }
        text = g_log.Json(g_armed, decima::ReadDefaultScale(g_slot));
    }
    std::snprintf(answer, size, "%s", text.c_str());
    return true;
}

}  // namespace ds2
