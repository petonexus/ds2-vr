// DS2 1.10.89.0 only. Development asks for it and vouches for the file; the players' DLL looks at the file itself.
#include <windows.h>

#include <array>
#include <span>
#include <string_view>

#include "decima/render_trial.h"
#include "loader/game_record.h"
#include "loader/gate.h"
#include "loader/plain_sha256.h"
#include "loader/secondary_views.h"

namespace ds2vr {
namespace {
using namespace decima::stereo;

// No game thread has entered the executable at static attach. Keep all target pages non-executable
// while their private copies are being updated. Never make the executable on disk writable.
struct RendererPages {
    std::uint8_t* image;
    struct Page { void* address; DWORD protection; };
    std::array<Page, 2 * kAdjustments.size()> saved{};
    std::size_t count = 0;
    DWORD size = 0;

    bool Include(std::uint32_t rva) noexcept {
        void* address = image + rva - rva % size;
        for (std::size_t i = 0; i < count; ++i) if (saved[i].address == address) return true;
        MEMORY_BASIC_INFORMATION region{};
        if (count == saved.size() || !VirtualQuery(address, &region, sizeof(region)) ||
            region.AllocationBase != image || region.Type != MEM_IMAGE || region.State != MEM_COMMIT ||
            (region.Protect != PAGE_EXECUTE_READ && region.Protect != PAGE_EXECUTE_WRITECOPY)) return false;
        DWORD previous{};
        if (!VirtualProtect(address, size, PAGE_WRITECOPY, &previous)) return false;
        saved[count++] = {address, previous};
        return previous == region.Protect;
    }
    bool Open() noexcept {
        SYSTEM_INFO system{};
        GetSystemInfo(&system);
        size = system.dwPageSize;
        if (!size || size < kMaxAdjustmentSize) return false;
        for (const auto& entry : kAdjustments) {
            const auto first = entry.signature_rva + entry.offset;
            if (!Include(first) || !Include(first + entry.size - 1)) return false;
        }
        return true;
    }
    bool Flush() noexcept {
        for (std::size_t i = 0; i < count; ++i) {
            if (!FlushInstructionCache(GetCurrentProcess(), saved[i].address, size)) return false;
        }
        return true;
    }
    bool Close() noexcept {
        bool ok = true;
        while (count) {
            const auto page = saved[--count];
            DWORD old{};
            if (!VirtualProtect(page.address, size, page.protection, &old)) ok = false;
        }
        return ok;
    }
};

#if defined(DS2VR_TRIAL_HOST)
bool RequestedForRecognizedBuild(const char* option) noexcept {
    // The runner identifies the file by size and SHA-256 immediately before creating the private child.
    // Only the matching development binary accepts the digest, and only for a static DLL import.
    char requested[65]{};
    if (GetEnvironmentVariableA(option, requested, 65) != 64 ||
        !(GetEnvironmentVariableW(L"XRSIM_DIR", nullptr, 0) || GetEnvironmentVariableW(L"DS2VR_HEADSET", nullptr, 0)) ||
        !GetEnvironmentVariableW(L"DS2VR_MOD", nullptr, 0)) return false;
    for (const auto& build : game::kBuilds) {
        if (build.version == "1.10.89.0" && build.sha256 == std::string_view(requested, 64)) return true;
    }
    return false;
}

bool Recognized() noexcept { return RequestedForRecognizedBuild("DS2VR_DUAL_VIEW_BUILD"); }
#else
// The whole file, byte by byte, before the first change. About half a second, once, and only for a file of the right size.
// PrepareTrial then compares every place it changes, so a build with other places stays as it is.
// Only kernel32: this runs under the loader lock.
bool Recognized() noexcept {
    wchar_t path[2048];
    const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (!length || length >= std::size(path)) return false;
    const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool known = false;
    for (const auto& build : game::kBuilds) {
        if (!GetFileSizeEx(file, &size) || static_cast<std::uint64_t>(size.QuadPart) != build.size) continue;
        static std::array<std::uint8_t, 1 << 18> part;
        PlainSha256 hash;
        DWORD got = 0;
        while (ReadFile(file, part.data(), static_cast<DWORD>(part.size()), &got, nullptr) && got) hash.Add(std::span(part).first(got));
        known = hash.Is(build.sha256);
        break;
    }
    CloseHandle(file);
    return known;
}
#endif

}  // namespace

bool PrepareSecondaryViews() noexcept {
    if (!Recognized()) return true;
    const auto range = RangeOf(GetModuleHandleW(nullptr));
    if (!range.from || !range.size) return true;
    auto* base = reinterpret_cast<std::uint8_t*>(range.from);
    RendererPages pages{base};
    const auto result = PrepareTrial(std::span(base, range.size), pages);
    secondary_views_prepared = result == TrialResult::Paired;
#if defined(DS2VR_TRIAL_HOST)
    native_graphics_requested = secondary_views_prepared && RequestedForRecognizedBuild("DS2VR_NATIVE_GRAPHICS");
    advanced_graphics_requested = native_graphics_requested && GetEnvironmentVariableW(L"DS2VR_HEADSET", nullptr, 0) &&
                                  RequestedForRecognizedBuild("DS2VR_ADVANCED_GRAPHICS");
#else
    native_graphics_requested = secondary_views_prepared;
#endif
    return result != TrialResult::Unsafe;
}

}  // namespace ds2vr
