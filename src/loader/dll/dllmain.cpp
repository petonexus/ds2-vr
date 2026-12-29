// Static entry. No library loads, logging, waiting or allocation under the loader lock.
#include <windows.h>

#include <cwchar>
#include <string>

#include "loader/game_record.h"
#include "loader/log.h"
#include "loader/run.h"
#include "loader/start.h"
#include "loader/startup.h"

#if defined(DS2VR_TRIAL_HOST) || defined(DS2VR_PLAYER)
namespace ds2vr { bool PrepareSecondaryViews() noexcept; }
#endif

namespace {

constexpr DWORD kPathChars = 2048;  // longer paths than this do not exist in a game folder; they count as not the game

std::wstring PathOf(HMODULE module) {
    wchar_t path[kPathChars];
    const DWORD length = GetModuleFileNameW(module, path, kPathChars);
    return length > 0 && length < kPathChars ? std::wstring(path, length) : std::wstring();
}

// Whether the program being started is the game. Fixed buffer and no allocation: this runs under the loader lock.
bool IsTheGame() {
    wchar_t path[kPathChars];
    const DWORD length = GetModuleFileNameW(nullptr, path, kPathChars);
    if (length == 0 || length >= kPathChars) return false;
    const wchar_t* slash = wcsrchr(path, L'\\');
    return CompareStringOrdinal(slash ? slash + 1 : path, -1, ds2vr::game::kExe, -1, TRUE) == CSTR_EQUAL;
}

// The work, off the loader lock. `self` holds a count on this DLL, so FreeLibrary cannot pull the code from under it.
DWORD WINAPI Work(void* self) {
    try {
        // Outside the game folder, so removing the mod leaves that folder exactly as it was.
        wchar_t local[MAX_PATH];
        const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
        auto& log = *new ds2vr::Log;  // the mod writes to it until the process ends
        if (length > 0 && length < MAX_PATH) log.Open(std::wstring(local) + L"\\ds2vr");
        if (!ds2vr::RunStartup(PathOf(nullptr), ds2vr::game::kBuilds, log, &ds2vr::Start)) {
#if defined(DS2VR_PLAYER)
            ds2vr::TellUnknownGame(ds2vr::game::kBuilds, log.path());
#endif
        }
    } catch (...) {
        // The game starts as normal whatever went wrong here.
    }
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, [[maybe_unused]] LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH && IsTheGame()) {
#if defined(DS2VR_TRIAL_HOST) || defined(DS2VR_PLAYER)
        if (reserved && !ds2vr::PrepareSecondaryViews()) return FALSE;
#endif
        HMODULE self = nullptr;
        // Counts a use of this DLL for the thread. If the thread cannot start the count stays: a leak, not a crash.
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&Work), &self)) {
            HANDLE thread = CreateThread(nullptr, 0, Work, self, 0, nullptr);  // never waited for: that would deadlock
            if (thread) CloseHandle(thread);
        }
    }
    return TRUE;
}
