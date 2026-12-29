#include "ds2/lens_drops.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>

#include "decima/lens_drops.h"
#include "ds2/effect_list.h"
#include "ds2/eyes.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

namespace drops = decima::lens_drops;

const live::Host* g_host = nullptr;
std::atomic<std::uintptr_t> g_table{0};
std::atomic<bool> g_told{false};
EffectList g_effects;

std::uint32_t OnState(live::Original<drops::State>& original, void* job, void* instance, const void* resource, std::int32_t frame,
                      std::int32_t cameras, const double* positions) {
    const auto state = original(job, instance, resource, frame, cameras, positions);
    if (state != drops::kOut && g_effects.Listening())
        if (const auto id = drops::NameOf(resource, g_table.load(std::memory_order_relaxed)); id && !g_effects.Runs(*id, GetTickCount64()))
            return drops::kOut;
    if (state == drops::kOut || !drops::Is(resource, g_table.load(std::memory_order_relaxed)) ||
        GameEyes().Showing(GetTickCount64()) != Drawn::Pair) return state;
    if (!g_told.exchange(true)) g_host->log("lens drops: taken out while both eyes are drawn");
    return drops::kOut;
}

}  // namespace

void StartLensDrops(const live::Host& host) {
    g_host = &host;
    g_told = false;
    g_table = drops::ResourceTable();
    void* place = g_table ? Find(host, drops::kState) : nullptr;
    if (!place || !live::Hook<OnState>::Set(host, place)) host.log("lens drops: not found, rain leaves drops before the eyes");
}

void StopLensDrops() {
    g_effects.Command("stop", 0);
    g_table = 0;
}

bool EffectsCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "effects" && !request.starts_with("effects ")) return false;
    const auto reply = g_effects.Command(request.substr(std::min<std::size_t>(request.size(), 8)), GetTickCount64());
    std::snprintf(answer, size, "%s", reply.c_str());
    return true;
}

}  // namespace ds2
