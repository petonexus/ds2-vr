#include "loader/controller_compatibility.h"

#include <atomic>
#include <string_view>

#include "loader/gate.h"

namespace ds2vr {
namespace {

using GetFactory = HRESULT(WINAPI*)(void* name, REFIID iid, void** factory);  // the name is an HSTRING
using GetText = const wchar_t*(WINAPI*)(void* name, UINT32* length);
std::atomic<void*> real_factory{};
std::atomic<std::uint64_t> blocked{};
GetText text_of = nullptr;

HRESULT WINAPI FactoryButForPads(void* name, REFIID iid, void** factory) {
    const auto original = reinterpret_cast<GetFactory>(real_factory.load());
    UINT32 length = 0;
    const auto* text = text_of(name, &length);
    if (text && std::wstring_view(text, length).starts_with(L"Windows.Gaming.Input.")) {
        if (factory) *factory = nullptr;
        ++blocked;
        return REGDB_E_CLASSNOTREG;
    }
    return original(name, iid, factory);
}

}  // namespace

bool PreferXInput(std::string& why) {
    // Keep the runtime loaded with the hook. Requests already made before startup cannot be redirected.
    static const HMODULE runtime = LoadLibraryW(L"combase.dll");
    if (real_factory) return true;
    text_of = runtime ? reinterpret_cast<GetText>(GetProcAddress(runtime, "WindowsGetStringRawBuffer")) : nullptr;
    void* target = text_of ? reinterpret_cast<void*>(GetProcAddress(runtime, "RoGetActivationFactory")) : nullptr;
    if (!target) {
        why = "there is no Windows Runtime";
        return false;
    }
    if (Patch(target, reinterpret_cast<void*>(FactoryButForPads), real_factory, why)) return true;
    real_factory = nullptr;
    return false;
}

std::uint64_t BlockedGamepadRequests() { return blocked.load(); }

}  // namespace ds2vr
