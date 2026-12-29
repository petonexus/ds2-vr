// Reflex is off while frames are made in between, by the mod or by OFXR, whatever the game asks for meanwhile, and gets the game's last wish back
// afterwards, also the one from before the mod was there.
#include "ds2/reflex_rest.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "reflex rest: %s\n", why.c_str());
    std::exit(1);
}

struct Options {  // Streamline's, as the game fills it
    void* next = nullptr;
    GUID type = decima::reflex::Options{}.type;
    std::size_t version = 1;
    std::uint32_t mode = 0, limit_us = 0;
    std::uint64_t rest = 0;
};

// The game's own record of them, behind the load that the mod finds: load + 9 -> modes, modes + 0x10 -> part, part + 8 -> options.
struct Part {
    void* head = nullptr;
    Options sent{.mode = 2, .limit_us = 4000};
} g_part;
struct Modes {
    void* others[2]{};
    Part* reflex = &g_part;
} g_modes;
Modes* g_modes_at = &g_modes;
unsigned char g_code[25]{};
bool g_findable = false;

using Set = std::int32_t(const Options*);
Set* g_detour = nullptr;
std::atomic<std::uint32_t> g_mode = 99, g_limit = 0, g_calls = 0;
std::uint32_t g_said = 0;
std::atomic<bool> g_slow = false;
std::int32_t g_answer = 0;
bool g_hookable = true, g_known = true;

std::int32_t Native(const Options* options) {
    if (g_slow.exchange(false)) Sleep(60);  // this call arrives after one that began later
    g_mode = options->mode, g_limit = options->limit_us, ++g_calls;
    return g_answer;
}
std::int32_t Entry(const Options* options) { return g_detour ? g_detour(options) : Native(options); }  // the patched function

std::int32_t Feature(std::uint32_t feature, const char* name, void*& function) {
    if (!g_known || feature != 3 || std::strcmp(name, "slReflexSetOptions")) return 1;
    function = reinterpret_cast<void*>(&Entry);
    return 0;
}

}  // namespace

int main() {
    Check(ds2::ReflexRests(false, true, false), "it rests while pairs are shown");
    Check(!ds2::ReflexRests(false, true, true) && !ds2::ReflexRests(false, false, false) && !ds2::ReflexRests(true, true, false),
          "not in a menu, before the first picture, or with nothing to make frames from");

    std::atomic<std::int32_t> inside{0};
    live::Host host{};
    host.inside = &inside;
    host.log = [](const char*) { ++g_said; };
    host.guard = [](void (*body)(void*), void* context) { return body(context), true; };
    host.hook = [](void*, void* detour, void** original) {
        if (!g_hookable) return false;
        g_detour = reinterpret_cast<Set*>(detour);
        *original = reinterpret_cast<void*>(&Native);
        return true;
    };
    host.find = [](const char*, const char*) -> void* { return g_findable ? g_code : nullptr; };
    const auto displacement = static_cast<std::int32_t>(reinterpret_cast<unsigned char*>(&g_modes_at) - (g_code + 16));
    std::memcpy(g_code + 12, &displacement, sizeof displacement);
    const auto state = [] { return std::string(ds2::ReflexState()); };

    ds2::HookReflex(host);
    Check(!g_said && state() == "the game's", "nothing makes frames in between, so nothing is looked for: " + state());
    ds2::WantReflex(true);
    ds2::HookReflex(host);  // this program has no Streamline
    Check(g_said == 1 && state() == "not found", "a game without Streamline: " + state());
    ds2::ForgetReflex();
    Check(state() == "not yet", "no pair was asked for since: " + state());
    g_said = 0;
    g_known = false;
    ds2::HookReflex(host, Feature);
    g_known = true;
    ds2::HookReflex(host, Feature);
    g_findable = true, g_part.sent.version = 2;
    ds2::HookReflex(host, Feature);
    Check(!g_detour, "a wish that cannot be read could not be given back: hands off");
    g_part.sent.version = 1, g_hookable = false;
    ds2::HookReflex(host, Feature);
    ds2::RestReflex(true), ds2::RestReflex(false);
    Check(g_said == 1 && state() == "not found" && !g_calls, "without the function, the wish or the hook nothing is called, and it is said once");

    g_hookable = true;
    ds2::RestReflex(true);  // the session may be there before the game's DLSS is hooked
    ds2::HookReflex(host, Feature);
    Check(g_calls == 1 && g_mode == 0 && state() == "the mod's", "off as soon as it can be reached: " + state());
    ds2::RestReflex(false);
    Check(g_calls == 2 && g_mode == 2 && g_limit == 4000 && state() == "the game's", "back to what the game asked for before the mod was there: " + state());
    ds2::RestReflex(true);
    Options wish{.mode = 2, .limit_us = 5000};
    Check(Entry(&wish) == 0 && g_mode == 0 && g_limit == 5000 && wish.mode == 2, "the game asks for it meanwhile: only the mode changes, and not in the game's own copy");
    ds2::RestReflex(true);
    Check(g_calls == 4, "resting already: nothing more is said to the driver");
    ds2::RestReflex(false);
    Check(g_calls == 5 && g_mode == 2 && g_limit == 5000 && state() == "the game's", "back to the game's last wish: " + state());
    wish.mode = 1;
    Entry(&wish);
    Check(g_mode == 1, "awake, the game's wish goes through");

    // The game's thread is held inside the driver while the session says something else: the last word is right all the same.
    const auto crossed = [&](std::uint32_t mode, bool rest) {
        g_slow = true;
        std::thread game([&] {
            Options now{.mode = mode, .limit_us = 7000};
            Entry(&now);
        });
        while (g_slow) Sleep(0);
        ds2::RestReflex(rest);
        game.join();
    };
    crossed(2, true);
    Check(g_mode == 0 && g_limit == 7000 && state() == "the mod's", "the rest came during the game's call: " + std::to_string(g_mode));
    crossed(1, false);
    Check(g_mode == 1 && g_limit == 7000 && state() == "the game's", "and the way back too: " + std::to_string(g_mode));

    g_answer = 7;
    ds2::RestReflex(true);
    Check(state() == "refused", "a driver that refuses is told: " + state());
    ds2::RestReflex(false);
    const auto calls = g_calls.load();
    ds2::RestReflex(false);
    Check(g_calls == calls && state() == "refused", "the way back was refused: not said again with every frame");
    g_answer = 0;
    ds2::GiveBackReflex();
    Check(g_calls == calls + 1 && g_mode == 1 && state() == "the game's", "the end of the session says it once more: " + state());
    ds2::GiveBackReflex();
    Check(g_calls == calls + 1, "and no more once it was taken");
    ds2::RestReflex(true);
    g_answer = 7;
    ds2::GiveBackReflex(), ds2::GiveBackReflex();
    Check(g_calls == calls + 4 && state() == "refused", "a driver that keeps refusing is asked twice, not for ever: " + state());
    g_answer = 0;
    ds2::RestReflex(true);
    ds2::ForgetReflex();
    Check(g_mode == 1 && g_limit == 7000 && state() == "not yet", "the mod goes: the game's last wish stays");
    std::puts("reflex rest: ok");
}
