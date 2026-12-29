#include "loader/finder.h"

#include <windows.h>

#include <span>

#include "decima/locate.h"
#include "decima/scan.h"
#include "loader/gate.h"

namespace ds2vr {
namespace {

// The executable as Windows would load it, which nobody has written to. It stays for the next one; its pages cost no memory.
std::span<const std::uint8_t> Untouched() {
    static const std::span<const std::uint8_t> image = []() -> std::span<const std::uint8_t> {
        wchar_t path[2048];
        const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        if (!length || length == std::size(path)) return {};
        const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) return {};
        const HANDLE map = CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, nullptr);
        CloseHandle(file);
        if (!map) return {};
        const void* view = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
        CloseHandle(map);
        if (!view) return {};
        return {static_cast<const std::uint8_t*>(view), RangeOf(static_cast<HMODULE>(const_cast<void*>(view))).size};
    }();
    return image;
}

}  // namespace

void* Find(const decima::Signature& signature, const Gate& gate, std::string& why) {
    const auto found = decima::LocateAll(Untouched(), {&signature, 1}, why);
    if (found.empty()) return nullptr;
    auto* address = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr)) + found.front();
    if (gate.Hooked(address)) return address;
    const auto pattern = decima::ParsePattern(signature.pattern);
    if (decima::FindExactlyOne({address, pattern->bytes.size()}, *pattern).found == decima::Found::kOne) return address;
    why = std::string(signature.name) + " has other bytes in the running game than in its file";
    return nullptr;
}

}  // namespace ds2vr
