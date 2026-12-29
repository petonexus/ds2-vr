// Stands in for DS2.exe: a console program that imports version.dll the way the game does. Run beside our version.dll
// it checks that the proxy answers like the Windows one. Copied as DS2.exe it is "the game" with an unknown build.
//   host.exe [--race | --busy] [--wait-for <log beside the program> <text>] [--wait-ms <n>]
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <thread>
#include <utility>
#include <vector>

#include "common.h"

namespace {

using namespace loadertest;

const wchar_t kKernel32[] = L"C:\\Windows\\System32\\kernel32.dll";
const char kKernel32A[] = "C:\\Windows\\System32\\kernel32.dll";

// The library our own imports resolved to: found through the import table, not by name, so a second library of the
// same name cannot be mistaken for it.
HMODULE ImportedVersionModule() {
    auto* base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress); d->Name; ++d) {
        if (_stricmp(reinterpret_cast<char*>(base + d->Name), "version.dll") != 0) continue;
        HMODULE module = nullptr;
        const auto first = *reinterpret_cast<FARPROC*>(base + d->FirstThunk);
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(first), &module);
        return module;
    }
    Fail("this program does not import version.dll");
}

// Name and ordinal of every export, sorted by name.
std::vector<std::pair<std::string, DWORD>> Exports(HMODULE module) {
    auto* base = reinterpret_cast<BYTE*>(module);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    auto* table = reinterpret_cast<IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
    auto* names = reinterpret_cast<DWORD*>(base + table->AddressOfNames);
    auto* ordinals = reinterpret_cast<WORD*>(base + table->AddressOfNameOrdinals);
    std::vector<std::pair<std::string, DWORD>> out;
    for (DWORD i = 0; i < table->NumberOfNames; ++i) {
        out.emplace_back(reinterpret_cast<char*>(base + names[i]), table->Base + ordinals[i]);
    }
    std::sort(out.begin(), out.end());
    return out;
}

// The Windows library, by full path. Ours may already be loaded under the same name; the path tells them apart.
HMODULE SystemVersion() {
    wchar_t folder[MAX_PATH];
    Require(GetSystemDirectoryW(folder, MAX_PATH) > 0, "GetSystemDirectoryW");
    HMODULE real = LoadLibraryW((std::wstring(folder) + L"\\version.dll").c_str());
    Require(real != nullptr, "load the Windows version.dll");
    return real;
}

template <class Fn>
Fn Find(HMODULE module, const char* name) {
    auto* fn = reinterpret_cast<Fn>(GetProcAddress(module, name));
    Require(fn != nullptr, "no export " + std::string(name));
    return fn;
}

using SizeW = DWORD(WINAPI*)(LPCWSTR, LPDWORD);
using SizeExA = DWORD(WINAPI*)(DWORD, LPCSTR, LPDWORD);
using InfoW = BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID);
using InfoExA = BOOL(WINAPI*)(DWORD, LPCSTR, DWORD, DWORD, LPVOID);
using QueryW = BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT);
using LanguageW = DWORD(WINAPI*)(DWORD, LPWSTR, DWORD);
using FindFileW = DWORD(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT, LPWSTR, PUINT);
using InstallFileW = DWORD(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT);

// Every call below is made twice: through the imports, which land in our proxy, and straight to the Windows DLL.
// Two functions are not in the SDK's version.lib, so those are found by name in the proxy.

