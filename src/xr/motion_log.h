// What the player's body did, frame by frame, for the reader in tools/motion_log.py. Development only: the DLL that players
// install never starts it. One fixed record per XR frame goes into a ring made beforehand, and a thread of its own writes the
// ring to disk. The XR thread never waits, allocates or opens anything: a full ring drops the frame, and a disk that fails ends
// the log.
#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "core/magazines.h"
#include "xr/session.h"
#include "xr/touch_input.h"

namespace xr {

namespace motion {
// Bits of Record::state.
enum State : std::uint32_t {
    kFirstPerson = 1, kExploring = 2, kMenu = 4, kHeld = 8, kArmed = 16, kAimHeld = 32, kRiding = 64, kDriving = 128,
    kZipline = 256, kLadder = 512, kRope = 1024, kNearLeft = 2048, kNearRight = 4096, kCargoHeld = 8192, kBackpack = 16384,
    kGrenade = 32768, kPlacing = 65536, kMagazineTarget = 1u << 17, kSpareInHand = 1u << 18, kUnstable = 1u << 19,
    kCrouched = 1u << 20, kFlat = 1u << 21, kWorldPicture = 1u << 22, kFreeFists = 1u << 23,
    kClung = 1u << 24, kShakes = 1u << 25,  // something holds him, and his hands press the button for that
    kPullsLeft = 1u << 26, kPullsRight = 1u << 27, kOpenArms = 1u << 28,  // the load pulls him over to that side, and his spread arms hold it
};
enum class Gesture : std::uint8_t { None, Punch, Recall, CargoStrike, Reload };
enum class Outcome : std::uint8_t { None, Accepted, Refused, Confirmed };
enum class Reason : std::uint8_t { None, HandsNotFree, OtherCargo, OtherWeapon, HandBusy };
struct Mark {
    Gesture gesture;
    Outcome outcome;
    Reason reason;
    std::uint8_t spare;
};
struct Place {
    float x, y, z, qx, qy, qz, qw;
};
struct Arm {
    Place grip, aim;
    float trigger, squeeze, stick_x, stick_y;
};

struct Header {
    char magic[8];
    std::uint32_t version, header_size, record_size, process;
    std::int64_t unix_ns, qpc, qpc_hz;  // the three clocks and `tick_ms` were read together
    std::uint64_t tick_ms;              // GetTickCount64, the clock of gun_controls and sample_tick_ms in headset.jsonl
    std::uint8_t spare[72];
};
struct Record {
    std::uint32_t number, view_flags;  // a missing number is a frame that the ring had no room for
    std::int64_t display_time, qpc;
    std::uint64_t tick_ms;  // when the views were located
    Place head;             // between the eyes, in the session's space, as are the hands
    float turned;           // degrees the player was turned by the stick
    std::array<Arm, 2> hands;
    std::uint32_t buttons, state, gun, uses;  // MotionButtons; State; core::gun; core::HandUse of the left hand, and of the right one << 8
    std::array<Mark, 4> marks;
    std::uint32_t lost_marks, spare[3];
};
static_assert(sizeof(Header) == 128 && sizeof(Record) == 256);
}  // namespace motion

class MotionLog {
public:
    static constexpr std::uint32_t kVersion = 1;
    static MotionLog* current;  // the one of the process, null outside a headset session of the development build
    // For `vr status`: "off", "recording", or what ended the log or kept it from starting: "size_cap", "disk_full",
    // "disk_error", "start_failed". It outlives the log.
    static std::atomic<const char*> status;
    static constexpr std::size_t kRing = 4096;             // 45 seconds at 90 Hz, 1 MB
    static constexpr std::uint64_t kLimit = 300'000'000;  // more than two hours at 120 Hz

    using Write = bool (*)(void* target, const void* bytes, std::uint32_t size);
    ~MotionLog() { Stop(); }
    // `write` stands in for the disk in tests. Counts the header against `limit`.
    bool Start(Write write, void* target, std::uint64_t limit = kLimit);
    void Stop();  // writes what is left
    // One thread only. False when the frame was not kept.
    bool Push(const motion::Record& record);
    bool active() const { return active_.load(std::memory_order_acquire); }
    std::uint64_t dropped() const { return dropped_.load(); }

private:
    void Run();
    bool Drain();

    std::unique_ptr<std::array<motion::Record, kRing>> ring_;
    std::atomic<std::uint64_t> head_{0}, tail_{0}, dropped_{0};
    std::atomic<bool> active_{false};
    Write write_ = nullptr;
    void* target_ = nullptr;
    std::uint64_t left_ = 0;
    std::mutex sleep_;
    std::condition_variable wake_;
    bool stop_ = false;
    std::thread writer_;
};

// The one log of the process, in the folder of the headset session's run (DS2VR_HEADSET). Nothing happens without that folder.
// Start it before the mod and stop it after, while there is no XR thread.
void StartMotionLog();
void StopMotionLog();
// On the XR thread. Begin takes the controllers as they came, before the panel and the wheel use them up.
void BeginMotion(const StereoFrame& frame, const ControllerFrame& controllers);
void MarkMotion(motion::Gesture gesture, motion::Outcome outcome, motion::Reason reason = motion::Reason::None);
void MarkStroke(motion::Gesture gesture, bool asked, bool taken, motion::Reason refused);
// What BodyFeed::Send recognised in this frame, against what the game's last word on the hands allowed.
void MarkGestures(bool punch, bool recall, bool cargo, bool cargo_taken, bool reload, bool reload_taken, bool bare_hands);
void EndMotion(unsigned gun, std::uint32_t state, std::uint32_t uses, float turned);
std::uint32_t MotionButtons(const ControllerFrame& frame);

}  // namespace xr
