// Puts one VR session in the game and takes it out: the commands, and what a version tells the next one.
#pragma once

#include <atomic>
#include <string>
#include <string_view>

#include "core/live.h"
#include "ds2/vr_session.h"

namespace ds2 {

class VrControl {
public:
    // Goes on where the version before it stopped.
    VrControl(const live::Host& host, VrPorts ports);
    ~VrControl();  // leaves a note for the next version when VR is on
    VrSession& session() { return session_; }

    // vr on|off|status, and rest|wake for the host around a change of version. Answers with one line of JSON.
    std::string Command(std::string_view request);

private:
    const live::Host& host_;
    VrSession session_;
    std::atomic<bool> resting_ = false;
};

// The host explicitly stops each mod before unloading it. At process exit Windows may terminate the session thread
// before unloading the DLL, so static destruction must not join the thread or call its runtime.
class VrControlSlot {
public:
    VrControlSlot() = default;
    VrControlSlot(const VrControlSlot&) = delete;
    VrControlSlot& operator=(const VrControlSlot&) = delete;

    void Start(const live::Host& host, VrPorts ports);
    void Stop();
    explicit operator bool() const { return control_ != nullptr; }
    VrControl* operator->() const { return control_; }

private:
    VrControl* control_ = nullptr;
};

}  // namespace ds2
