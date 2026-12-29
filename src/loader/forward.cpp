#include "loader/forward.h"

#include <atomic>
#include <string>

namespace ds2vr {

RealVersion::RealVersion(const wchar_t* folder) {
    if (!folder || !*folder) {
        error_ = ERROR_PATH_NOT_FOUND;
        return;
    }
    // By full path, so the copy beside the game is never found instead of the real one.
    HMODULE real = LoadLibraryW((std::wstring(folder) + L"\\version.dll").c_str());
    if (!real) {
        error_ = GetLastError();
        return;
    }
    for (unsigned i = 0; i < static_cast<unsigned>(Export::Count); ++i) {
        procs_[i] = GetProcAddress(real, kExportNames[i]);
    }
}

FARPROC Resolve(Export which) {
    // Threads that arrive together each load the library, and the first to finish is kept; Windows only counts the uses.
    // Making them wait for one another could freeze the game: a thread inside another DLL's DllMain holds the loader
    // lock that LoadLibrary needs, and would wait here for the thread that waits for it.
    static std::atomic<const RealVersion*> known{nullptr};
    const RealVersion* real = known.load(std::memory_order_acquire);
    if (!real) {
        wchar_t folder[MAX_PATH];
        const UINT length = GetSystemDirectoryW(folder, MAX_PATH);
        const auto* mine = new RealVersion(length > 0 && length < MAX_PATH ? folder : nullptr);
        if (known.compare_exchange_strong(real, mine, std::memory_order_acq_rel)) {
            real = mine;  // kept for the life of the process
        } else {
            delete mine;
        }
    }
    return real->Find(which);
}

}  // namespace ds2vr
