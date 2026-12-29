#include "ds2/rain_haze.h"

#include <windows.h>

#include <atomic>

#include "decima/rain_haze.h"
#include "ds2/eyes.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

namespace haze = decima::rain_haze;

const live::Host* g_host = nullptr;
std::atomic<bool> g_told{false};

void OnFill(live::Original<haze::Fill>& original, void* state, const void* settings, void* constants) {
    original(state, settings, constants);
    if (!settings || !constants || GameEyes().Showing(GetTickCount64()) != Drawn::Pair) return;
    if (haze::Thin(constants) && !g_told.exchange(true)) g_host->log("rain haze: thin while both eyes are drawn");
}

}  // namespace

void StartRainHaze(const live::Host& host) {
    g_host = &host;
    g_told = false;
    void* place = Find(host, haze::kFill);
    if (!place || !live::Hook<OnFill>::Set(host, place)) host.log("rain haze: not found, rain hides as much as in the flat game");
}

}  // namespace ds2
