#include "loader/openxr_runtime.h"

#include <windows.h>

namespace ds2vr {

bool NormalIntegrity() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevated{};
    DWORD bytes = 0;
    const bool ok = GetTokenInformation(token, TokenElevation, &elevated, sizeof elevated, &bytes) != 0;
    CloseHandle(token);
    return ok && !elevated.TokenIsElevated;
}

// OpenXR ignores the variables of an elevated process. The machine's own runtime is then the one that counts.
std::filesystem::path MachineRuntime() {
    wchar_t path[MAX_PATH]{};
    DWORD bytes = sizeof path;
    const auto result = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", L"ActiveRuntime", RRF_RT_REG_SZ,
                                     nullptr, path, &bytes);
    return result == ERROR_SUCCESS ? std::filesystem::path(path) : std::filesystem::path{};
}

std::filesystem::path PlayerRuntime() {
    wchar_t named[1024];
    const DWORD length = GetEnvironmentVariableW(L"XR_RUNTIME_JSON", named, static_cast<DWORD>(std::size(named)));
    const bool sim = GetEnvironmentVariableW(L"XRSIM_DIR", nullptr, 0) != 0;
    if ((length || sim) && (!length || length >= std::size(named) || !NormalIntegrity())) return {};
    const auto chosen = length ? std::filesystem::path(named) : MachineRuntime();
    std::error_code error;
    return chosen.is_absolute() && std::filesystem::is_regular_file(chosen, error) ? chosen : std::filesystem::path{};
}

}  // namespace ds2vr
