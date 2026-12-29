// The 17 forwarders, without the DLL: this program holds them itself and answers for the Windows library. First as if
// it could not be loaded, then as if each export had its own function, to prove no export calls another's.
#include <windows.h>

#include <array>
#include <functional>
#include <iostream>
#include <string>
#include <utility>

#include "common.h"
#include "loader/forward.h"

extern "C" BOOL WINAPI GetFileVersionInfoByHandle(DWORD, HANDLE, LPVOID*, PDWORD);  // not in the SDK headers

namespace {

template <unsigned N>
DWORD WINAPI Answer() {
    return 1000 + N;
}

template <size_t... N>
std::array<FARPROC, sizeof...(N)> Answers(std::index_sequence<N...>) {
    return {reinterpret_cast<FARPROC>(&Answer<N>)...};
}

const auto kAnswers = Answers(std::make_index_sequence<static_cast<size_t>(ds2vr::Export::Count)>());
bool g_found = false;

struct Call {
    const char* name;
    std::function<DWORD()> call;
    DWORD failure;  // what the function documents for "could not do it"
};

// Arguments are null or zero: the forwarders must not touch them, only pass them on.
#define CALL(name, failure, ...) {#name, [] { return static_cast<DWORD>(name(__VA_ARGS__)); }, static_cast<DWORD>(failure)}

const Call kCalls[] = {
    CALL(GetFileVersionInfoA, FALSE, nullptr, 0, 0, nullptr),
    CALL(GetFileVersionInfoByHandle, FALSE, 0, nullptr, nullptr, nullptr),
    CALL(GetFileVersionInfoExA, FALSE, 0, nullptr, 0, 0, nullptr),
    CALL(GetFileVersionInfoExW, FALSE, 0, nullptr, 0, 0, nullptr),
    CALL(GetFileVersionInfoSizeA, 0, nullptr, nullptr),
    CALL(GetFileVersionInfoSizeExA, 0, 0, nullptr, nullptr),
    CALL(GetFileVersionInfoSizeExW, 0, 0, nullptr, nullptr),
    CALL(GetFileVersionInfoSizeW, 0, nullptr, nullptr),
    CALL(GetFileVersionInfoW, FALSE, nullptr, 0, 0, nullptr),
    CALL(VerFindFileA, VFF_BUFFTOOSMALL, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr),
    CALL(VerFindFileW, VFF_BUFFTOOSMALL, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr),
    CALL(VerInstallFileA, VIF_CANNOTREADSRC, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr),
    CALL(VerInstallFileW, VIF_CANNOTREADSRC, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr),
    CALL(VerLanguageNameA, 0, 0, nullptr, 0),
    CALL(VerLanguageNameW, 0, 0, nullptr, 0),
    CALL(VerQueryValueA, FALSE, nullptr, nullptr, nullptr, nullptr),
    CALL(VerQueryValueW, FALSE, nullptr, nullptr, nullptr, nullptr),
};

}  // namespace

namespace ds2vr {
FARPROC Resolve(Export which) { return g_found ? kAnswers[static_cast<unsigned>(which)] : nullptr; }
}  // namespace ds2vr

int main() {
    using loadertest::Require;
    Require(std::size(kCalls) == static_cast<size_t>(ds2vr::Export::Count), "every export has a call here");
    for (unsigned i = 0; i < std::size(kCalls); ++i) {
        const Call& call = kCalls[i];
        Require(std::string(call.name) == ds2vr::kExportNames[i], std::string("same order as the export list: ") + call.name);

        g_found = false;
        SetLastError(0);
        Require(call.call() == call.failure, std::string(call.name) + " fails the documented way without the Windows DLL");
        Require(GetLastError() == ERROR_PROC_NOT_FOUND, std::string(call.name) + " says why");

        g_found = true;
        Require(call.call() == 1000 + i, std::string(call.name) + " calls its own function in the Windows DLL");
    }
    std::cout << "[PASS] All 17 exports forward to their own function and fail the documented way.\n";
    return 0;
}
