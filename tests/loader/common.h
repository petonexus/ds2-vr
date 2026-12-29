#pragma once
// What the loader test programs share.
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

namespace loadertest {

[[noreturn]] inline void Fail(const std::string& what) {
    std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    std::fflush(stderr);
    std::_Exit(1);
}

inline void Require(bool ok, const std::string& what) {
    if (!ok) Fail(what);
}

inline std::wstring PathOf(HMODULE module) {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
    Require(length > 0 && length < MAX_PATH, "GetModuleFileNameW");
    return std::wstring(path, length);
}

inline std::wstring FolderOf(const std::wstring& path) { return path.substr(0, path.find_last_of(L'\\')); }

inline bool SamePath(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

inline std::string ReadFile(const std::wstring& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The mod writes its log from another thread, so a program that stands in for the game waits for the line it expects.
inline bool WaitForText(const std::wstring& file, const std::string& text) {
    for (int i = 0; i < 500; ++i) {  // ten seconds
        if (ReadFile(file).find(text) != std::string::npos) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

// Arguments the hosts understand: "--wait-for <file beside the program> <text>" and "--wait-ms <n>".
struct Waits {
    std::wstring file;
    std::string text;
    int milliseconds = 0;
};

inline Waits ParseWaits(int argc, char** argv) {
    Waits waits;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--wait-for" && i + 2 < argc) {
            waits.file = FolderOf(PathOf(nullptr)) + L"\\" + std::wstring(argv[i + 1], argv[i + 1] + std::strlen(argv[i + 1]));
            waits.text = argv[i + 2];
            i += 2;
        } else if (arg == "--wait-ms" && i + 1 < argc) {
            waits.milliseconds = std::atoi(argv[++i]);
        }
    }
    return waits;
}

inline void Wait(const Waits& waits) {
    if (!waits.file.empty()) Require(WaitForText(waits.file, waits.text), "the log never said: " + waits.text);
    if (waits.milliseconds) Sleep(static_cast<DWORD>(waits.milliseconds));
}

}  // namespace loadertest
