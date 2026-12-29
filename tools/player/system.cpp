#include "app.h"
#include "page_window.h"

#include <windows.h>
#include <dxgi1_6.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wrl/client.h>
#include <winver.h>

#include <algorithm>
#include <bit>
#include <fstream>
#include <stdexcept>
#include <vector>

#include "loader/game_record.h"
#include "loader/log.h"
#include "loader/openxr_runtime.h"
#include "names.h"

namespace player {
namespace {

using Microsoft::WRL::ComPtr;

fs::path Known(REFKNOWNFOLDERID id, DWORD flags = 0) {
    PWSTR text = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, flags, nullptr, &text))) throw std::runtime_error("path");
    fs::path value(text);
    CoTaskMemFree(text);
    return value;
}

fs::path SteamRoot() {
    wchar_t path[4096]{};
    DWORD bytes = sizeof path;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ,
                     nullptr, path, &bytes) != ERROR_SUCCESS) return {};
    return fs::path(path).make_preferred();
}

bool LocalPath(const fs::path& path) {
    return path.is_absolute() && path.root_name().native().size() == 2 && GetDriveTypeW(path.root_path().c_str()) != DRIVE_REMOTE;
}

bool OriginalProfile() {
    const auto library = LoadLibraryExW(L"userenv.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return false;
    using ProfileDirectory = BOOL(WINAPI*)(HANDLE, LPWSTR, LPDWORD);
    const auto lookup = std::bit_cast<ProfileDirectory>(GetProcAddress(library, "GetUserProfileDirectoryW"));
    HANDLE token = nullptr;
    wchar_t actual[32768]{}, environment[32768]{};
    DWORD capacity = static_cast<DWORD>(std::size(actual));
    const auto length = GetEnvironmentVariableW(L"USERPROFILE", environment, static_cast<DWORD>(std::size(environment)));
    const bool read = lookup && OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) && lookup(token, actual, &capacity);
    if (token) CloseHandle(token);
    FreeLibrary(library);
    return read && length && length < std::size(environment) && SameFolder(actual, environment);
}

std::string FileVersion(const fs::path& file) {
    if (!Regular(file)) return {};
    DWORD ignored = 0;
    const auto size = GetFileVersionInfoSizeW(file.c_str(), &ignored);
    if (!size || size > 1'000'000) return {};
    std::vector<unsigned char> info(size);
    if (!GetFileVersionInfoW(file.c_str(), 0, size, info.data())) return {};
    void* data = nullptr;
    UINT bytes = 0;
    if (!VerQueryValueW(info.data(), L"\\", &data, &bytes) || bytes < sizeof(VS_FIXEDFILEINFO)) return {};
    const auto* version = static_cast<const VS_FIXEDFILEINFO*>(data);
    return std::to_string(HIWORD(version->dwFileVersionMS)) + "." + std::to_string(LOWORD(version->dwFileVersionMS)) +
           "." + std::to_string(HIWORD(version->dwFileVersionLS)) + "." + std::to_string(LOWORD(version->dwFileVersionLS));
}

}  // namespace

fs::path Data() { return Known(FOLDERID_LocalAppData) / "ds2vr"; }
// Fetch the configured path without asking the shell to visit a redirected destination.
fs::path Desktop() { return Known(FOLDERID_Desktop, KF_FLAG_DONT_VERIFY); }
fs::path Documents() try {
    if (!OriginalProfile()) return {};
    return Known(FOLDERID_Documents) / kSaves;
} catch (const std::exception&) {
    return {};
}

SteamInstall SteamGame() { return FindSteamInstall(SteamRoot(), ds2vr::Utf8(kApp), ds2vr::game::kExe); }

void OpenPlayerPage(const std::wstring& url) {
    POINT cursor{};
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    RECT work{};
    if (GetCursorPos(&cursor) && GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &monitor))
        work = monitor.rcWork;
    else
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);

    const auto program_files = [](bool x86) -> fs::path {
        try {
            return Known(x86 ? FOLDERID_ProgramFilesX86 : FOLDERID_ProgramFiles, KF_FLAG_DONT_VERIFY);
        } catch (const std::exception&) {
            return {};
        }
    };
    const auto installed = [](const fs::path& exe) {
        try {
            RequireLocal(exe.parent_path());
            return Regular(exe);
        } catch (const std::exception&) {
            return false;
        }
    };
    const auto start = [](const fs::path& exe, std::wstring command) {
        STARTUPINFOW startup{};
        startup.cb = sizeof startup;
        PROCESS_INFORMATION child{};
        // Resolve neither the executable nor the working directory from the package or PATH.
        if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                            exe.parent_path().c_str(), &startup, &child)) return false;
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        return true;
    };
    const auto fallback = [](const std::wstring& page) {
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", page.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    };
    if (!ShowPlayerPage(url, work.right - work.left, work.bottom - work.top, program_files, installed, start, fallback))
        throw std::runtime_error("browser");
}

fs::path ChooseFolder() {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        throw std::runtime_error("path");
    dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_DONTADDTORECENT);
    dialog->SetTitle(kInstall);
    ComPtr<IShellItem> item;
    if (FAILED(dialog->Show(nullptr)) || FAILED(dialog->GetResult(&item))) return {};
    PWSTR text = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &text))) return {};
    fs::path path(text);
    CoTaskMemFree(text);
    RequireLocal(path);
    if (!Regular(path / ds2vr::game::kExe)) throw std::runtime_error("path");
    return path;
}

