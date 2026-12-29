// Who holds the headset's thread at the end of a frame: the stops of about 100 ms inside xrEndFrame (refs #182). The session only
// says when it goes in and comes out. The half that looks is in end_watch.cpp, for development alone.
#pragma once

namespace xr {

class EndWatch {
public:
    static inline EndWatch* current = nullptr;  // null for players, and without a headset session
    // On the XR thread, right before and right after xrEndFrame.
    virtual void Begin() = 0;
    virtual void End() = 0;

protected:
    ~EndWatch() = default;
};

// On in a headset session (DS2VR_HEADSET). DS2VR_END_WATCH=0 leaves it out and =1 starts it without a headset. `say` gets one line
// for each stop. Start it before the mod and stop it after, while there is no XR thread.
void StartEndWatch(void (*say)(const char* line));
void StopEndWatch();

}  // namespace xr
