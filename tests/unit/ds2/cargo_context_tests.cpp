// A put-down needs continuous pressure tracking, including across rejected ticks.
#include "core/hand_grab.h"
#include "ds2/arm_sample_trial.h"
#include "xr/body_feed.h"

#include <cstdio>
#include <string>

namespace {
enum class Edge { None, Tracking, Focus, Recenter, Panel, MenuButton, List, Map, Return, Lens, Retake, Flat };

bool Survives(Edge edge) {
    bool refused = false, expire = false;
    std::string packet, why;
    xr::BodyFeed feed([&](const std::string& request) {
        if (request.starts_with("arms sample ")) {
            packet = request.substr(12);
            if (refused) return std::string(R"({"ok": false, "stale": true})");
        }
        if (request == "viewpoint status") return std::string(R"({"ok": true, "owned": true})");
        if (expire && request.starts_with("head sample ")) {
            expire = false;
            if (edge == Edge::Retake) return std::string(R"({"ok": false, "expired": true, "same_camera": true})");
            return std::string(R"({"ok": false, "expired": true})");
        }
        return std::string(R"({"ok": true, "id": 7})");
    });
    if (!feed.Begin(1000, 60000, why)) return false;
    xr::ControllerFrame hands;
    hands.focused = hands.input.left.active = hands.input.right.active = true;
    hands.pose.right.grip = {true, true, {{}, {.2f, 1.3f, -.4f}}};
    hands.pose.left.grip = {true, true, {{}, {-.2f, 1.3f, -.4f}}};
    xr::StereoFrame frame{};
    frame.view_flags = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT |
                       XR_VIEW_STATE_POSITION_TRACKED_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
    for (auto& view : frame.views) view.pose = {{0, 0, 0, 1}, {0, 1.6f, 0}};
    core::HandGrab grab;
    const auto step = [&](unsigned tick, unsigned mask, bool release) {
        frame.view_tick = tick;
        packet.clear();
        feed.Send(frame, hands);
        const auto sample = ds2::ParseArmPacket(packet);
        if (!sample) return false;
        if (refused) return true;
        const auto curl = sample->curls[1];
        grab.Feel(tick, curl.grip, curl.index, sample->grips[1] && !(sample->paused & 2));
        const bool drop = grab.LetsGo(tick, true, curl.grip, curl.index) && grab.Controls(42);
        if (drop == release && sample->paused == mask) return true;
        std::fprintf(stderr, "Edge %d tick %u sent pause %u (expected %u), drop %d (expected %d)\n",
                     static_cast<int>(edge), tick, sample->paused, mask, drop, release);
        return false;
    };
    if (!step(1000, 0, false)) return false;
    hands.input.right.squeeze = 1;
    expire = edge == Edge::Lens || edge == Edge::Retake;
    if (!step(1010, 0, false) || !grab.Controls(42)) return false;
    if (feed.head_taken() != (edge != Edge::Lens)) return false;
    hands.input.right.squeeze = 0;
    if (edge == Edge::Tracking || edge == Edge::Focus) {
        refused = true;
        hands.focused = edge != Edge::Focus;
        hands.pose.right.grip.tracked = edge != Edge::Tracking;
        if (!step(1010, 0, false)) return false;
        refused = false;
        hands.focused = hands.pose.right.grip.tracked = true;
    }
    if (edge == Edge::Panel) { feed.Hold(true); feed.Hold(false); }
    if (edge == Edge::Flat) feed.PauseCargo();
    if (edge == Edge::MenuButton) hands.input.left.menu = true;
    if (edge == Edge::List) feed.OnMenu(core::MenuStick::List);
    if (edge == Edge::Map) feed.OnMenu(core::MenuStick::TerminalMap);
    if (edge == Edge::Recenter) ++frame.view_epoch;
    if (edge == Edge::Return) feed.Return(1020);
    if (edge == Edge::None) return step(1020, 0, true);
    if (!step(1020, edge == Edge::Tracking ? 2 : 3, false)) return false;
    if (edge == Edge::Lens) return !grab.Controls(42);
    feed.OnMenu(core::MenuStick::Analog);
    hands.input.left.menu = false;
    if (!step(1030, 0, false)) return false;
    hands.input.right.squeeze = 1;
    if (!step(1040, 0, false) || !grab.Controls(42)) return false;
    hands.input.right.squeeze = 0;
    return step(1050, 0, true);
}
}  // namespace

int main() {
    bool ok = true;
    for (auto edge : {Edge::None, Edge::Tracking, Edge::Focus, Edge::Recenter, Edge::Panel, Edge::MenuButton,
                      Edge::List, Edge::Map, Edge::Return, Edge::Lens, Edge::Retake, Edge::Flat}) ok &= Survives(edge);
    return ok ? 0 : 1;
}
