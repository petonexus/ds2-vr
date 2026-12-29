// Mods of a few lines, one DLL per way a version can behave. SMALL_MOD_ADDS is what it adds to the game's number.
#include <windows.h>

#include <cstdio>
#include <string>

#include "core/live.h"
#include "live_contract.h"

namespace {

const live::Host* g_host = nullptr;

#if defined(SMALL_MOD_FAULTS)
int* volatile g_nowhere = nullptr;
#endif

float Number(live::Original<float(float)>& original, float number) {
    const float answer = original(number);
#if defined(SMALL_MOD_FAULTS)
    if (number == 13) *g_nowhere = 1;
#elif defined(SMALL_MOD_LOOPS)
    // Stuck until somebody outside lets go, as a mod waiting for something that never comes.
    const HANDLE out = OpenEventW(SYNCHRONIZE, FALSE, (L"Local\\ds2vr-test-let-go-" + std::to_wstring(GetCurrentProcessId())).c_str());
    if (number == 13) WaitForSingleObject(out, INFINITE);
    CloseHandle(out);
#endif
    return answer + SMALL_MOD_ADDS;
}

#if defined(SMALL_MOD_FINDS)
// The test says which bytes to look for, as a version that was built after the host does.
bool Start(const live::Host& host, char* why, std::size_t size) {
    g_host = &host;
    char pattern[256]{};
    GetEnvironmentVariableA("DS2VR_TEST_PATTERN", pattern, sizeof pattern);
    std::snprintf(why, size, "not found");
    void* place = host.find("a number of this version", pattern);
    return place && live::Hook<Number>::Set(host, place);
}
#else
bool Start(const live::Host& host, char* why, std::size_t size) {
    g_host = &host;
    host.log(("small mod: kept \"" + std::string(host.kept()) + "\"").c_str());
#if defined(SMALL_MOD_REFUSES)
    live::Hook<Number>::Set(host, host.place("number"));
    std::snprintf(why, size, "it does not want to");
    return false;
#else
    std::snprintf(why, size, "no place for the hook");
    return live::Hook<Number>::Set(host, host.place("number"));
#endif
}
#endif

void Stop() { g_host->keep("from " SMALL_MOD_NAME); }

bool Command(const char* request, char* answer, std::size_t size) {
    if (std::string(request) != "name") return false;
    std::snprintf(answer, size, "{\"ok\": true, \"name\": \"%s\"}", SMALL_MOD_NAME);
    return true;
}

constexpr live::Mod kMod{&Start, &Stop, &Command};

}  // namespace

// A thread inside the mod that no hook counted, as one that has just come in or is just leaving.
extern "C" __declspec(dllexport) void Linger(std::atomic<int>* stage) {
    *stage = 1;
    while (*stage == 1) {
    }
}

extern "C" __declspec(dllexport) const live::Mod* ds2vr_mod(std::uint32_t contract) {
#if defined(SMALL_MOD_STRANGER)
    contract ^= 1;
#endif
    return contract == kLiveContract ? &kMod : nullptr;
}
