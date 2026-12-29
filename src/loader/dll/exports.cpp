// The 17 exports of the Windows version.dll. Each one calls the same function in the real DLL. If that cannot be had
// it fails the way the function documents, with ERROR_PROC_NOT_FOUND, instead of crashing the game.
#include "loader/forward.h"

namespace {

template <class T>
T Failed(T value) {
    SetLastError(ERROR_PROC_NOT_FOUND);
    return value;
}

}  // namespace

#define FORWARD(ret, name, params, args, failure)                                              \
    extern "C" ret WINAPI name params {                                                         \
        using Function = ret(WINAPI*) params;                                                   \
        auto* real = reinterpret_cast<Function>(ds2vr::Resolve(ds2vr::Export::name));          \
        return real ? real args : Failed<ret>(failure);                                         \
    }

FORWARD(BOOL, GetFileVersionInfoA, (LPCSTR file, DWORD handle, DWORD length, LPVOID data),
        (file, handle, length, data), FALSE)
FORWARD(BOOL, GetFileVersionInfoByHandle, (DWORD flags, HANDLE file, LPVOID* data, PDWORD length),
        (flags, file, data, length), FALSE)
FORWARD(BOOL, GetFileVersionInfoExA, (DWORD flags, LPCSTR file, DWORD handle, DWORD length, LPVOID data),
        (flags, file, handle, length, data), FALSE)
FORWARD(BOOL, GetFileVersionInfoExW, (DWORD flags, LPCWSTR file, DWORD handle, DWORD length, LPVOID data),
        (flags, file, handle, length, data), FALSE)
FORWARD(DWORD, GetFileVersionInfoSizeA, (LPCSTR file, LPDWORD handle), (file, handle), 0)
FORWARD(DWORD, GetFileVersionInfoSizeExA, (DWORD flags, LPCSTR file, LPDWORD handle), (flags, file, handle), 0)
FORWARD(DWORD, GetFileVersionInfoSizeExW, (DWORD flags, LPCWSTR file, LPDWORD handle), (flags, file, handle), 0)
FORWARD(DWORD, GetFileVersionInfoSizeW, (LPCWSTR file, LPDWORD handle), (file, handle), 0)
FORWARD(BOOL, GetFileVersionInfoW, (LPCWSTR file, DWORD handle, DWORD length, LPVOID data),
        (file, handle, length, data), FALSE)
FORWARD(DWORD, VerFindFileA,
        (DWORD flags, LPCSTR file, LPCSTR windows_dir, LPCSTR app_dir, LPSTR current_dir, PUINT current_length,
         LPSTR dest_dir, PUINT dest_length),
        (flags, file, windows_dir, app_dir, current_dir, current_length, dest_dir, dest_length), VFF_BUFFTOOSMALL)
FORWARD(DWORD, VerFindFileW,
        (DWORD flags, LPCWSTR file, LPCWSTR windows_dir, LPCWSTR app_dir, LPWSTR current_dir, PUINT current_length,
         LPWSTR dest_dir, PUINT dest_length),
        (flags, file, windows_dir, app_dir, current_dir, current_length, dest_dir, dest_length), VFF_BUFFTOOSMALL)
FORWARD(DWORD, VerInstallFileA,
        (DWORD flags, LPCSTR source, LPCSTR dest, LPCSTR source_dir, LPCSTR dest_dir, LPCSTR current_dir, LPSTR temp,
         PUINT temp_length),
        (flags, source, dest, source_dir, dest_dir, current_dir, temp, temp_length), VIF_CANNOTREADSRC)
FORWARD(DWORD, VerInstallFileW,
        (DWORD flags, LPCWSTR source, LPCWSTR dest, LPCWSTR source_dir, LPCWSTR dest_dir, LPCWSTR current_dir,
         LPWSTR temp, PUINT temp_length),
        (flags, source, dest, source_dir, dest_dir, current_dir, temp, temp_length), VIF_CANNOTREADSRC)
FORWARD(DWORD, VerLanguageNameA, (DWORD language, LPSTR text, DWORD length), (language, text, length), 0)
FORWARD(DWORD, VerLanguageNameW, (DWORD language, LPWSTR text, DWORD length), (language, text, length), 0)
FORWARD(BOOL, VerQueryValueA, (LPCVOID block, LPCSTR sub_block, LPVOID* buffer, PUINT length),
        (block, sub_block, buffer, length), FALSE)
FORWARD(BOOL, VerQueryValueW, (LPCVOID block, LPCWSTR sub_block, LPVOID* buffer, PUINT length),
        (block, sub_block, buffer, length), FALSE)
