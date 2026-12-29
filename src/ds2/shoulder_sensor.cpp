#include "ds2/shoulder_sensor.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

#include "core/json.h"
#include "core/shoulder_hold.h"
#include "decima/arm_pose.h"
#include "ds2/find.h"
#include "ds2/hand_cargo.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

constexpr float kDegrees = 57.29578f;
constexpr float kSteady = 2 / kDegrees;
constexpr core::Vec3 kOutOfSight{0, 0, -100};  // metres: below any wall that he hangs on. The game writes the place anew every time

OwnEyes g_eyes;
decima::OdradekArmType g_type{};
std::atomic<const void*> g_player = nullptr;  // whose view it is
std::atomic<const void*> g_arm = nullptr;     // the last one placed, for the report
std::atomic<std::uint64_t> g_hidden_until = 0;
std::atomic<std::uint64_t> g_kept = 0;        // the times it was kept on the back

// Which way the mod last drew the trunk, in radians to the left of where the game's body faces.
struct Trunk {
    const void* player = nullptr;
    std::uint64_t at = 0;
    float left = 0;
    std::optional<core::Vec3> shoulder;  // the left one as it is drawn, for the arm hangs from there, in the model's space
};
std::atomic<Trunk> g_trunk{};
float g_left = 0;           // the turn given to the arm, in its own update only
core::ShoulderHold g_hold;  // likewise
void (*g_log)(const char*) = nullptr;

std::optional<Trunk> TrunkNow(std::uint64_t now) {
    const auto trunk = g_trunk.load();
    if (!trunk.player || (now > trunk.at && now - trunk.at > OwnEyes::kLastsMs)) return {};
    return trunk;
}

core::Vec3 AlongTrunk(core::Vec3 body, float left) {
    const float c = std::cos(left), s = std::sin(left);
    return {body.x * c + body.y * s, body.y * c - body.x * s, body.z};
}
core::Vec3 AlongBody(core::Vec3 trunk, float left) { return AlongTrunk(trunk, -left); }

// A session is read from the log afterwards: how the sensor stood and how well it looked at what the game had it look at.
void Tell(const void* arm, std::uint64_t now, core::Vec3 from_shoulder) {
    static std::uint64_t told = 0;
    static int lines = 0, animation = -1;
    if (!g_log || lines >= 60 || now - told < 2000) return;
    const auto state = decima::ReadOdradekArm(arm, g_type);
    if (!state || (!state->aims && core::Length(g_hold.shift()) < .05f) || (state->animation == animation && now - told < 20000)) return;
    told = now;
    animation = state->animation;
    ++lines;
    const auto& shift = g_hold.shift();
    char text[256];
    std::snprintf(text, sizeof text, "odradek: animation %d, %.2f %.2f %.2f from the shoulder, moved by %.2f %.2f %.2f, looks %.0f degrees past its aim",
                  state->animation, from_shoulder.x, from_shoulder.y, from_shoulder.z, shift.x, shift.y, shift.z, state->off.value_or(-1.f));
    g_log(text);
}

// The game swings the arm on its joint, in a fight and in a search far ahead of the player. The arm goes back as a whole, by as
// much as keeps its sensor at the shoulder. The game reckons from there where the sensor has to look, and turns it.
void HoldAtShoulder(const decima::OdradekHang& hang, const void* arm, const Trunk& trunk, std::uint64_t now, float seconds) {
    const auto body = PlayerBody();
    if (!body || !trunk.shoulder) return g_hold.Drop();
    const auto at = AlongTrunk(body->Point(hang.sensor()) - *trunk.shoulder, trunk.left);
    const auto shift = AlongBody(g_hold.Hold(at - AlongTrunk(body->Direction(hang.shift()), trunk.left), seconds), trunk.left);
    if (core::Length(shift) > .001f) hang.Shift(body->right * shift.x + body->forward * shift.y + body->up * shift.z);
    Tell(arm, now, at);
}

// The game goes on with the pose its mover gives the arm, at a joint of the player's back, which follows the shoulders the mod
// draws. A rider of the board whose body is only a shadow has the arm as a shadow too, unless it hangs from the camera.
void OnArmPlace(live::Original<decima::OdradekArmPlace>& original, void* arm) {
    g_arm.store(arm, std::memory_order_relaxed);
    const auto view = g_eyes.Seen(GetTickCount64());
    if (view == SensorView::Other || (view == SensorView::Riding && !decima::BodyDrawn(g_player))) return original(arm);
    const decima::FirstPersonAside aside(arm, g_type);
    if (aside) g_kept.fetch_add(1, std::memory_order_relaxed);
    original(arm);
}

