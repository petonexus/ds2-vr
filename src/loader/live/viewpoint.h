#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace ds2vr {

class Host;

// Ownership of the native first-person flag. Only the development host can arm the keyboard shortcut.
class Viewpoint {
public:
    enum class Action { Status, On, Off, Toggle, End, Arm, Disarm };
    struct Reading {
        std::uintptr_t service;
        bool flag;
    };
    struct Reply {
        bool ok = false;
        bool owned = false;
        bool lost = false;
        std::optional<bool> flag;
        std::string why;
        bool armed = false;
        std::optional<bool> menu_clear;
    };

    struct Input {
        bool focused = false;
        bool down = false;
        std::optional<bool> menu_clear;
    };

    // An expected service of zero reads whichever service is current. A write requires the same service.
    using Camera = std::function<std::optional<Reading>(int enable, std::uintptr_t expected)>;
    using Controls = std::function<Input()>;
    explicit Viewpoint(Host& host, Camera camera = {}, Controls controls = {});
    Reply Request(Action action);
    std::string Answer(Action action);
    bool BeforeReload(std::string& why);

    // XInput may be polled on a different thread. These calls never wait for the frame or touch the game.
    bool DeferPadStart(std::uint64_t deadline);
    bool PadStartReleased(std::uint64_t deadline) const;
    void AfterReload() { reloading_ = false; }

private:
    enum class Ownership { Idle, Applying, Owned };
    void Observe();
    void ObserveFrame();
    bool ReleaseForPadStart();
    void CancelPadStart();
    void Update(const Reading& current);
    Reply Act(Action action);

    Host& host_;
    const Camera camera_;
    const Controls controls_;
    std::atomic<bool> armed_ = false;
    std::atomic<std::uint64_t> pad_start_ = 0;
    std::atomic<std::uint64_t> pad_cancels_ = 0;
    std::atomic<bool> reloading_ = false;
    std::atomic<bool> closing_ = false;
    std::atomic<bool> orphaned_ = false;  // taken by a version that died: released on the next frame there is
    std::atomic<Ownership> ownership_ = Ownership::Idle;
    std::uintptr_t service_ = 0;  // frame thread only
    bool lost_ = false;           // frame thread only
    bool observing_ = true;       // frame thread only
    bool key_ready_ = false;      // set by a released key on an eligible frame
    bool menu_was_clear_ = false; // frame thread only
};

}  // namespace ds2vr
