#include "ds2/listener.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>

#include "core/json.h"
#include "decima/sound_listener.h"
#include "ds2/find.h"
#include "ds2/view_probe.h"
#include "ds2/view_report.h"

namespace ds2 {
namespace {

struct Heard {
    std::uint64_t moves = 0, moved = 0;  // by the game, and those that we took to the eyes
    std::optional<decima::WorldPlace> game, engine;
};

std::mutex g_lock;
Heard g_heard;
std::atomic<bool> g_followed = false, g_watched = false;

void OnMove(live::Original<decima::MoveSoundListener>& original, void* listener, const decima::WorldPlace* place) {
    const auto game = decima::ReadPlace(place);
    const auto camera = MainCamera(GetTickCount64());
    std::optional<decima::WorldPlace> eyes;
    if (game && camera && camera->pulse && camera->input && camera->built) {  // a tracked head is in it
        eyes = decima::ListenAt(*game, *camera->input, camera->built->frustum);
    }
    {
        const std::lock_guard lock(g_lock);
        ++g_heard.moves;
        if (eyes) ++g_heard.moved;
        g_heard.game = game;
    }
    original(listener, eyes ? &*eyes : place);
}

int OnSoundPlace(live::Original<decima::SetSoundPlace>& original, std::uint64_t object, const decima::SoundPlace* place, int flags) {
    const int result = original(object, place, flags);
    if (object == decima::kSoundListener) {
        const auto told = decima::ReadPlace(place);
        const std::lock_guard lock(g_lock);
        g_heard.engine = told;
    }
    return result;
}

std::string Describe(const std::optional<decima::WorldPlace>& place) {
    if (!place) return "null";
    return core::Json().Raw("position", views::Numbers(place->position)).Raw("forward", views::Numbers(place->forward))
        .Raw("up", views::Numbers(place->up)).Text();
}

}  // namespace

void FollowListener(const live::Host& host) {
    if (g_followed.exchange(true)) return;
    void* move = Find(host, decima::kMoveSoundListener);
    if (!move || !live::Hook<OnMove>::Set(host, move)) host.log("sound: the game goes on listening from its own camera");
}

bool ListenerCommand(const live::Host& host, std::string_view request, char* answer, std::size_t size) {
    if (request != "listener") return false;
    FollowListener(host);
    // The engine is told of every object that sounds, so it is watched only once somebody asks.
    if (!g_watched.exchange(true)) {
        void* set = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(nullptr), decima::kSetSoundPlace));
        if (!set || !live::Hook<OnSoundPlace>::Set(host, set)) host.log("sound: the engine's positions cannot be read");
    }
    Heard heard;
    {
        const std::lock_guard lock(g_lock);
        heard = g_heard;
    }
    std::snprintf(answer, size, "%s", core::Json().Add("ok", heard.moves > 0).Add("moves", heard.moves).Add("moved", heard.moved)
        .Raw("game", Describe(heard.game)).Raw("engine", Describe(heard.engine)).Text().c_str());
    return true;
}

void StopListener() {
    g_followed = g_watched = false;
    const std::lock_guard lock(g_lock);
    g_heard = {};
}

}  // namespace ds2
