#include "app.h"
#include "page_window.h"

#include <windows.h>
#include <objbase.h>

#include "loader/game_record.h"
#include "names.h"

// Check a freshly extracted package without opening a browser, consulting Steam or touching user data.
static int VerifyPackage() try {
    std::wstring path(32768, L'\0');
    const auto size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!size || size >= path.size()) return ERROR_BAD_PATHNAME;
    path.resize(size);
    const auto manual = player::fs::path(path).parent_path() / L"Manual";
    player::RequireLocal(manual);
    const auto embedded = player::Asset(101);
    if (player::Read(manual / player::kProxy, embedded.size()) != embedded) return ERROR_INVALID_DATA;
    // Assemble the same page and load the same fonts and icon used by the normal entry point.
    if (player::Page("verify").empty()) return ERROR_INVALID_DATA;
    for (int id = 107; id <= 110; ++id) (void)player::Asset(id);
    return ERROR_SUCCESS;
} catch (...) {
    return ERROR_INVALID_DATA;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int) {
    const auto startup = player::StartFor(arguments ? arguments : L"");
    if (startup == player::Startup::Verify) return VerifyPackage();
    if (startup == player::Startup::Invalid) return ERROR_BAD_ARGUMENTS;
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int result = 0;
    try {
        const auto saves = player::Documents();
        const auto home = player::Data();
        player::Create(home);
        player::App app({{}, saves, home, ds2vr::game::kExe, player::kProxy, player::Asset(101),
                         ds2vr::game::kBuilds, player::Running}, player::DisplayCard());
        player::Serve(app, player::OpenPlayerPage);
    } catch (...) {
        MessageBoxW(nullptr, L"Could not open DS2 VR. Check the extracted files and Windows folders.\n"
                             L"Não foi possível abrir o DS2 VR. Confira os arquivos extraídos e as pastas do Windows.",
                    L"DS2 VR Player", MB_OK | MB_ICONERROR);
        result = 1;
    }
    if (SUCCEEDED(initialized)) CoUninitialize();
    return result;
}
