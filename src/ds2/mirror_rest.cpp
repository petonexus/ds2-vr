#include "ds2/mirror_rest.h"

#include <atomic>

#include "core/json.h"
#include "decima/mirror_surface.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

const live::Host* g_host = nullptr;
const std::atomic<double>* g_on = nullptr;
std::atomic<bool> g_held = false, g_rests = false, g_told = false;
std::atomic<int> g_surfaces = 0;

const void* OnMirrors(live::Original<decima::mirror::List>& original, const void* manager) {
    const void* list = original(manager);
    const int surfaces = decima::mirror::Count(list);
    const bool rests = surfaces && g_held;
    g_surfaces = surfaces;
    g_rests = rests;
    if (rests && !g_told.exchange(true))
        g_host->log("VR: a mirror surface of the game is here. It has no mirrored picture while the headset shows his eyes");
    return rests ? nullptr : list;
}

}  // namespace

void HookMirrors(const live::Host& host) {
    g_host = &host;
    g_held = g_rests = g_told = false;
    g_surfaces = 0;
    g_on = host.value ? host.value("mirror.rest", 1) : nullptr;
    auto* list = decima::mirror::ListOf(Find(host, decima::mirror::kPick));
    if (!list || !live::Hook<OnMirrors>::Set(host, reinterpret_cast<void*>(list)))
        host.log("the mirror surfaces are not hooked: near one the flat screen stays");
}

void RestMirrors(bool drawing, bool eyes, bool in_room, bool pair) noexcept {
    const bool on = g_on && *g_on != 0;
    g_held = (on && drawing && eyes && !in_room) || (g_held && pair);
}

std::string MirrorReport() {
    return core::Json().Add("surfaces", g_surfaces.load()).Add("rests", g_rests.load()).Text();
}

}  // namespace ds2
