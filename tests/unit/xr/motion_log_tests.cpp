// The log of the player's motion: what goes in comes out, and neither a slow nor a broken disk reaches the XR thread.
#include "xr/motion_log.h"

#include <windows.h>
#include <winioctl.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <thread>
#include <vector>

#include "xr/body_feed.h"

namespace {

using xr::MotionLog;
using namespace xr::motion;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "motion log: %s\n", what);
    std::exit(1);
}

struct Disk {
    std::vector<char> bytes;
    int writes = 0, fail_at = 0;
    DWORD error = ERROR_DISK_FULL;
    std::shared_future<void> stall;  // holds every write but the header's
};

bool Write(void* target, const void* bytes, std::uint32_t size) {
    auto& disk = *static_cast<Disk*>(target);
    if (disk.writes++ && disk.stall.valid()) disk.stall.wait();
    if (disk.fail_at && disk.writes >= disk.fail_at) {
        SetLastError(disk.error);
        return false;
    }
    const auto* from = static_cast<const char*>(bytes);
    disk.bytes.insert(disk.bytes.end(), from, from + size);
    return true;
}

void Says(std::string_view status, const char* what) {
    if (MotionLog::status.load() == status) return;
    std::fprintf(stderr, "motion log: %s, but the status is %s\n", what, MotionLog::status.load());
    std::exit(1);
}

Record Sample(std::uint32_t number) {
    Record record{};
    record.number = number;
    record.display_time = 1'000'000'000LL + number * 11'111'111LL;
    record.head = {.1f, 1.7f, float(number), 0, 0, 0, 1};
    record.hands[1].grip.x = number * .001f;
    record.hands[0].trigger = .5f;
    record.marks[0] = {Gesture::Reload, Outcome::Refused, Reason::OtherWeapon, 0};
    return record;
}

Record At(const std::vector<char>& bytes, std::size_t index) {
    Record record;
    std::memcpy(&record, bytes.data() + sizeof(Header) + index * sizeof(Record), sizeof(Record));
    return record;
}

std::size_t Records(const Disk& disk) { return (disk.bytes.size() - sizeof(Header)) / sizeof(Record); }

