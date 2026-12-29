#include "loader/startup.h"

#include "loader/sha256.h"

namespace ds2vr {

bool RunStartup(const std::wstring& exe_path, std::span<const Build> builds, Log& log, StartFn start) {
    const std::string exe = Utf8(exe_path.substr(exe_path.find_last_of(L"\\/") + 1));
    DWORD error = 0;
    std::uint64_t size = 0;
    std::string hash;
    if (!FileSize(exe_path.c_str(), size, error) ||
        (SizeIsKnown(builds, size) && !Sha256Hex(exe_path.c_str(), hash, error))) {
        log.Line(UnreadableLine(exe, error));
        return false;
    }
    const Build* build = Identify(builds, size, hash);
    if (!build) {
        log.Line(UnknownLine(exe, builds, size, hash));
        return false;
    }
    log.Line(ReadyLine(exe, *build));
    return start(log);
}

}  // namespace ds2vr
