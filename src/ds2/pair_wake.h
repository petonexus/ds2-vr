#pragma once
#include <windows.h>

namespace ds2 {
class PairWake {
public:
    PairWake() = default;
    ~PairWake() { if (event_) CloseHandle(event_); }
    PairWake(const PairWake&) = delete;
    PairWake& operator=(const PairWake&) = delete;
    void Signal() { if (event_) SetEvent(event_); }
    DWORD Wait(DWORD ms) const { return event_ ? WaitForSingleObject(event_, ms) : WAIT_FAILED; }

private:
    // Auto-reset keeps a notification that races the wait. The ring always holds the latest picture.
    HANDLE event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
};
}  // namespace ds2
