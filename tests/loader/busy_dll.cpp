// A DLL that uses version.dll while Windows is still loading it, as the game's own libraries may. Its DllMain holds the
// loader lock for a moment so that another thread can make the first call to the proxy in the meantime.
#include <windows.h>

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    SetEvent(OpenEventW(EVENT_MODIFY_STATE, FALSE, L"ds2vr-loader-test-busy"));
    Sleep(500);
    DWORD handle = 0;
    return GetFileVersionInfoSizeW(L"C:\\Windows\\System32\\kernel32.dll", &handle) != 0;
}
