// The panel never waits for a file or a report. The player's host takes these requests.
#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>

namespace ds2 {

struct Issues {
    enum class Result { Idle, Queued, Writing, Saved, Failed };
    static bool Pending(Result state) { return state == Result::Queued || state == Result::Writing; }
    // The first three match the launcher's settings. A request stays distinct from a confirmed value.
    enum class Mode { Off, Session, Always, Reading, Unknown, SaveOff, SaveSession, SaveAlways,
                      Stopping, FailedAlways, FailedOff, Stopped };
    std::atomic<Mode> record = Mode::Reading;
    std::atomic<std::uint64_t> poses_after = 0;
    std::atomic<std::uint64_t> marked = 0;
    std::atomic<unsigned> count = 0;
    std::atomic<Result> report = Result::Idle;
    std::atomic<unsigned> version = 0;

    void ReadRecording(unsigned mode, bool failed) {
        poses_after = GetTickCount64();
        record = failed || mode > 2 ? Mode::Unknown : static_cast<Mode>(mode);
        ++version;
    }

    static Mode Next(Mode mode, bool more) {
        switch (mode) {
        case Mode::Off: return more ? Mode::SaveSession : mode;
        case Mode::Session: return more ? Mode::SaveAlways : Mode::SaveOff;
        case Mode::Always: return more ? mode : Mode::SaveSession;
        case Mode::Unknown: case Mode::FailedAlways: case Mode::FailedOff: return more ? mode : Mode::Stopping;
        default: return mode;
        }
    }

    void StepRecording(bool more) {
        auto before = record.load();
        const auto next = Next(before, more);
        if (next != before && record.compare_exchange_strong(before, next)) ++version;
    }

    // Only the host touches the preference. During a save neither button accepts another request.
    Mode ApplyRecording(bool& persistent, auto save) {
        const auto requested = record.load();
        Mode confirmed;
        switch (requested) {
        case Mode::SaveOff: confirmed = Mode::Off; break;
        case Mode::SaveSession: confirmed = Mode::Session; break;
        case Mode::SaveAlways: confirmed = Mode::Always; break;
        case Mode::Stopping: confirmed = Mode::Stopped; break;
        default: return requested;
        }
        const bool keep = confirmed == Mode::Always;
        // Starting from Off opens a new window. Always to Session keeps the existing one.
        if (requested == Mode::SaveSession && !persistent) poses_after = GetTickCount64();
        if (keep != persistent || requested == Mode::Stopping) {
            if (save(keep ? 2u : 0u)) persistent = keep;
            else confirmed = requested == Mode::Stopping ? Mode::Unknown : persistent ? Mode::FailedAlways : Mode::FailedOff;
        }
        record = confirmed;
        ++version;
        return confirmed;
    }

    void Failed(bool persistent) {
        auto before = record.load();
        for (;;) {
            // A failed sample can overlap a click that withdraws permission for future sessions.
            const bool withdrawing = before == Mode::SaveOff || (persistent && before == Mode::SaveSession);
            const auto after = withdrawing ? Mode::Stopping :
                before == Mode::Stopping || before == Mode::Unknown ? Mode::Unknown :
                persistent ? Mode::FailedAlways : Mode::FailedOff;
            if (record.compare_exchange_weak(before, after)) break;
        }
        ++version;
    }
    void Mark(std::uint64_t when) {
        marked = when;
        ++count;
        ++version;
    }
    void Request() {
        auto state = report.load();
        while (!Pending(state)) {
            if (report.compare_exchange_weak(state, Result::Queued)) {
                ++version;
                return;
            }
        }
    }

    bool StartReport(unsigned logged) {
        // A mark can arrive after the host checked the log and before the player requests a ZIP.
        if (report.load() != Result::Queued || count.load() != logged) return false;
        auto queued = Result::Queued;
        return report.compare_exchange_strong(queued, Result::Writing);
    }
};

inline Issues& PlayerIssues() {
    static Issues issues;
    return issues;
}

}  // namespace ds2
