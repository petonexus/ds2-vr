// Development only: the same mod as a DLL of its own, which the host swaps while the game runs. It also keeps the motion log of
// a headset session and the watch over the end of its frames, which the DLL of the players does not have.
#include <windows.h>

#include <cwchar>

#include "decima/fsr_input.h"
#include "ds2/mod.h"
#include "live_contract.h"
#include "xr/end_watch.h"
#include "xr/motion_log.h"

namespace {

bool NativeFsr() noexcept {
    return std::wcsstr(GetCommandLineW(), L" -noStreamline") && GetEnvironmentVariableW(L"DS2VR_NATIVE_GRAPHICS", nullptr, 0) == 65 &&
           GetEnvironmentVariableW(L"DS2VR_MOD", nullptr, 0) && GetEnvironmentVariableW(L"XRSIM_DIR", nullptr, 0) &&
           !GetEnvironmentVariableW(L"DS2VR_HEADSET", nullptr, 0) && GetModuleHandleW(L"xrsim.dll");
}

bool Start(const live::Host& host, char* why, std::size_t size) {
    decima::fsr::simulator = NativeFsr;
    xr::StartMotionLog();
    xr::StartEndWatch(host.log);
    if (ds2::TheMod().start(host, why, size)) return true;
    xr::StopEndWatch();
    xr::StopMotionLog();
    return false;
}

void Stop() {
    ds2::TheMod().stop();
    xr::StopEndWatch();
    xr::StopMotionLog();
}

}  // namespace

extern "C" __declspec(dllexport) const live::Mod* ds2vr_mod(std::uint32_t contract) {
    static const live::Mod mod{&Start, &Stop, ds2::TheMod().command};
    return contract == kLiveContract ? &mod : nullptr;
}
