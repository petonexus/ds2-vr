// The half of the motion log that only development has: it opens the file and writes it. It is compiled by itself, so that the
// DLL of the players, which never starts a log, does not link it.
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <new>
#include <string_view>
#include <system_error>

#include "xr/motion_log.h"

namespace xr {

namespace {
using motion::Header, motion::Record;

std::int64_t Counter() {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

Header MakeHeader() {
    Header header{};
    std::memcpy(header.magic, "DS2MOVE", 8);
    header.version = MotionLog::kVersion;
    header.header_size = sizeof(Header);
    header.record_size = sizeof(Record);
    header.process = GetCurrentProcessId();
    FILETIME wall{};
    GetSystemTimePreciseAsFileTime(&wall);
    header.qpc = Counter();
    header.tick_ms = GetTickCount64();
    constexpr std::int64_t kEpoch = 116'444'736'000'000'000;  // 1601 to 1970, in 100 ns
    header.unix_ns = ((static_cast<std::int64_t>(wall.dwHighDateTime) << 32 | wall.dwLowDateTime) - kEpoch) * 100;
    LARGE_INTEGER hz{};
    QueryPerformanceFrequency(&hz);
    header.qpc_hz = hz.QuadPart;
    return header;
}

bool WriteDisk(void* target, const void* bytes, std::uint32_t size) {
    DWORD written = 0;
    return WriteFile(target, bytes, size, &written, nullptr) && written == size;
}

// Right after the call that failed.
const char* DiskReason() {
    const auto error = GetLastError();
    return error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL ? "disk_full" : "disk_error";
}

HANDLE g_file = INVALID_HANDLE_VALUE;
}  // namespace

bool MotionLog::Start(Write write, void* target, std::uint64_t limit) {
    if (writer_.joinable() || limit < sizeof(Header)) return false;
    try {
        if (!ring_) ring_ = std::make_unique<std::array<Record, kRing>>();
        const auto header = MakeHeader();
        if (!write(target, &header, sizeof(header))) {
            status = DiskReason();
            return false;
        }
        write_ = write;
        target_ = target;
        left_ = limit - sizeof(header);
        stop_ = false;
        tail_ = head_.load();
        status = "recording";
        writer_ = std::thread([this] { Run(); });
    } catch (const std::exception&) {
        status = "start_failed";
        return false;  // no memory or no thread: the game goes on without a log
    }
    active_.store(true, std::memory_order_release);
    return true;
}

void MotionLog::Stop() {
    active_.store(false, std::memory_order_release);
    if (!writer_.joinable()) return;
    {
        const std::lock_guard lock(sleep_);
        stop_ = true;
    }
    wake_.notify_one();
    writer_.join();
    if (status.load() == std::string_view("recording")) status = "off";  // a log that ended by itself keeps its reason
}

// The writer looks by itself, so the XR thread has nobody to wake.
void MotionLog::Run() {
    for (bool last = false; !last;) {
        {
            std::unique_lock lock(sleep_);
            last = wake_.wait_for(lock, std::chrono::milliseconds(100), [&] { return stop_; });
        }
        if (!Drain()) {
            active_.store(false, std::memory_order_release);
            return;
        }
    }
}

bool MotionLog::Drain() {
    auto tail = tail_.load(std::memory_order_relaxed);
    const auto head = head_.load(std::memory_order_acquire);
    while (tail != head) {
        const auto from = tail % kRing;
        const auto count = (std::min)({head - tail, kRing - from, left_ / sizeof(Record)});
        if (!count || !write_(target_, &(*ring_)[from], static_cast<std::uint32_t>(count * sizeof(Record)))) {
            status = count ? DiskReason() : "size_cap";
            return false;
        }
        left_ -= count * sizeof(Record);
        tail_.store(tail += count, std::memory_order_release);
    }
    return true;
}

void StartMotionLog() {
    std::array<wchar_t, 1024> folder{};
    const auto length = GetEnvironmentVariableW(L"DS2VR_HEADSET", folder.data(), static_cast<DWORD>(folder.size()));
    if (!length || length >= folder.size() || g_file != INVALID_HANDLE_VALUE) return;
    // The mod can be swapped while the game runs. Each start has a file of its own, and all share the limit.
    MotionLog::status = "start_failed";
    std::uint64_t used = 0;
    for (int n = 1; n < 100; ++n) {
        const auto path = std::filesystem::path(folder.data()) / ("motion-" + std::to_string(n) + ".bin");
        std::error_code none;
        if (const auto size = std::filesystem::file_size(path, none); !none) {
            used += size;
            continue;
        }
        if (used + sizeof(Header) + sizeof(Record) > MotionLog::kLimit) {
            MotionLog::status = "size_cap";
            return;
        }
        g_file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (g_file == INVALID_HANDLE_VALUE) MotionLog::status = DiskReason();
        break;
    }
    if (g_file == INVALID_HANDLE_VALUE) return;
    auto*& log = MotionLog::current;  // not destroyed when the process ends: its thread is gone by then, maybe with the lock
    log = new (std::nothrow) MotionLog;
    if (!log || !log->Start(&WriteDisk, g_file, MotionLog::kLimit - used)) StopMotionLog();
}

void StopMotionLog() {
    delete MotionLog::current;
    MotionLog::current = nullptr;
    if (g_file != INVALID_HANDLE_VALUE) CloseHandle(g_file);
    g_file = INVALID_HANDLE_VALUE;
}

}  // namespace xr
