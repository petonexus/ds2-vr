// What development builds do with the mod: follow its DLL, and answer the tools.
#include <winsock2.h>
#include "loader/live/command.h"
#include "loader/live/pipe.h"
#include "loader/live/present_probe.h"
#include "loader/live/quiet.h"
#include "loader/presented.h"
#include "loader/run.h"
#include "loader/secondary_views.h"
#include "loader/vr_graphics.h"

namespace ds2vr {
namespace {

// Deny new Winsock sockets for the lifetime of a development host. The launcher also checks a firewall
// block before process creation, covering calls before the loader starts and paths outside Winsock.
SOCKET WSAAPI Denied(int, int, int) {
    WSASetLastError(WSAEACCES);
    return INVALID_SOCKET;
}
SOCKET WSAAPI DeniedA(int, int, int, LPWSAPROTOCOL_INFOA, GROUP, DWORD) { return Denied(0, 0, 0); }
SOCKET WSAAPI DeniedW(int, int, int, LPWSAPROTOCOL_INFOW, GROUP, DWORD) { return Denied(0, 0, 0); }

bool Offline(std::string& why) {
    std::atomic<void*> unused{};
    const auto module = GetModuleHandleW(L"ws2_32.dll");
    const auto deny = [&](const char* name, auto function) {
        return Patch(reinterpret_cast<void*>(GetProcAddress(module, name)), reinterpret_cast<void*>(function), unused, why);
    };
    return module && deny("socket", Denied) && deny("WSASocketA", DeniedA) && deny("WSASocketW", DeniedW);
}

// DS2VR_MOD names another DLL than the one built beside this host.
std::filesystem::path FirstDll() {
    wchar_t path[2048];
    const DWORD length = GetEnvironmentVariableW(L"DS2VR_MOD", path, static_cast<DWORD>(std::size(path)));
    return length > 0 && length < std::size(path) ? path : L"" DS2VR_MOD_DLL;
}

Live* g_live = nullptr;

DWORD WINAPI Serve(void* context) {
    Live& live = *static_cast<Live*>(context);
    ServePipe([&live](const std::string& request) { return Respond(live, request); }, live.host.log());
    return 0;
}

}  // namespace

void RunMod(Host& host) {
    std::string why;
    if (!Offline(why)) {
        host.log().Line("no development session: cannot block sockets: " + why);
        return;
    }
    if (native_graphics_requested && !PrepareGraphics(why)) {
        host.log().Line("native graphics trial unavailable: " + why);
    }
    KeepQuiet(host.log());
    StartPresentProbe();
    // Never destroyed: the threads that answer use them until the process ends.
    auto* live = new Live{host, *new Reloader(host, FirstDll())};
    g_live = live;
    host.Offer(live::kPresented, PresentedPlace());
    host.AnswerWith([](const char* request, char* answer, std::size_t size) {
        std::snprintf(answer, size, "%s", RespondAlone(*g_live, request).c_str());
    });
    if (const HANDLE thread = CreateThread(nullptr, 0, Serve, live, 0, nullptr)) CloseHandle(thread);
    for (;; Sleep(50)) {
        host.Tend();
        TendPresentProbe();
        live->reloader.Poll();
    }
}

}  // namespace ds2vr
