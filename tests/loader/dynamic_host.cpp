// Loads our version.dll by hand and lets go of it again at once, the way a program that does not import it might. Copied
// as DS2.exe it does that to the game's process, where the DLL has started a thread that is still running.
//   dynamic_host.exe [--cycles <n>] [--wait-for <log beside the program> <text>]
#include <windows.h>

#include <cstdio>
#include <cstring>

#include "common.h"

int main(int argc, char** argv) {
    using namespace loadertest;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    int cycles = 20;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--cycles") == 0) cycles = std::atoi(argv[i + 1]);
    }
    const Waits waits = ParseWaits(argc, argv);
    const std::wstring dll = FolderOf(PathOf(nullptr)) + L"\\version.dll";

    for (int i = 0; i < cycles; ++i) {
        HMODULE module = LoadLibraryW(dll.c_str());
        Require(module != nullptr, "load our version.dll");
        Require(SamePath(PathOf(module), dll), "the DLL that loaded is the one beside this program");
        if (i % 2) {  // every other time, use it before letting go: the first call loads the Windows DLL
            auto size = reinterpret_cast<DWORD(WINAPI*)(LPCWSTR, LPDWORD)>(GetProcAddress(module, "GetFileVersionInfoSizeW"));
            Require(size != nullptr, "GetFileVersionInfoSizeW is exported");
            DWORD handle = 0;
            Require(size(L"C:\\Windows\\System32\\kernel32.dll", &handle) > 0, "the call is forwarded");
        }
        Require(FreeLibrary(module) != 0, "FreeLibrary");
    }
    Wait(waits);
    std::printf("dynamic ok: %d loads\n", cycles);
    return 0;
}
