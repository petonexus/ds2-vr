// The part that stays in the game: it starts a mod, stops it, puts another in its place, and keeps the game going when
// the mod fails. In the player's build there is one mod, linked in; in development each version is a DLL (live/).
#pragma once

#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/live.h"
#include "loader/fence.h"
#include "loader/gate.h"
#include "loader/log.h"

namespace ds2vr {

// One version of the mod. The host frees `module` when the version is gone and nothing of it can still run.
struct Version {
    const live::Mod* mod = nullptr;
    HMODULE module = nullptr;  // null when the mod is linked into this DLL
    int number = 0;
    std::wstring file;  // deleted with the version when not empty
};

struct Place {
    std::string name;  // as in the hook map
    void* address = nullptr;
};

class Host {
public:
    struct Limits {
        std::chrono::milliseconds busy{2000};   // for the game's calls to leave the mod
        std::chrono::milliseconds stop{5000};   // for the mod to let go of everything
        std::chrono::milliseconds start{20000};
    };
    struct Status {
        bool running = false;
        int version = 0;
        std::uint64_t frames = 0;
        double frames_per_second = 0;
        std::size_t hooks = 0;
        int faults = 0;
        std::string last_fault;
    };

    // There is one per process and it is never destroyed: the game goes on calling its stubs until the end.
    Host(Log& log, std::wstring folder, std::vector<Place> places, Limits limits);
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    // Puts `next` in the place of what runs. False, with the reason in `why`, when it could not: then the version that
    // ran before runs again, if there was one, and `next` is gone.
    bool Change(const Version& next, std::string& why, bool fresh = false);
    // Stops what runs. False when the game is still inside it after the limit; then it runs on.
    bool TurnOff(std::string& why);
    // Finishes turning off a mod that faulted. Call it now and then from a thread that is not the game's.
    void Tend();

    Status Now() const;
    // Runs `body` on the game's thread, between two frames. False when no frame came in time or the body faulted. Let
    // `body` own what it uses: when the time is over it may still be running.
    bool OnFrame(std::function<void()> body, std::chrono::milliseconds limit, std::string& why);
    // A development-only observer installed before the first mod starts. It owns frame-time fault handling.
    void ObserveFrames(void (*observer)(void*), void* context) { frame_observer_ = observer; frame_context_ = context; }
    // Before the first mod: a function of the host that a mod may hook under this name, and what answers live::Host::ask.
    void Offer(const char* name, void* function) { offered_.push_back({name, function}); }
    void AnswerWith(void (*ask)(const char* request, char* answer, std::size_t size)) { table_.ask = ask; }
    // The answer of the running mod to a command of its own. False when it has none.
    bool Ask(const std::string& request, std::string& answer);

    std::map<std::string, double> Values() const;
    bool SetValue(const std::string& name, double number);  // false for a name no version has asked for

    const std::vector<Place>& places() const { return places_; }
    bool Hooked(std::string_view name) const;  // a function that a mod found by this name
    Log& log() { return log_; }
    const std::wstring& folder() const { return folder_; }

private:
    struct Job;
    struct Sought {
        std::string pattern;
        void* address = nullptr;
    };
    void* Find(const char* name, const char* pattern);

    bool Start(const Version& version, std::string& why);
    bool Stop(std::string& why);
    bool TurnOffLocked(std::string& why);
    void Release(const Version& version);
    bool Guard(void (*body)(void*), void* context);
    void Frame();
    std::string Describe(const Fault& fault) const;

    Log& log_;
    const std::wstring folder_;
    const std::vector<Place> places_;
    std::vector<Place> offered_;
    const Limits limits_;
    live::Host table_{};
    Gate gate_;

    mutable std::mutex finding_;
    std::map<std::string, Sought, std::less<>> sought_;  // found or not: the same question is not worth a second scan

    std::mutex changing_;  // one change at a time
    std::string command_buffer_;  // reused under changing_, never exposed outside the command
    Version running_;
    std::atomic<int> number_ = 0;         // of the running version, 0 when the mod is off
    std::atomic<std::uintptr_t> from_ = 0;  // where the running version is in memory, for the reports
    std::atomic<std::size_t> size_ = 0;
    bool whole_ = true;  // whether the last start or stop came back unharmed: nothing runs in that version, so it can go
    std::atomic<bool> faulted_ = false;
    std::string note_;

    mutable std::mutex state_;  // the fields below
    struct Value {
        std::atomic<double> number = 0;
        bool set = false;  // from outside; until then a new version brings its own number
    };
    std::map<std::string, Value> values_;
    int faults_ = 0;
    std::string last_fault_;
    std::deque<std::shared_ptr<Job>> jobs_;
    std::condition_variable job_done_;
    std::atomic<int> jobs_waiting_ = 0;

    void (*frame_observer_)(void*) = nullptr;
    void* frame_context_ = nullptr;
    std::atomic<std::uint64_t> frames_ = 0;
    std::atomic<double> rate_ = 0;
    std::uint64_t second_frames_ = 0;  // the game's thread only, like the next one
    std::chrono::steady_clock::time_point second_start_{};
};

}  // namespace ds2vr
