// The offer of the game's own zoom, which the mod's endless first person would keep on the screen, through the hook itself.
#include "ds2/forced_view.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "forced view: %s\n", why);
    std::exit(1);
}

// As the game's first-person camera writes it.
struct Request {
    unsigned char sent = 1, pad = 9;
    int action = 214, text = 0x75;
};

int g_shown = 0, g_place = 0, g_apply = 0, g_hooks = 0, g_said = 0;
bool g_known = true, g_tap = false;
bool (*g_ask)(void*, const void*, bool) = nullptr;
std::atomic<int> g_inside = 0;

bool Game(void*, const void*, bool tap) {
    ++g_shown;
    g_tap = tap;
    return true;
}

live::Host FakeHost() {
    live::Host host{};
    host.inside = &g_inside;
    host.find = [](const char* name, const char*) -> void* {
        return !g_known ? nullptr : name == decima::kPromptRequest.name ? &g_place : name == decima::kApplySequences.name ? &g_apply : nullptr;
    };
    host.hook = [](void* place, void* detour, void** original) {
        if (place != &g_place) return false;
        ++g_hooks;
        g_ask = reinterpret_cast<decltype(g_ask)>(detour);
        *original = reinterpret_cast<void*>(&Game);
        return true;
    };
    host.guard = [](void (*run)(void*), void* context) {
        run(context);
        return true;
    };
    host.log = [](const char*) { ++g_said; };
    return host;
}

// Whether the game got to show it.
bool Shows(const Request& request, bool tap = false) {
    const int before = g_shown;
    const bool answer = g_ask(nullptr, &request, tap);
    const bool shown = g_shown == before + 1;
    Check(answer == shown, "the game hears what became of its request");
    return shown;
}

}  // namespace

int main() {
    const auto host = FakeHost();
    g_known = false;
    ds2::StartForcedView(host);
    Check(!g_hooks && g_said == 2, "another build keeps its prompts and hides the marks of the room, and the log says so");
    g_known = true;
    ds2::StartForcedView(host);
    Check(g_hooks == 1 && g_said == 2, "the request is found and answered");

    const Request zoom, get_on{.action = 57, .text = 12}, same_button{.text = 199};
    Check(Shows(zoom), "before the mod has the first person, the game's own zoom is offered");
    for (int frame = 0; frame < 3; ++frame) {  // the camera asks again in each frame
        ds2::UncoverInterface(true);
        Check(!Shows(zoom), "the mod's first person does not offer the zoom");
        Check(Shows(get_on) && Shows(get_on, true) && g_tap, "every other action goes through as it was asked");
        Check(Shows(same_button), "and so do other words on the same action");
    }
    ds2::UncoverInterface(false);
    Check(Shows(zoom), "a menu, a scene or the flat screen gives the zoom back at once");
    ds2::UncoverInterface(true);
    Check(!Shows(zoom), "and the first person takes it again");
    Sleep(400);
    Check(Shows(zoom), "a first-person module that stopped calling cannot hold it back");
    return 0;
}
