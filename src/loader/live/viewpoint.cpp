#include "loader/live/viewpoint.h"

#include <utility>

#include "decima/menu.h"
#include "decima/record.h"
#include "loader/live/command.h"
#include "loader/live/pad.h"

namespace ds2vr {
namespace {
using namespace std::chrono_literals;

// A single atomically published deadline also identifies the press that may be delivered.
constexpr auto kPadReleased = std::uint64_t{1} << 63;
constexpr auto kPadCancelled = std::uint64_t{1} << 62;

Viewpoint::Camera GameCamera(const Host& host) {
    void* setter = nullptr;
    void* getter = nullptr;
    for (const auto& place : host.places()) {
        if (place.name == "DSCameraService SetEnableForceSubjectiveCameraMode, implementation") setter = place.address;
        if (place.name == "DSCameraService IsForceSubjectiveCamera, implementation") getter = place.address;
    }
    return [setter, getter](int enable, std::uintptr_t expected) -> std::optional<Viewpoint::Reading> {
        bool flag = false;
        if (!decima::Camera(setter, getter, enable, enable > 0 ? 0.25f : 0.0f, flag, &expected)) return {};
        return Viewpoint::Reading{expected, flag};
    };
}

Viewpoint::Controls GameControls(const Host& host) {
    void* ui_load = nullptr;
    void* controller_update = nullptr;
    for (const auto& place : host.places()) {
        if (place.name == "DSUISplashScreenMenuFunction title UI load") ui_load = place.address;
        if (place.name == "DSUIRootMenuController update") controller_update = place.address;
    }
    return [ui_load, controller_update] {
        DWORD pid = 0;
        const HWND window = GetForegroundWindow();
        if (window) GetWindowThreadProcessId(window, &pid);
        const bool focused = pid == GetCurrentProcessId();
#ifdef DS2VR_PLAYER
        constexpr bool down = false;
#else
        const bool down = focused && (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
#endif
        return Viewpoint::Input{focused, down, decima::ExplorationMenuClear(ui_load, controller_update)};
    };
}

const char* FlagText(std::optional<bool> flag) {
    if (!flag) return "null";
    return *flag ? "true" : "false";
}

#ifndef DS2VR_PLAYER
constexpr auto kViewpointHelp = "on, off, toggle, status, arm or disarm (F9 in exploration)";

const Register viewpoint("viewpoint", kViewpointHelp,
                         [](Live& live, const Words& args) {
    using Action = Viewpoint::Action;
    if (args.size() != 1) return Refuse(kViewpointHelp);
    const auto& command = args[0];
    Action action;
    if (command == "on") action = Action::On;
    else if (command == "off") action = Action::Off;
    else if (command == "toggle") action = Action::Toggle;
    else if (command == "status") action = Action::Status;
    else if (command == "end") action = Action::End;
    else if (command == "arm") action = Action::Arm;
    else if (command == "disarm") action = Action::Disarm;
    else return Refuse(kViewpointHelp);

    return live.reloader.viewpoint().Answer(action);
});
#endif
}  // namespace

std::string Viewpoint::Answer(Action action) {
    const auto reply = Request(action);
    return core::Json().Add("ok", reply.ok).Add("owned", reply.owned).Add("lost", reply.lost)
        .Add("armed", reply.armed).Raw("menu_clear", FlagText(reply.menu_clear))
        .Raw("flag", FlagText(reply.flag)).Add("why", reply.why).Text();
}

Viewpoint::Viewpoint(Host& host, Camera camera, Controls controls)
    : host_(host), camera_(camera ? std::move(camera) : GameCamera(host)),
      controls_(controls ? std::move(controls) : GameControls(host)) {
    host_.ObserveFrames([](void* context) { static_cast<Viewpoint*>(context)->Observe(); }, this);
}

void Viewpoint::Update(const Reading& current) {
    if (ownership_ == Ownership::Idle || (current.flag && current.service == service_)) return;
    service_ = 0;
    ownership_ = Ownership::Idle;
    lost_ = true;
}

bool Viewpoint::DeferPadStart(std::uint64_t deadline) {
    auto previous = pad_start_.load();
    if (ownership_ == Ownership::Idle) return false;
    if (!reloading_ && !closing_) pad_start_.compare_exchange_strong(previous, deadline);
    return true;
}

bool Viewpoint::PadStartReleased(std::uint64_t deadline) const {
    return !reloading_ && !closing_ && ownership_ == Ownership::Idle && pad_start_ == (kPadReleased | deadline);
}

void Viewpoint::CancelPadStart() { pad_start_ = kPadCancelled | ++pad_cancels_; }

bool Viewpoint::ReleaseForPadStart() {
    auto request = pad_start_.load();
    if (!request || (request & (kPadReleased | kPadCancelled))) return false;
    if (reloading_ || closing_ || GetTickCount64() >= request) {
        pad_start_.compare_exchange_strong(request, 0);
        return false;
    }
    const auto reply = Act(Action::Off);
    const auto released = reply.ok && reply.flag == false ? kPadReleased | request : 0;
    // A newer press or a lifecycle transition invalidates the confirmation from this frame.
    pad_start_.compare_exchange_strong(request, released);
    key_ready_ = false;
    return true;
}

void Viewpoint::Observe() {
    const auto pad = pad_start_.load();
    const bool start_pending = pad && !(pad & (kPadReleased | kPadCancelled));
    if (ownership_ == Ownership::Idle && !armed_ && !start_pending) {
        key_ready_ = false;
        return;
    }
    Fault fault;
    if (!Fence([](void* context) { static_cast<Viewpoint*>(context)->ObserveFrame(); }, this, fault)) {
        observing_ = false;
        armed_ = false;
        key_ready_ = false;
    }
}

void Viewpoint::ObserveFrame() {
    if (orphaned_.exchange(false)) {
        Act(Action::Off);
        return;
    }
    if (ReleaseForPadStart()) return;
    const bool previously_owned = ownership_ == Ownership::Owned;
    if (ownership_ != Ownership::Idle && observing_) {
        if (const auto current = camera_(-1, 0)) Update(*current);
    }
    const bool owned = ownership_ == Ownership::Owned;
    const auto input = controls_();
    const bool clear = input.menu_clear == true;
    const bool release_for_menu = armed_ && menu_was_clear_ && !clear && owned;
    menu_was_clear_ = clear;
    const bool eligible = input.focused && !closing_ && !reloading_ && (owned || (armed_ && clear));
    const bool pressed = eligible && input.down && key_ready_ && !(previously_owned && !owned);
    key_ready_ = eligible && !input.down;
    if (release_for_menu || (pressed && owned)) Act(Action::Off);
    else if (pressed) Act(Action::On);
}

Viewpoint::Reply Viewpoint::Act(Action action) {
    if (action == Action::Disarm) {
        armed_ = false;
        key_ready_ = false;
        CancelPadStart();
        action = Action::Off;
    }
    const auto menu = action == Action::Status || action == Action::Arm || (armed_ && action != Action::Off && action != Action::End)
                          ? controls_().menu_clear : std::nullopt;
    auto current = camera_(-1, 0);
    if (current) {
        observing_ = true;
        Update(*current);
    }
    const auto reply = [&](bool ok, const char* why = "") -> Reply {
        return {ok, ownership_ == Ownership::Owned, lost_, current ? std::optional(current->flag) : std::nullopt,
                why, armed_, menu};
    };
    if (!current) return reply(false, "camera service is not ready");
    if (ownership_ == Ownership::Applying) return reply(false, "previous camera write was not confirmed");
    if (action == Action::Status) return reply(true);

    const bool owned = ownership_ == Ownership::Owned;
    if (action == Action::Arm) {
        if (menu != true) return reply(false, "arm F9 in exploration with no menu open");
        if (current->flag && !owned) return reply(false, "the game already forced first person");
        armed_ = true;
        if (closing_ || reloading_) {
            armed_ = false;
            return reply(false, "F9 is unavailable during shutdown or reload");
        }
        key_ready_ = false;
        menu_was_clear_ = true;
        return reply(true);
    }
    const bool enable = action == Action::On || (action == Action::Toggle && !owned);
    if (!enable) {
        if (!owned) return reply(true);
        current = camera_(0, service_);
        if (!current || current->flag) return reply(false, "camera release was not confirmed");
        service_ = 0;
        ownership_ = Ownership::Idle;
        return reply(true);
    }
    if (owned) return reply(true);
    if (current->flag) return reply(false, "the game already forced first person");
    if (armed_ && menu != true) return reply(false, "the root menu is open or unavailable");

    // Publish the in-flight write before checking the close/reload gate. A concurrent cleanup
    // either prevents the write here or waits for a later frame job that can release it.
    CancelPadStart();
    ownership_ = Ownership::Applying;
    if (closing_ || reloading_) {
        ownership_ = Ownership::Idle;
        return reply(false, "camera activation is closed during shutdown or reload");
    }
    service_ = current->service;
    current = camera_(1, service_);
    if (!current || !current->flag) {
        service_ = 0;
        ownership_ = Ownership::Idle;
        return reply(false, "camera activation was not confirmed");
    }
    lost_ = false;
    ownership_ = Ownership::Owned;
    return reply(true);
}

Viewpoint::Reply Viewpoint::Request(Action action) {
    if (action == Action::End) {
        closing_ = true;
        armed_ = false;
        CancelPadStart();
        if (ownership_ == Ownership::Idle) return {true};
    }
    if (action == Action::Arm || action == Action::On || action == Action::Toggle) EnablePadStartRelease(*this);
    auto reply = std::make_shared<Reply>();
    std::string why;
    if (host_.OnFrame([this, action, reply] { *reply = Act(action); }, 750ms, why)) return *reply;
    return {false, ownership_ == Ownership::Owned, false, std::nullopt, std::move(why), armed_};
}

bool Viewpoint::BeforeReload(std::string& why) {
    reloading_ = true;
    armed_ = false;
    CancelPadStart();
    if (ownership_ == Ownership::Idle) return true;
    if (!host_.Now().running) {
        // The version before died of a fault, and no frame comes until the next one is in. Its first frame gives the camera back.
        orphaned_ = true;
        return true;
    }
    const auto reply = Request(Action::Off);
    if (reply.ok) return true;
    why = "viewpoint release before reload: " + reply.why;
    return false;
}

}  // namespace ds2vr
