#include "ds2/room_ring.h"

#include <windows.h>

#include <atomic>

#include "core/json.h"
#include "decima/private_room.h"
#include "decima/prompt_icon.h"
#include "render/panel_ui.h"
#include "xr/convert.h"
#include "xr/tracked_body.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kFreshMs = 250;
constexpr std::uint64_t kPressMs = 2500;  // a press for the game waits for the camera, and is repeated once (core::SurePress)
std::atomic<int> g_action = decima::kMenuAction;
std::atomic<std::uint64_t> g_asked_at = 0, g_let_until = 0;
std::atomic<bool> g_shows = false;
std::atomic<unsigned> g_touches = 0;

}  // namespace

void NoteRoomPrompt(int button, bool hold, int action) noexcept {
    if (!hold && action > 0 && button == static_cast<int>(decima::PadButton::Start) && RoomShown() && !RoomActing()) g_action = action;
}

void RetireRoomPrompt() noexcept { g_asked_at = 0, g_let_until = 0; }

bool TakesRoomPrompt(const void* request, std::uint64_t now) noexcept {
    if (!RoomShown() || RoomActing() || decima::PromptAction(request) != g_action.load()) return false;
    g_asked_at = now;
    return now >= g_let_until;
}

bool RingOffered(std::uint64_t now) noexcept {
    const auto at = g_asked_at.load();
    return RoomShown() && !RoomActing() && at && (at > now || now - at <= kFreshMs);
}

bool RingHint::Touched(const xr::StereoFrame& frame, const xr::ControllerFrame& controllers, bool touched, bool panel_open) {
    const auto now = GetTickCount64();
    const auto& left = controllers.pose.left.grip;
    const bool menu = controllers.input.left.menu, offered = RingOffered(now);
    const auto head = xr::Tracked(frame, true) ? std::optional(core::HeadFromEyes(xr::ToEyes(frame.views))) : std::nullopt;
    const auto ring = left.valid && left.tracked ? std::optional(core::WristPanel(left.pose)) : std::nullopt;
    constexpr auto kAspect = static_cast<float>(render::kRideWidth) / render::kRideHeight;
    const bool looks = look_.Follow(offered && !panel_open && controllers.focused && !menu, head, ring);
    card_ = looks ? core::CardOverRing(*head, ring->position, kAspect) : std::nullopt;
    g_shows = card_.has_value();
    if (touched && offered) ++g_touches;
    if (RoomActing()) {
        asks_ = false;
        menu_down_ = menu;
        g_let_until = 0;
        return touched;
    }
    // A short press is the game's there, and only its end tells it from a long one, which is the panel's. So the prompt is let through
    // from the first moment, and is out again as the panel opens. A press that closes the panel asks the game for nothing.
    // A button closing the map, or still down after focus returns, belongs to the previous screen until released.
    if (xr::MenuLost(controllers)) asks_ = false;
    else if (menu && !menu_down_) asks_ = true;
    menu_down_ = menu || xr::MenuLost(controllers);
    if (!RoomShown() || panel_open || !controllers.focused) asks_ = false, g_let_until = 0;
    else if (touched || (menu && asks_)) g_let_until = now + kPressMs;
    return touched;
}

std::string RingReport() {
    const auto now = GetTickCount64();
    return core::Json().Add("action", g_action.load()).Add("offered", RingOffered(now)).Add("shows", g_shows.load())
        .Add("touches", g_touches.load()).Add("let", now < g_let_until).Text();
}

}  // namespace ds2
