#include "loader/host.h"

#include "decima/render_stereo.h"
#include "loader/finder.h"
#include "loader/secondary_views.h"

#include <cstdio>
#include <filesystem>

namespace ds2vr {
namespace {

Host* g_host = nullptr;  // what the plain functions of live::Host act on

// Calls `body` on a thread of its own. False when it has not returned within `limit`: then it is left behind, with the
// copy of `body` it runs on.
template <typename Body>
bool Within(std::chrono::milliseconds limit, const std::shared_ptr<Body>& body) {
    auto* held = new std::shared_ptr<Body>(body);
    const auto run = [](void* context) -> DWORD {
        const std::unique_ptr<std::shared_ptr<Body>> mine(static_cast<std::shared_ptr<Body>*>(context));
        (**mine)();
        return 0;
    };
    const HANDLE thread = CreateThread(nullptr, 0, run, held, 0, nullptr);
    if (!thread) {
        delete held;
        return false;
    }
    const bool finished = WaitForSingleObject(thread, static_cast<DWORD>(limit.count())) == WAIT_OBJECT_0;
    CloseHandle(thread);
    return finished;
}

struct Starting {
    const live::Mod* mod;
    const live::Host* host;
    char why[512]{};
    bool started = false, whole = false;
    Fault fault;
    void operator()() {
        whole = Fence(
            [](void* context) {
                auto& self = *static_cast<Starting*>(context);
                self.started = self.mod->start(*self.host, self.why, sizeof self.why);
            },
            this, fault);
    }
};

struct Stopping {
    const live::Mod* mod;
    bool whole = false;
    Fault fault;
    void operator()() {
        whole = Fence([](void* context) { static_cast<Stopping*>(context)->mod->stop(); }, this, fault);
    }
};

std::string Name(const Version& version) { return "version " + std::to_string(version.number); }

}  // namespace

struct Host::Job {
    std::function<void()> body;
    bool done = false, whole = false;
    Fault fault;
};

Host::Host(Log& log, std::wstring folder, std::vector<Place> places, Limits limits)
    : log_(log), folder_(std::move(folder)), places_(std::move(places)), limits_(limits) {
    g_host = this;
    table_.log = [](const char* line) { g_host->log_.Line(line); };
    table_.hook = [](void* target, void* detour, void** original) {
        std::string why;
        if (g_host->gate_.Hook(target, detour, original, why)) return true;
        g_host->log_.Line("a hook failed: " + why);
        return false;
    };
    table_.guard = [](void (*body)(void*), void* context) { return g_host->Guard(body, context); };
    table_.inside = &gate_.inside();
    table_.value = [](const char* name, double initial) -> const std::atomic<double>* {
        const std::lock_guard lock(g_host->state_);
        Value& value = g_host->values_[name];
        if (!value.set) value.number = initial;
        return &value.number;
    };
    table_.frame = [] { g_host->Frame(); };
    table_.keep = [](const char* note) { g_host->note_ = note; };
    table_.kept = [] { return g_host->note_.c_str(); };
    table_.find = [](const char* name, const char* pattern) { return g_host->Find(name, pattern); };
    table_.place = [](const char* name) -> void* {
        for (const auto* places : {&g_host->places_, &std::as_const(g_host->offered_)}) {
            for (const Place& place : *places) {
                if (place.name == name) return place.address;
            }
        }
        return nullptr;
    };
    table_.folder = folder_.c_str();
    if (secondary_views_prepared) table_.stereo_frame = &decima::StereoFrame;
}

void* Host::Find(const char* name, const char* pattern) {
    const std::lock_guard lock(finding_);
    Sought& sought = sought_[name];
    if (sought.pattern == pattern) return sought.address;
    sought = {pattern};
    for (const Place& place : places_) {
        if (place.name == name) sought.address = place.address;
    }
    std::string why;
    if (!sought.address) sought.address = ds2vr::Find({name, pattern}, gate_, why);
    if (!sought.address) log_.Line("not found: " + why);
    return sought.address;
}

bool Host::Hooked(std::string_view name) const {
    const std::lock_guard lock(finding_);
    const auto at = sought_.find(name);
    return at != sought_.end() && gate_.Hooked(at->second.address);
}

bool Host::Change(const Version& next, std::string& why, bool fresh) {
    const std::lock_guard lock(changing_);
    why.clear();
    const Version before = running_;
    if (before.mod && !Stop(why)) {
        log_.Line(why);
        Release(next);
        return false;
    }
    const bool before_is_whole = whole_;
    if (fresh) {
        const std::lock_guard state(state_);
        note_.clear();
        if (before_is_whole) values_.clear();
        else for (auto& [name, value] : values_) value.set = false;
        last_fault_.clear();
        faults_ = 0;
    }
    if (Start(next, why)) {
        if (before_is_whole) Release(before);
        return true;
    }
    if (whole_) Release(next);
    if (before.mod) {
        std::string again;
        why += Start(before, again) ? "; " + Name(before) + " is back" : "; " + Name(before) + " is gone too: " + again;
    }
    log_.Line(why);
    return false;
}

bool Host::TurnOff(std::string& why) {
    const std::lock_guard lock(changing_);
    return TurnOffLocked(why);
}

bool Host::TurnOffLocked(std::string& why) {
    const Version before = running_;
    if (!before.mod) return true;
    if (!Stop(why)) return false;
    if (whole_) Release(before);
    return true;
}

void Host::Tend() {
    if (!faulted_) return;
    const std::lock_guard lock(changing_);
    if (!faulted_) return;  // a concurrent reload already replaced the failed version
    std::string why;
    TurnOffLocked(why);  // a thread of the game may still be on its way out, so the next call tries again
}

bool Host::Start(const Version& version, std::string& why) {
    const Range range = RangeOf(version.module);
    from_ = range.from;
    size_ = range.size;
    faulted_ = false;
    auto starting = std::make_shared<Starting>(version.mod, &table_);
    const bool finished = Within(limits_.start, starting);
    whole_ = finished && starting->whole;
    if (whole_ && starting->started) {
        running_ = version;
        number_ = version.number;
        gate_.Open();
        log_.Line(Name(version) + " is running");
        return true;
    }
    gate_.Forget();
    why = Name(version) + " did not start: " +
          (!finished ? "it is still starting after " + std::to_string(limits_.start.count() / 1000) + " s"
           : !starting->whole ? Describe(starting->fault)
           : starting->why[0] ? starting->why
                              : "it gave no reason");
    return false;
}

bool Host::Stop(std::string& why) {
    const auto can_swap = [&] {
        // After a fault the version that drove the renderer never runs again: waiting for it would keep every later one
        // out. The next one gives the renderer back (ds2::StartViewProbe).
        if (!secondary_views_prepared || faulted_) return true;
        const auto state = decima::RendererRestoration();
        return !decima::RendererBusy() &&
            (state == decima::RenderLeaseState::Idle || state == decima::RenderLeaseState::Restored);
    };
    if (!can_swap()) {
        why = "renderer release is not confirmed; keep the live callback for cleanup";
        return false;
    }
    gate_.Close();
    if (!gate_.WaitUntilEmpty({from_, size_}, limits_.busy)) {
        why = Name(running_) + " is still busy: " + std::to_string(gate_.inside()) + " calls from the game have not returned";
        if (!faulted_) gate_.Open();
        return false;
    }
    // A callback might have taken ownership between the initial check and closing the gate.
    if (!can_swap()) {
        why = "renderer changed during reload; wait for a confirmed release";
        if (!faulted_) gate_.Open();
        return false;
    }
    number_ = 0;
    auto stopping = std::make_shared<Stopping>(running_.mod);
    const bool finished = Within(limits_.stop, stopping);
    whole_ = finished && stopping->whole;
    if (!whole_) {
        log_.Line(Name(running_) + " did not stop well: " +
                  (finished ? Describe(stopping->fault) : "it is still stopping") + ". Its memory stays taken.");
    }
    gate_.Forget();
    running_ = {};
    return true;
}

void Host::Release(const Version& version) {
    if (!version.module) return;
    FreeLibrary(version.module);
    if (!version.file.empty()) {
        DeleteFileW(version.file.c_str());
        DeleteFileW(std::filesystem::path(version.file).replace_extension(".pdb").c_str());
    }
}

bool Host::Guard(void (*body)(void*), void* context) {
    Fault fault;
    if (Fence(body, context, fault)) return true;
    gate_.Fault();
    const std::string what = Describe(fault);
    {
        const std::lock_guard lock(state_);
        ++faults_;
        last_fault_ = what;
    }
    faulted_ = true;
    number_ = 0;
    log_.Line("the mod faulted and is off; the game goes on: " + what);
    return false;
}

std::string Host::Describe(const Fault& fault) const {
    char text[96];
    const Range mod{from_, size_};
    std::snprintf(text, sizeof text, mod.Has(fault.address) ? "0x%08lX at mod+0x%llX" : "0x%08lX at 0x%llX", fault.code,
                  static_cast<unsigned long long>(mod.Has(fault.address) ? fault.address - mod.from : fault.address));
    return text;
}

void Host::Frame() {
    ++frames_;
    const auto now = std::chrono::steady_clock::now();
    ++second_frames_;
    const double seconds = std::chrono::duration<double>(now - second_start_).count();
    if (seconds >= 1) {
        rate_ = seconds < 10 ? static_cast<double>(second_frames_) / seconds : 0;  // after a pause, start counting anew
        second_frames_ = 0;
        second_start_ = now;
    }
    if (frame_observer_) frame_observer_(frame_context_);
    while (jobs_waiting_ > 0) {
        std::shared_ptr<Job> job;
        {
            const std::lock_guard lock(state_);
            if (jobs_.empty()) break;
            job = jobs_.front();
            jobs_.pop_front();
            --jobs_waiting_;
        }
        const bool whole = Fence([](void* body) { (*static_cast<std::function<void()>*>(body))(); }, &job->body, job->fault);
        const std::lock_guard lock(state_);
        job->whole = whole;
        job->done = true;
        job_done_.notify_all();
    }
}

bool Host::OnFrame(std::function<void()> body, std::chrono::milliseconds limit, std::string& why) {
    auto job = std::make_shared<Job>();
    job->body = std::move(body);
    std::unique_lock lock(state_);
    jobs_.push_back(job);
    ++jobs_waiting_;
    if (!job_done_.wait_for(lock, limit, [&] { return job->done; })) {
        if (std::erase(jobs_, job) > 0) --jobs_waiting_;
        why = number_ == 0 ? "the mod is off, so no frame passes through it" : "no frame of the game came in time";
        return false;
    }
    if (!job->whole) why = "it faulted: " + Describe(job->fault);
    return job->whole;
}

bool Host::Ask(const std::string& request, std::string& answer) {
    const std::lock_guard lock(changing_);
    if (!running_.mod || !running_.mod->command || faulted_) return false;
    struct Asking {
        const live::Mod* mod;
        const char* request;
        std::string& answer;
        bool known = false;
    };
    command_buffer_.assign(65536, '\0');
    Asking asking{running_.mod, request.c_str(), command_buffer_};
    const bool whole = Guard(
        [](void* context) {
            auto& self = *static_cast<Asking*>(context);
            self.known = self.mod->command(self.request, self.answer.data(), self.answer.size());
        },
        &asking);
    if (!whole || !asking.known) return false;
    answer = asking.answer.c_str();
    return true;
}

Host::Status Host::Now() const {
    const std::lock_guard lock(state_);
    return {number_ != 0, number_, frames_, number_ != 0 ? rate_.load() : 0, gate_.hooked(), faults_, last_fault_};
}

std::map<std::string, double> Host::Values() const {
    const std::lock_guard lock(state_);
    std::map<std::string, double> numbers;
    for (const auto& [name, value] : values_) numbers[name] = value.number;
    return numbers;
}

bool Host::SetValue(const std::string& name, double number) {
    const std::lock_guard lock(state_);
    const auto at = values_.find(name);
    if (at == values_.end()) return false;
    at->second.number = number;
    at->second.set = true;
    return true;
}

}  // namespace ds2vr
