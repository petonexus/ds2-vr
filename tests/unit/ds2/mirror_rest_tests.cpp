// Near a mirror surface the game draws a mirrored view before its own, and the two eyes need a single one. The function that hands the
// game its surfaces, through the hook itself, with a made-up pick that calls it.
#include "ds2/mirror_rest.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "decima/mirror_surface.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "mirror rest: %s\n", why);
    std::exit(1);
}

constexpr std::size_t kCall = 0x56, kListPlace = 0xA0;  // the pick calls it there, and the function stands here in the same memory
std::array<std::uint8_t, 0x100> g_code{};
struct Surfaces {
    std::uint64_t head[2]{};
    std::int32_t count = 0;
} g_surfaces;
const Surfaces* g_list = &g_surfaces;
const void* (*g_ask)(const void*) = nullptr;
std::atomic<std::int32_t> g_inside = 0;
std::atomic<double> g_on = 1;
int g_said = 0, g_asked = 0, g_hooks = 0;

const void* Game(const void*) {
    ++g_asked;
    return g_list;
}

live::Host FakeHost() {
    live::Host host{};
    host.inside = &g_inside;
    host.find = [](const char* name, const char*) -> void* { return name == decima::mirror::kPick.name ? g_code.data() : nullptr; };
    host.hook = [](void* place, void* detour, void** original) {
        if (place != g_code.data() + kListPlace) return false;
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
    host.value = [](const char*, double initial) -> const std::atomic<double>* {
        g_on = initial;
        return &g_on;
    };
    return host;
}

bool Mirrors() { return g_ask(nullptr) == g_list; }  // whether the game hears of its surfaces
bool Says(const char* text) { return ds2::MirrorReport().find(text) != std::string::npos; }

}  // namespace

int main() {
    const auto host = FakeHost();
    ds2::HookMirrors(host);
    Check(!g_hooks && g_said == 1, "a pick without the call is another build: the game keeps its mirrors, and the log says so");
    g_code[kCall] = 0xE8;
    const auto away = static_cast<std::int32_t>(kListPlace) - static_cast<std::int32_t>(kCall + 5);
    std::memcpy(g_code.data() + kCall + 1, &away, sizeof away);
    ds2::HookMirrors(host);
    Check(g_hooks == 1 && g_said == 1, "the function is found through the call");

    g_surfaces.count = 2;
    Check(Mirrors() && Says("\"surfaces\": 2") && Says("\"rests\": false"), "without the headset the game keeps its mirrors");
    ds2::RestMirrors(true, false, false, true);
    Check(Mirrors(), "the pair of a scene takes nothing away");
    ds2::RestMirrors(true, true, false, false);
    Check(!Mirrors() && g_asked == 3 && Says("\"rests\": true") && g_said == 2, "while it shows his eyes the game hears of none, and the log says so");
    Check(!Mirrors() && g_said == 2, "once");
    ds2::RestMirrors(true, false, false, true);
    Check(!Mirrors(), "a menu opens, and the pair still has the renderer's settings: not yet");
    ds2::RestMirrors(true, false, false, false);
    Check(Mirrors(), "a menu, a scene and the flat screen have the mirrored picture");
    ds2::RestMirrors(true, true, true, false);
    Check(Mirrors(), "so has the player's room");
    ds2::RestMirrors(false, true, false, false);
    Check(Mirrors(), "a session that ended gives it back");
    ds2::RestMirrors(true, true, false, true);
    g_on = 0;
    ds2::RestMirrors(true, true, false, true);
    Check(!Mirrors(), "mirror.rest 0 waits for the pair, or it could not give the renderer back");
    ds2::RestMirrors(true, true, false, false);
    Check(Mirrors(), "then it leaves the game alone");
    g_on = 1;
    ds2::RestMirrors(true, true, false, false);
    g_surfaces.count = 0;
    Check(Mirrors() && Says("\"rests\": false"), "a place without surfaces is not touched");
    g_list = nullptr;
    Check(!g_ask(nullptr) && Says("\"surfaces\": 0"), "nor is a game without the list");
    return 0;
}
