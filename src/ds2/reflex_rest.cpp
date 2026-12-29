#include "ds2/reflex_rest.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>

#include "ds2/find.h"

namespace ds2 {
namespace {

using namespace decima::reflex;

std::mutex g_lock;  // of the wish alone. Never held over a call into the driver: one that faults would keep it
Options g_wish;     // what the game asked for last
std::atomic<std::uint64_t> g_changes = 0;  // of the wish and of the rest
std::atomic<SetOptions*> g_set = nullptr;
std::atomic<bool> g_wanted = false, g_rest = false, g_refused = false;
std::atomic<bool> g_off = false;  // sent, and nothing after it was taken
std::atomic<bool> g_told = false;
thread_local bool t_own_call = false;

void Wish(const Options& options) {
    {
        const std::lock_guard lock(g_lock);
        g_wish = options;
        g_wish.next = nullptr;
    }
    ++g_changes;
}

// The game's thread and the session's may both be here. Whoever finds that something changed during its call says it again, so the
// driver's last word is the last wish. The game says each one only once.
std::int32_t SendLast(auto&& send) {
    for (;;) {
        const auto change = g_changes.load();
        Options now;
        {
            const std::lock_guard lock(g_lock);
            now = g_wish;
        }
        const bool rest = g_rest;
        if (rest) now.mode = kOff, g_off = true;
        const std::int32_t answer = send(&now);
        if (!rest && !answer) g_off = false;
        if (g_changes == change) return answer;
    }
}

std::int32_t OnOptions(live::Original<SetOptions>& original, const Options* options) {
    if (!options || t_own_call) return original(options);
    Wish(*options);
    return SendLast(original);
}

void Apply(SetOptions* set) {
    t_own_call = true;
    g_refused = SendLast(set) != 0;
    t_own_call = false;
}

}  // namespace

void WantReflex(bool wanted) { g_wanted = wanted; }

void HookReflex(const live::Host& host, FeatureFunction* find) {
    if (g_set || !g_wanted) return;
    const auto streamline = find ? nullptr : GetModuleHandleW(L"sl.interposer.dll");
    if (streamline) find = reinterpret_cast<FeatureFunction*>(GetProcAddress(streamline, "slGetFeatureFunction"));
    void* set = nullptr;
    // Without the game's own options nothing could be given back, so then nothing is taken either.
    const auto wish = find && find(kFeature, "slReflexSetOptions", set) == 0 && set ? GamesOwn(Find(host, kModesLoad)) : std::nullopt;
    if (wish) Wish(*wish);
    if (!wish || !live::Hook<OnOptions>::Set(host, set)) {
        if (!g_told.exchange(true)) host.log("Reflex stays as the game has it: its options cannot be reached");
        return;
    }
    g_set = reinterpret_cast<SetOptions*>(set);
    if (g_rest) Apply(g_set);  // the session was there first
}

void RestReflex(bool rest) {
    if (g_rest.exchange(rest) == rest) return;
    ++g_changes;
    if (auto* set = g_set.load()) Apply(set);
}

void GiveBackReflex() {
    RestReflex(false);
    if (auto* set = g_set.load(); set && g_off.exchange(false)) Apply(set);
}

void ForgetReflex() {
    GiveBackReflex();
    g_set = nullptr;
    g_told = g_off = false;
}

const char* ReflexState() { return !g_set ? !g_wanted ? "the game's" : g_told ? "not found" : "not yet" : g_refused ? "refused" : g_rest ? "the mod's" : "the game's"; }

}  // namespace ds2