// On foot the game's body turns with the head, and the drawn trunk does not. Crouched, the arm swung with the head by its length.
// The game starts the turn again for the least change, and a scan waits for its end, so a head that only shakes changes nothing.
void OnArmTurn(live::Original<decima::OdradekArmTurn>& original, void* arm, float seconds) {
    const auto now = GetTickCount64();
    const auto view = g_eyes.Seen(now);
    const auto trunk = view == SensorView::Other ? std::nullopt : TrunkNow(now);
    const bool hidden = view != SensorView::Other && now < g_hidden_until;
    const auto hang = hidden || (trunk && view == SensorView::OnFoot) ? decima::OdradekHang::Read(arm, g_type) : std::nullopt;
    if (!hang || hidden) g_hold.Drop();
    if (!trunk) {
        original(arm, seconds);
        if (hang) hang->Shift(kOutOfSight);
        return;
    }
    if (std::abs(std::remainder(trunk->left - g_left, 6.2831853f)) > kSteady) g_left = trunk->left;
    {
        const decima::ParentTurned turned(arm, g_type, trunk->player, g_left);
        original(arm, seconds);
    }
    if (hang && hidden) hang->Shift(kOutOfSight);
    else if (hang) HoldAtShoulder(*hang, arm, *trunk, now, seconds);
}

const char* NameOf(SensorView view) {
    return view == SensorView::OnFoot ? "on foot" : view == SensorView::Riding ? "riding" : "other";
}

// In metres: in the world, from the player's feet with the game's body ahead, and with the drawn trunk ahead.
std::string Place(const void* entity, std::optional<Trunk> trunk) {
    const auto frame = entity ? decima::ReadEntityFrame(entity) : std::nullopt;
    const auto body = PlayerBody();
    if (!frame || !body) return "null";
    const auto list = [](auto x, auto y, auto z) {
        char text[96];
        std::snprintf(text, sizeof text, "[%.4f, %.4f, %.4f]", static_cast<double>(x), static_cast<double>(y), static_cast<double>(z));
        return std::string(text);
    };
    const auto at = body->Point(frame->position);
    core::Json json;
    json.Raw("world", list(frame->position[0], frame->position[1], frame->position[2])).Raw("from_body", list(at.x, at.y, at.z));
    if (trunk) {
        const auto along = AlongTrunk(at, trunk->left);
        json.Raw("from_trunk", list(along.x, along.y, along.z));
        if (trunk->shoulder) {
            const auto apart = AlongTrunk(at - *trunk->shoulder, trunk->left);
            json.Raw("from_shoulder", list(apart.x, apart.y, apart.z));
        }
    }
    return json.Text();
}

}  // namespace

void StartShoulderSensor(const live::Host& host, const decima::OdradekArmType& type) {
    g_type = type;
    g_log = host.log;
    auto* place = Find(host, decima::kOdradekArmPlace);
    if (!place || !live::Hook<OnArmPlace>::Set(host, place))
        host.log("odradek: in first person it goes on hanging from the game's camera");
    auto* turn = Find(host, decima::kOdradekArmTurn);
    if (!turn || !live::Hook<OnArmTurn>::Set(host, turn))
        host.log("odradek: while the player crouches it goes on turning with the head");
}

void StopShoulderSensor() {
    g_eyes.Note(SensorView::Other, Drawn::Flat, 0);
    g_trunk = Trunk{};
    g_hidden_until = 0;
    g_player = nullptr;
    g_arm = nullptr;
}

void NoteSensorView(SensorView view, const void* player, std::uint64_t now) {
    g_player = player;
    g_eyes.Note(view, GameEyes().Showing(now), now);
}

void HideShoulderSensor(std::uint64_t until) { g_hidden_until = until; }

void FeelShoulderSensor(std::uint64_t now, const HandsNow& hands) {
    const auto& forward = hands.forward;
    // A trunk bent flat over the ground points nowhere.
    const bool level = std::hypot(forward.x, forward.y) > 0.25f;
    g_trunk = level ? Trunk{reinterpret_cast<const void*>(hands.player), now, std::atan2(-forward.x, forward.y), hands.drawn_shoulders[0]} : Trunk{};
}

bool OdradekCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "odradek") return false;
    const auto state = decima::ReadOdradekArm(g_arm.load(), g_type);
    core::Json json;
    if (!state) {
        json.Add("ok", false).Add("why", "no arm of the Odradek has been placed yet");
    } else {
        const auto now = GetTickCount64();
        const auto trunk = TrunkNow(now);
        json.Add("ok", true).Add("at_camera", state->at_camera).Add("first_person", state->first_person)
            .Add("animation", state->animation).Add("view", NameOf(g_eyes.Seen(now))).Add("body_drawn", decima::BodyDrawn(g_player))
            .Add("to_parent", state->to_parent).Add("turned", state->turned).Add("kept", g_kept.load())
            .Add("hangs", decima::OdradekHang::Read(g_arm.load(), g_type).has_value()).Add("moved", core::Length(g_hold.shift())).Add("hidden", now < g_hidden_until)
            .Add("aims", state->aims);
        if (state->off) json.Add("off", *state->off);
        if (trunk) json.Add("trunk_left", trunk->left * kDegrees);
        if (trunk && trunk->shoulder) json.Add("shoulder_high", trunk->shoulder->z);
        json.Raw("arm", Place(state->arm, trunk)).Raw("sensor", Place(state->sensor, trunk));
    }
    std::snprintf(answer, size, "%s", json.Text().c_str());
    return true;
}

}  // namespace ds2