void CompareVersionInfo(HMODULE ours, HMODULE system) {
    DWORD handle = 0, real_handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(kKernel32, &handle);
    Require(size > 0 && size == Find<SizeW>(system, "GetFileVersionInfoSizeW")(kKernel32, &real_handle),
            "GetFileVersionInfoSizeW answers like Windows");
    Require(GetFileVersionInfoSizeA(kKernel32A, &handle) == size, "GetFileVersionInfoSizeA answers like Windows");
    Require(GetFileVersionInfoSizeExW(FILE_VER_GET_NEUTRAL, kKernel32, &handle) > 0, "GetFileVersionInfoSizeExW works");
    Require(Find<SizeExA>(ours, "GetFileVersionInfoSizeExA")(FILE_VER_GET_NEUTRAL, kKernel32A, &handle) > 0,
            "GetFileVersionInfoSizeExA works");

    std::vector<char> data(size), real_data(size), narrow(size), ex(size), ex_narrow(size);
    Require(GetFileVersionInfoW(kKernel32, 0, size, data.data()), "GetFileVersionInfoW works");
    Require(Find<InfoW>(system, "GetFileVersionInfoW")(kKernel32, 0, size, real_data.data()),
            "the Windows GetFileVersionInfoW works");
    Require(data == real_data, "GetFileVersionInfoW returns the bytes Windows returns");
    Require(GetFileVersionInfoA(kKernel32A, 0, size, narrow.data()), "GetFileVersionInfoA works");
    Require(GetFileVersionInfoExW(FILE_VER_GET_NEUTRAL, kKernel32, 0, size, ex.data()), "GetFileVersionInfoExW works");
    Require(Find<InfoExA>(ours, "GetFileVersionInfoExA")(FILE_VER_GET_NEUTRAL, kKernel32A, 0, size, ex_narrow.data()),
            "GetFileVersionInfoExA works");

    VS_FIXEDFILEINFO *fixed = nullptr, *fixed_a = nullptr, *real_fixed = nullptr;
    UINT length = 0;
    Require(VerQueryValueW(data.data(), L"\\", reinterpret_cast<LPVOID*>(&fixed), &length) && length >= sizeof *fixed,
            "VerQueryValueW works");
    Require(VerQueryValueA(narrow.data(), "\\", reinterpret_cast<LPVOID*>(&fixed_a), &length), "VerQueryValueA works");
    Require(Find<QueryW>(system, "VerQueryValueW")(real_data.data(), L"\\", reinterpret_cast<LPVOID*>(&real_fixed),
                                                   &length),
            "the Windows VerQueryValueW works");
    Require(fixed->dwFileVersionMS == real_fixed->dwFileVersionMS && fixed->dwFileVersionLS == real_fixed->dwFileVersionLS &&
                fixed_a->dwFileVersionMS == fixed->dwFileVersionMS,
            "the version read through the proxy is the one Windows reads");

    // A string, not just the numbers: it tells the wide function from the narrow one.
    WORD* translation = nullptr;
    Require(VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&translation), &length) &&
                length >= 4,
            "VerQueryValueW finds the language of kernel32.dll");
    wchar_t path[96];
    std::swprintf(path, 96, L"\\StringFileInfo\\%04x%04x\\FileDescription", translation[0], translation[1]);
    wchar_t *text = nullptr, *real_text = nullptr;
    UINT text_length = 0, real_text_length = 0;
    Require(VerQueryValueW(data.data(), path, reinterpret_cast<LPVOID*>(&text), &text_length) && text_length > 1 &&
                Find<QueryW>(system, "VerQueryValueW")(real_data.data(), path, reinterpret_cast<LPVOID*>(&real_text),
                                                       &real_text_length) &&
                text_length == real_text_length && std::wcscmp(text, real_text) == 0,
            "VerQueryValueW reads the same text as Windows");
    char *text_a = nullptr, path_a[96];
    std::snprintf(path_a, 96, "\\StringFileInfo\\%04x%04x\\FileDescription", translation[0], translation[1]);
    UINT text_a_length = 0;
    Require(VerQueryValueA(narrow.data(), path_a, reinterpret_cast<LPVOID*>(&text_a), &text_a_length) &&
                text_a_length == text_length && text_a[0] == static_cast<char>(text[0]),
            "VerQueryValueA reads the same text, narrow");
    std::printf("version=%u.%u.%u.%u\n", HIWORD(fixed->dwFileVersionMS), LOWORD(fixed->dwFileVersionMS),
                HIWORD(fixed->dwFileVersionLS), LOWORD(fixed->dwFileVersionLS));
}

void CompareLanguageNames(HMODULE system) {
    wchar_t name[64] = {}, real_name[64] = {};
    char name_a[64] = {};
    const DWORD length = VerLanguageNameW(0x0409, name, 64);
    Require(length > 0 && length == Find<LanguageW>(system, "VerLanguageNameW")(0x0409, real_name, 64) &&
                std::wcscmp(name, real_name) == 0,
            "VerLanguageNameW answers like Windows");
    Require(VerLanguageNameA(0x0409, name_a, 64) == length, "VerLanguageNameA answers like Windows");
}

void CompareFindFile(HMODULE system) {
    const wchar_t* windows = L"C:\\Windows";
    const wchar_t* app = L"C:\\Windows\\System32";
    wchar_t current[MAX_PATH] = {}, dest[MAX_PATH] = {}, real_current[MAX_PATH] = {}, real_dest[MAX_PATH] = {};
    UINT current_length = MAX_PATH, dest_length = MAX_PATH, real_current_length = MAX_PATH, real_dest_length = MAX_PATH;
    const DWORD found =
        VerFindFileW(0, L"kernel32.dll", windows, app, current, &current_length, dest, &dest_length);
    const DWORD real_found = Find<FindFileW>(system, "VerFindFileW")(0, L"kernel32.dll", windows, app, real_current,
                                                                     &real_current_length, real_dest, &real_dest_length);
    Require(found == real_found && std::wcscmp(current, real_current) == 0 && std::wcscmp(dest, real_dest) == 0,
            "VerFindFileW answers like Windows");
    char current_a[MAX_PATH] = {}, dest_a[MAX_PATH] = {};
    current_length = dest_length = MAX_PATH;
    Require(VerFindFileA(0, "kernel32.dll", "C:\\Windows", "C:\\Windows\\System32", current_a, &current_length, dest_a,
                         &dest_length) == found,
            "VerFindFileA answers like Windows");
}