void RoundTrip() {
    Disk disk;
    MotionLog log;
    Check(!log.Push(Sample(0)), "nothing is taken before the start");
    Check(log.Start(&Write, &disk), "starts");
    Check(!log.Start(&Write, &disk), "a second start is refused");
    Says("recording", "it runs");
    // More than one turn of the ring, so the writer also meets its end.
    constexpr std::uint32_t kFrames = MotionLog::kRing * 2 + 100;
    for (std::uint32_t n = 0; n < kFrames;) {
        if (log.Push(Sample(n))) ++n;
        else std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    log.Stop();
    Check(!log.Push(Sample(0)), "nothing is taken after the stop");
    Says("off", "a log that was stopped has no complaint");
    Header header;
    std::memcpy(&header, disk.bytes.data(), sizeof(header));
    Check(!std::memcmp(header.magic, "DS2MOVE", 8) && header.version == MotionLog::kVersion &&
              header.header_size == sizeof(Header) && header.record_size == sizeof(Record), "the header names the format");
    Check(header.qpc > 0 && header.qpc_hz > 0 && header.tick_ms > 0 && header.unix_ns > 1'700'000'000'000'000'000LL, "and the clocks");
    Check(Records(disk) == kFrames, "every record is on disk");
    for (std::uint32_t n = 0; n < kFrames; ++n) {
        const auto read = At(disk.bytes, n), sent = Sample(n);
        Check(!std::memcmp(&read, &sent, sizeof(Record)), "what is read is what was written, in order");
    }
}

void Stalled() {
    std::promise<void> open;
    Disk disk;
    disk.stall = open.get_future().share();
    MotionLog log;
    Check(log.Start(&Write, &disk), "starts before the disk stalls");
    const auto began = std::chrono::steady_clock::now();
    for (std::uint32_t n = 0; n < MotionLog::kRing + 500; ++n) log.Push(Sample(n));
    const auto spent = std::chrono::steady_clock::now() - began;
    Check(log.dropped() == 500, "a full ring drops the frames it has no room for");
    Check(spent < std::chrono::seconds(1), "and never waits for the disk");
    open.set_value();
    log.Stop();
    Check(Records(disk) == MotionLog::kRing && At(disk.bytes, MotionLog::kRing - 1).number == MotionLog::kRing - 1, "the frames before are kept");
}

void Limit() {
    Disk disk;
    MotionLog log;
    Check(log.Start(&Write, &disk, sizeof(Header) + 10 * sizeof(Record) + 100), "starts with room for ten");
    for (std::uint32_t n = 0; n < 50; ++n) log.Push(Sample(n));
    log.Stop();
    Says("size_cap", "the limit ended it");
    Check(Records(disk) == 10 && disk.bytes.size() == sizeof(Header) + 10 * sizeof(Record), "the limit holds, on a whole record");
    Check(MotionLog::kLimit > 90ull * 7200 * sizeof(Record), "two hours at 90 Hz fit");
}

void Broken() {
    Disk header;
    header.fail_at = 1;
    MotionLog none;
    Check(!none.Start(&Write, &header) && !none.active() && !none.Push(Sample(0)), "a disk that refuses the header leaves no log");
    Says("disk_full", "the header found no room");
    Disk disk;
    disk.fail_at = 2;
    disk.error = ERROR_WRITE_FAULT;
    MotionLog log;
    Check(log.Start(&Write, &disk), "starts on a disk that will fail");
    Check(log.Push(Sample(0)), "takes a frame");
    for (int n = 0; n < 200 && log.active(); ++n) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    Check(!log.active() && !log.Push(Sample(1)), "a failed write ends the log by itself");
    log.Stop();
    Says("disk_error", "the write failed, and stopping keeps the reason");
    Check(!Records(disk), "and nothing follows it");
    Disk full;
    full.fail_at = 2;
    MotionLog last;
    Check(last.Start(&Write, &full) && last.Push(Sample(0)), "starts on a disk that will fill");
    last.Stop();
    Says("disk_full", "the disk filled");
}

// The whole way, as the session does it: the folder of the run, the raw controllers, a mark and the state of the feed.
void Session() {
    const auto folder = std::filesystem::temp_directory_path() / ("motion-log-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(folder);
    SetEnvironmentVariableW(L"DS2VR_HEADSET", nullptr);
    xr::StartMotionLog();
    Check(std::filesystem::is_empty(folder), "no headset session, no log");
    SetEnvironmentVariableW(L"DS2VR_HEADSET", folder.c_str());
    xr::BodyFeed feed([](const std::string&) { return std::string("{\"ok\": false}"); });
    xr::StereoFrame frame{};
    for (auto& view : frame.views) view.pose = {{0, 0, 0, 1}, {0, 1.7f, 0}};
    frame.display_time = 42;
    frame.view_tick = 77;
    xr::ControllerFrame hands;
    hands.focused = hands.input.right.active = hands.input.right.primary = true;
    hands.input.right.squeeze = .75f;
    hands.pose.right.grip = {true, true, {{0, 0, 0, 1}, {.3f, 1.1f, -.4f}}};
    for (int run = 0; run < 2; ++run) {
        xr::StartMotionLog();
        xr::BeginMotion(frame, hands);
        xr::MarkGestures(false, true, false, false, false, false, false);
        feed.EndMotion(5, true, false);
        feed.EndMotion(6, true, false);  // no second record for one frame
        xr::StopMotionLog();
    }
    for (const auto* name : {"motion-1.bin", "motion-2.bin"}) {  // a swapped mod does not write over the first
        std::ifstream in(folder / name, std::ios::binary);
        const std::vector<char> bytes{std::istreambuf_iterator<char>(in), {}};
        Check(bytes.size() == sizeof(Header) + sizeof(Record), "one frame, one record");
        const auto read = At(bytes, 0);
        Check(read.display_time == 42 && read.tick_ms == 77 && read.head.y > 1.69f && read.head.y < 1.71f, "the clocks and the head");
        Check(read.hands[1].grip.x == .3f && read.hands[1].grip.qw == 1 && read.hands[1].squeeze == .75f, "the hand");
        Check(read.buttons == (1u << 31 | 1u << 12 | 1u << 17 | 1u << 20 | 1u << 21), "the buttons and the tracked flags");
        Check(read.gun == 5 && read.state == kFlat, "the state");
        Check(read.marks[0].gesture == Gesture::Recall && read.marks[0].outcome == Outcome::Refused &&
                  read.marks[0].reason == Reason::HandsNotFree && read.marks[1].gesture == Gesture::None, "the refused gesture");
    }
    Says("off", "both logs were stopped");
    // The earlier logs of this run already took all the room. The big one is only a length, with nothing on the disk.
    const auto big = folder / "motion-3.bin";
    const auto file = CreateFileW(big.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD unused = 0;
    Check(DeviceIoControl(file, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &unused, nullptr), "a sparse file");
    CloseHandle(file);
    std::filesystem::resize_file(big, MotionLog::kLimit - 3 * sizeof(Header) - 2 * sizeof(Record));  // room for a header only
    xr::StartMotionLog();
    Says("size_cap", "no room is left for another log");
    Check(!MotionLog::current && !std::filesystem::exists(folder / "motion-4.bin"), "and no empty file is left behind");
    xr::StopMotionLog();
    Says("size_cap", "the reason outlives the stop");
    std::filesystem::remove_all(folder);
}

}  // namespace

int main() {
    RoundTrip();
    Stalled();
    Limit();
    Broken();
    Session();
    std::puts("motion log ok");
}
