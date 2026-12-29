#include "loader/live/reload.h"

#include "live_contract.h"
#include "loader/faults.h"

namespace ds2vr {
namespace {

namespace fs = std::filesystem;

// Holds the file so that nobody can write to it meanwhile. Fails while the linker is writing.
class Held {
public:
    explicit Held(const fs::path& file)
        : handle_(CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)) {}
    ~Held() {
        if (*this) CloseHandle(handle_);
    }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;
    explicit operator bool() const { return handle_ != INVALID_HANDLE_VALUE; }
    BY_HANDLE_FILE_INFORMATION information() const {
        BY_HANDLE_FILE_INFORMATION found{};
        GetFileInformationByHandle(handle_, &found);
        return found;
    }

private:
    HANDLE handle_;
};

std::uint64_t Join(DWORD high, DWORD low) { return static_cast<std::uint64_t>(high) << 32 | low; }

// The game runs a copy, so the next build finds its file free. Copies a closed or crashed game left behind go first.
fs::path CopyFor(const fs::path& dll, int number) {
    const fs::path folder = dll.parent_path() / "live";
    std::error_code ignored;
    fs::create_directories(folder, ignored);
    if (number == 1) {
        for (const fs::directory_entry& old : fs::directory_iterator(folder, ignored)) {
            if (old.path().extension() == ".dll" && old.path().stem().wstring().starts_with(dll.stem().wstring() + L"-") &&
                fs::remove(old.path(), ignored)) fs::remove(fs::path(old.path()).replace_extension(".pdb"), ignored);
        }
    }
    return folder / (dll.stem().wstring() + L"-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                     std::to_wstring(number) + L".dll");
}

}  // namespace

Reloader::Reloader(Host& host, fs::path dll, Viewpoint::Camera camera)
    : host_(host), viewpoint_(host, std::move(camera)), dll_(std::move(dll)) {
    SaveFaults(host.folder());
}

fs::path Reloader::dll() {
    const std::lock_guard lock(lock_);
    return dll_;
}

void Reloader::Poll() {
    const std::unique_lock loading(loading_, std::try_to_lock);
    if (!loading || job_) return;  // queue builds stay fixed until the next explicit request
    WIN32_FILE_ATTRIBUTE_DATA now{};
    if (!GetFileAttributesExW(dll_.c_str(), GetFileExInfoStandard, &now)) return;
    const Stamp stamp{Join(now.ftLastWriteTime.dwHighDateTime, now.ftLastWriteTime.dwLowDateTime),
                      Join(now.nFileSizeHigh, now.nFileSizeLow)};
    if (stamp == tried_) return;
    std::string why;
    Take(why);
}

bool Reloader::Load(const fs::path& dll, std::string& why, bool job) {
    // A queue entry is consumed once. Let an active poll finish before selecting this build.
    // Only the short path lock below is shared with status requests.
    const std::lock_guard loading(loading_);
    job_ = job;
    {
        const std::lock_guard lock(lock_);
        dll_ = dll;
    }
    return Take(why);
}

bool Reloader::Take(std::string& why) {
    Version next;
    {
        const Held held(dll_);
        if (!held) {
            why = "the DLL is not there, or is still being written";
            return false;
        }
        const BY_HANDLE_FILE_INFORMATION found = held.information();
        tried_ = {Join(found.ftLastWriteTime.dwHighDateTime, found.ftLastWriteTime.dwLowDateTime),
                  Join(found.nFileSizeHigh, found.nFileSizeLow)};
        next.number = ++number_;
        next.file = CopyFor(dll_, next.number);
        if (!CopyFileW(dll_.c_str(), next.file.c_str(), FALSE)) {
            why = "the DLL cannot be copied: " + std::to_string(GetLastError());
            host_.log().Line(why);
            return false;
        }
        const auto pdb = fs::path(dll_).replace_extension(".pdb");
        const auto copy = fs::path(next.file).replace_extension(".pdb");
        if (!CopyFileW(pdb.c_str(), copy.c_str(), FALSE) && GetLastError() != ERROR_FILE_NOT_FOUND)
            host_.log().Line("could not copy the symbols");
    }
    const std::string name = "version " + std::to_string(next.number);
    next.module = LoadLibraryW(next.file.c_str());
    const DWORD error = GetLastError();
    const auto entry = next.module ? reinterpret_cast<live::Entry>(GetProcAddress(next.module, live::kEntry)) : nullptr;
    next.mod = entry ? entry(kLiveContract) : nullptr;
    const auto discard = [&] {
        if (next.module) FreeLibrary(next.module);
        DeleteFileW(next.file.c_str());
        DeleteFileW(fs::path(next.file).replace_extension(".pdb").c_str());
    };
    if (!next.mod) {
        why = !next.module ? name + " does not load: Windows error " + std::to_string(error)
              : !entry     ? name + " is not a build of the mod"
                           : name + " was built for another host: close the game, install again and open it";
        host_.log().Line(why);
        discard();
        return false;
    }
    // The version that goes lets go of the headset and of the renderer while the game still runs through it. It wakes
    // again if it stays after all.
    std::string ignored;
    host_.Ask("vr rest", ignored);
    struct ResumeViewpoint {
        Viewpoint& view;
        ~ResumeViewpoint() { view.AfterReload(); }
    } resume{viewpoint_};
    if (!viewpoint_.BeforeReload(why)) {
        host_.log().Line(why);
        discard();
        host_.Ask("vr wake", ignored);
        return false;
    }
    const bool changed = host_.Change(next, why, job_);
    if (!changed) host_.Ask("vr wake", ignored);
    return changed;
}

}  // namespace ds2vr