// A source file that does not exist: both must refuse, and neither has anything to write.
void CompareInstallFile(HMODULE system) {
    const std::wstring folder = FolderOf(PathOf(nullptr));
    wchar_t temp[MAX_PATH] = {};
    char temp_a[MAX_PATH] = {};
    UINT length = MAX_PATH, real_length = MAX_PATH;
    const DWORD refused = VerInstallFileW(0, L"absent.dll", L"absent.dll", folder.c_str(), folder.c_str(), folder.c_str(),
                                          temp, &length);
    const DWORD real_refused = Find<InstallFileW>(system, "VerInstallFileW")(
        0, L"absent.dll", L"absent.dll", folder.c_str(), folder.c_str(), folder.c_str(), temp, &real_length);
    Require(refused != 0 && refused == real_refused, "VerInstallFileW answers like Windows");
    length = MAX_PATH;
    Require(VerInstallFileA(0, "absent.dll", "absent.dll", "C:\\absent", "C:\\absent", "C:\\absent", temp_a, &length) != 0,
            "VerInstallFileA refuses a missing file");
}

// The proxy has to be the file beside this program, and offer exactly what Windows offers, by name and by number.
void CheckProxy(HMODULE ours, HMODULE system) {
    const std::wstring expected = FolderOf(PathOf(nullptr)) + L"\\version.dll";
    Require(SamePath(PathOf(ours), expected), "the version.dll this program loaded is the one beside it");
    Require(!SamePath(PathOf(system), PathOf(ours)), "the Windows version.dll is a different file");
    const auto theirs = Exports(system);
    Require(theirs.size() == 17 && Exports(ours) == theirs,
            "the proxy exports exactly what Windows exports, with the same numbers");
    for (const auto& [name, ordinal] : theirs) {
        Require(GetProcAddress(ours, name.c_str()) != nullptr, "GetProcAddress finds " + name + " in the proxy");
        const auto by_number = GetProcAddress(ours, reinterpret_cast<LPCSTR>(static_cast<ULONG_PTR>(ordinal)));
        Require(by_number == GetProcAddress(ours, name.c_str()),
                "the proxy's number " + std::to_string(ordinal) + " is " + name);
    }
    std::printf("proxy=%ls\nexports=%zu\n", PathOf(ours).c_str(), theirs.size());
}

// Sixteen threads make the first call of the process together. All must get the real answer.
void Race() {
    constexpr int kThreads = 16;
    HANDLE go = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::vector<DWORD> sizes(kThreads, 0);
    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&sizes, go, i] {
            WaitForSingleObject(go, INFINITE);
            DWORD handle = 0;
            sizes[i] = GetFileVersionInfoSizeW(kKernel32, &handle);
        });
    }
    Sleep(50);  // let them all reach the wait
    SetEvent(go);
    for (auto& thread : threads) thread.join();
    DWORD handle = 0;
    const DWORD expected = Find<SizeW>(SystemVersion(), "GetFileVersionInfoSizeW")(kKernel32, &handle);
    Require(expected > 0, "Windows reads the version of kernel32.dll");
    for (int i = 0; i < kThreads; ++i) {
        Require(sizes[i] == expected, "thread " + std::to_string(i) + " got the real answer from the first call");
    }
    std::printf("race=%d threads\n", kThreads);
}

// The first call while another thread is inside a DllMain that will make the same call. Each must not wait for the other.
void Busy() {
    HANDLE loading = CreateEventW(nullptr, FALSE, FALSE, L"ds2vr-loader-test-busy");
    Require(loading != nullptr, "CreateEventW");
    std::thread loads([] { Require(LoadLibraryW(L"busy.dll") != nullptr, "busy.dll used the proxy while loading"); });
    Require(WaitForSingleObject(loading, 10000) == WAIT_OBJECT_0, "busy.dll is loading");
    DWORD handle = 0;
    Require(GetFileVersionInfoSizeW(L"C:\\Windows\\System32\\kernel32.dll", &handle) != 0, "the first call works");
    loads.join();
    std::printf("busy ok\n");
}

}  // namespace

int main(int argc, char** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    const Waits waits = ParseWaits(argc, argv);
    const bool race = argc > 1 && std::strcmp(argv[1], "--race") == 0;
    if (race) Race();  // before any other call: this is the first use of the proxy in the process
    if (argc > 1 && std::strcmp(argv[1], "--busy") == 0) {
        Busy();
        return 0;
    }
    HMODULE ours = ImportedVersionModule();
    HMODULE system = SystemVersion();
    CheckProxy(ours, system);
    if (!race) {
        CompareVersionInfo(ours, system);
        CompareLanguageNames(system);
        CompareFindFile(system);
        CompareInstallFile(system);
    }
    Wait(waits);
    std::printf("host ok\n");
    return 0;
}
