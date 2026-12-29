#pragma once
// Forwarding to the Windows version.dll. It is loaded by full path on first use, never in DllMain, where the loader
// lock is held and loading a library can deadlock.
#include <windows.h>

// The 17 exports of the Windows version.dll, in its own order. One list feeds the table, the names and the tests.
#define DS2VR_VERSION_EXPORTS(X)                                                                                      \
    X(GetFileVersionInfoA) X(GetFileVersionInfoByHandle) X(GetFileVersionInfoExA) X(GetFileVersionInfoExW)         \
    X(GetFileVersionInfoSizeA) X(GetFileVersionInfoSizeExA) X(GetFileVersionInfoSizeExW)                           \
    X(GetFileVersionInfoSizeW) X(GetFileVersionInfoW) X(VerFindFileA) X(VerFindFileW) X(VerInstallFileA)            \
    X(VerInstallFileW) X(VerLanguageNameA) X(VerLanguageNameW) X(VerQueryValueA) X(VerQueryValueW)

namespace ds2vr {

enum class Export : unsigned {
#define DS2VR_X(name) name,
    DS2VR_VERSION_EXPORTS(DS2VR_X)
#undef DS2VR_X
    Count
};

inline constexpr const char* kExportNames[] = {
#define DS2VR_X(name) #name,
    DS2VR_VERSION_EXPORTS(DS2VR_X)
#undef DS2VR_X
};

// <folder>\version.dll with every export looked up once. A folder that has none leaves every entry null.
class RealVersion {
public:
    explicit RealVersion(const wchar_t* folder);
    FARPROC Find(Export which) const { return procs_[static_cast<unsigned>(which)]; }
    DWORD error() const { return error_; }  // 0, or what Windows said when the library did not load

private:
    FARPROC procs_[static_cast<unsigned>(Export::Count)] = {};
    DWORD error_ = 0;
};

// The function of the Windows version.dll in System32, or null when it cannot be had. The first call loads the
// library. Any thread may call it at any time, also from inside another DLL's DllMain.
FARPROC Resolve(Export which);

}  // namespace ds2vr