std::vector<fs::path> ImplicitLayers() {
    std::vector<fs::path> layers;
    constexpr auto key = L"SOFTWARE\\Khronos\\OpenXR\\1\\ApiLayers\\Implicit";
    for (const auto hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        HKEY handle = nullptr;
        if (RegOpenKeyExW(hive, key, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &handle) != ERROR_SUCCESS) continue;
        wchar_t path[16384]{};
        for (DWORD index = 0; index < 1024; ++index) {
            DWORD chars = static_cast<DWORD>(std::size(path)), kind = 0, value = 0, bytes = sizeof value;
            const auto result = RegEnumValueW(handle, index, path, &chars, nullptr, &kind, reinterpret_cast<BYTE*>(&value), &bytes);
            if (result == ERROR_MORE_DATA) continue;
            if (result != ERROR_SUCCESS) break;
            if (kind == REG_DWORD && bytes == sizeof value && value == 0) layers.emplace_back(path);
        }
        RegCloseKey(handle);
    }
    return layers;
}

namespace {

// Guard all writes even on enumeration errors. Only the status display asks for an image path.
bool FindGameProcess(DWORD* candidate) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return true;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    bool busy = true;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, ds2vr::game::kExe) == 0) {
                if (candidate) *candidate = entry.th32ProcessID;
                break;
            }
            if (!Process32NextW(snapshot, &entry)) {
                busy = GetLastError() != ERROR_NO_MORE_FILES;
                break;
            }
        } while (true);
    }
    CloseHandle(snapshot);
    return busy;
}

}  // namespace

bool Running() { return FindGameProcess(nullptr); }

fs::path RunningImage(std::string& started) {
    DWORD candidate = 0;
    if (!FindGameProcess(&candidate) || !candidate) return {};
    const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, candidate);
    if (!process) return {};
    wchar_t path[32768]{};
    DWORD length = static_cast<DWORD>(std::size(path)), exit_code = 0;
    const bool read = QueryFullProcessImageNameW(process, 0, path, &length) &&
                      GetExitCodeProcess(process, &exit_code) && exit_code == STILL_ACTIVE;
    // The previous log can still be in place between process creation and loader startup.
    FILETIME created{}, ended{}, kernel{}, user{}, local{};
    SYSTEMTIME time{};
    if (read && GetProcessTimes(process, &created, &ended, &kernel, &user) &&
        FileTimeToLocalFileTime(&created, &local) && FileTimeToSystemTime(&local, &time)) {
        started = ds2vr::FormatLogLine({time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
                                        time.wMilliseconds}, "").substr(0, 26);
    }
    CloseHandle(process);
    return read ? fs::path(path) : fs::path{};
}

void StartSteam(const fs::path& game, bool require_fresh) {
    const auto steam = SteamRoot();
    const auto executable = steam / "steam.exe";
    const auto current = FindSteamInstall(steam, ds2vr::Utf8(kApp), ds2vr::game::kExe);
    if (!SameFolder(game, current.game)) throw std::runtime_error("steam-location");
    if (require_fresh && !current.fresh) throw std::runtime_error("changed");
    if (!Regular(executable)) throw std::runtime_error("steam");
    const auto args = std::wstring(L"-applaunch ") + kApp;
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", executable.c_str(), args.c_str(), steam.c_str(), SW_SHOWNORMAL)) <= 32)
        throw std::runtime_error("steam");
}

bool Runtime() {
    const auto runtime = ds2vr::MachineRuntime();
    return LocalPath(runtime) && Regular(runtime);
}

bool Simulator() {
    if (GetModuleHandleW(L"xrsim.dll") || GetEnvironmentVariableW(L"XRSIM_DIR", nullptr, 0)) return true;
    const auto simulated = [](const fs::path& path) {
        return _wcsicmp(path.filename().c_str(), L"xr-sim.json") == 0;
    };
    wchar_t runtime[1024]{};
    const auto count = GetEnvironmentVariableW(L"XR_RUNTIME_JSON", runtime, static_cast<DWORD>(std::size(runtime)));
    return count >= std::size(runtime) || (count && simulated(runtime)) || simulated(ds2vr::MachineRuntime());
}

Card DisplayCard() {
    Card best;
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return best;
    ComPtr<IDXGIFactory6> newer;
    factory.As(&newer);
    for (UINT i = 0; i < 32; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        const auto result = newer ? newer->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter))
                                  : factory->EnumAdapters1(i, &adapter);
        if (FAILED(result)) break;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
        const auto mb = desc.DedicatedVideoMemory / (1024 * 1024);
        if (best.name.empty() || mb > best.mb) {
            best = {ds2vr::Utf8(desc.Description), mb, desc.VendorId == 0x10de, desc.VendorId == 0x1002};
        }
        if (newer) break;
    }
    return best;
}

std::string Dlss(const fs::path& game) {
    if (game.empty()) return {};
    for (const auto* folder : {L"", L"dx12", L"DirectX12", L"Runtime"}) {
        const auto found = FileVersion(game / folder / "nvngx_dlss.dll");
        if (!found.empty()) return found;
    }
    return {};
}

}  // namespace player
