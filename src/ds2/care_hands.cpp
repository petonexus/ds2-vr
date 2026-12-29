#include "ds2/care_hands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <utility>

#include "core/cargo_hold.h"
#include "core/json.h"
#include "ds2/care_action.h"

namespace ds2 {
namespace {

constexpr int kCareAction = 7;  // EDSPlayerActionStateExported
constexpr unsigned kHoldsPod = 2, kRocks = 3;  // the action's phase, and the stage of it

std::mutex g_report_lock;
struct {
    const char* state = "no care action";
    int joint = -1;
    float part = 0, apart = 0, moved = 0;  // apart: the pod from where its mover should have it; moved: how far the hands have taken it
    unsigned frames = 0;
    std::optional<core::Pose> at, game;  // of the pod from the player's place on the floor: to the right, ahead and up; and as the animation has it
} g_report;

float Apart(const core::Pose& a, const core::Pose& b) { return core::Length(a.position - b.position); }
void Say(const char* state) {
    const std::lock_guard lock(g_report_lock);
    g_report.state = state;
}

}  // namespace

std::optional<decima::PodHang> CareHands::Hang() noexcept {
    const auto& tables = GameCare();
    const char* why = "";
    const auto hang = tables ? loan_.Read(player_, *tables, &why) : std::nullopt;
    if (!hang) Say(tables ? why : "another build");
    return hang;
}

void CareHands::Follow(std::uintptr_t player, std::uintptr_t model, const std::optional<decima::HandState>& held,
                       const decima::ArmPoseSample& pose, const ArmAnchor& anchor, const decima::BodyFrame& body, const GripPoses& grips,
                       const std::array<core::HandCurl, 2>& curls, std::uint64_t now) noexcept {
    const float elapsed = static_cast<float>(std::min<std::uint64_t>(now - std::min(now, last_), 100));
    last_ = now;
    handles_ = {};
    const bool cares = held && held->action == kCareAction;
    if (!cares && !loan_.out() && hold_.part() <= 0) {
        refused_ = false;
        return;
    }
    if (player != player_) *this = {};  // the pod of another one is no longer the mod's to move
    player_ = player;
    body_ = body;
    const auto& tables = GameCare();
    const auto run = tables && cares ? decima::RunningCare(player, *tables) : std::nullopt;
    const bool rocks = run && run->phase == kHoldsPod && run->stage == kRocks && !run->room;
    constexpr float kClosed = .35f;  // as core::CareHold tells an open hand
    const bool closed = (!grips[0] || curls[0].grip >= kClosed) && (!grips[1] || curls[1].grip >= kClosed);  // one that is not seen says nothing

    turned_ = core::FromAxes(body.right, body.forward, body.up);
    const core::Pose eyes{core::FromAxes(anchor.right, anchor.up, anchor.back), anchor.eyes};
    const auto room = [&](const core::Pose& at) { return core::Placed({turned_, {}}, core::Placed(eyes, at)); };
    std::optional<core::PodHold::Hands> hands;
    const auto hang = Hang();
    const auto joint = hang ? decima::ReadModelJoint(model, hang->joint) : std::nullopt;
    const std::array animated{AnimatedGrip(pose, anchor, 0), AnimatedGrip(pose, anchor, 1)};
    if (joint && loan_.game() && grips[0] && grips[1] && animated[0] && animated[1]) {
        const auto pod = core::Placed(*joint, core::Placed(hang->hook, *loan_.game()));
        hands = core::PodHold::Hands{{room(*grips[0]), room(*grips[1])}, {room(*animated[0]), room(*animated[1])},
                                     core::Placed({turned_, {}}, pod), turned_};
    }
    const bool before = hold_.holds();
    hold_.Follow(hands, rocks && closed && !refused_, elapsed);
    if (hold_.holds()) {
        const auto back = core::Inverse(core::Placed({turned_, {}}, eyes));
        for (std::size_t side = 0; side < 2; ++side) handles_[side] = core::Placed(back, hold_.gloves()[side]);
        const float moved = hands ? Apart(hold_.pod(), hands->pod) : 0;
        farthest_ = std::max(before ? farthest_ : 0.f, moved);
        const std::lock_guard lock(g_report_lock);
        g_report.state = "the pod goes with the hands";
        g_report.moved = moved;
        ++g_report.frames;
    } else {
        why_ = !cares ? "the action is over" : !rocks ? "the game no longer rocks it" : !hang ? "no place of the pod" : !closed ? "the hands are open"
               : !hands ? "no hands to put it in" : "waits";
        if (cares && rocks && !refused_ && hang) Say(why_);
    }
    if (hold_.holds() != before) {
        if (!before) since_ = now;
        char text[200];
        if (!before) std::snprintf(text, sizeof text, "care: the pod goes into the hands, %.2f m from where the game has it, on joint %d", farthest_, hang ? hang->joint : -1);
        else std::snprintf(text, sizeof text, "care: the pod is the game's again after %.1f s, taken %.2f m away at most: %s", static_cast<float>(now - since_) / 1000, farthest_, why_);
        SayCare(text);
    }
}

void CareHands::Place(std::uintptr_t model) noexcept {
    if (!loan_.out() && hold_.part() <= 0) return;
    const auto hang = Hang();
    if (!hang || !loan_.game()) return;
    if (hold_.part() <= 0) return loan_.Return(*hang);
    const auto joint = decima::ReadModelJoint(model, hang->joint);
    if (!joint || !body_) return;
    const auto hook = core::Placed(*joint, hang->hook), game = core::Placed(hook, *loan_.game());
    if (!loan_.out()) {
        // Before the first change: the pod has to stand where this reading of its mover says. Its entity is of the frame before.
        constexpr float kFrameApart = .15f;
        const auto entity = decima::ReadEntityFrame(reinterpret_cast<const void*>(hang->entity));
        const float apart = entity ? core::Length(body_->Point(entity->position) - game.position) : -1;
        {
            const std::lock_guard lock(g_report_lock);
            g_report.apart = apart;
            g_report.joint = hang->joint;
        }
        if (!(apart >= 0 && apart <= kFrameApart)) {
            refused_ = true;
            Say("the pod is not where its mover should have it");
            char text[120];
            std::snprintf(text, sizeof text, "care: the pod stays the game's, %.2f m from where its mover should have it", apart);
            SayCare(text);
            return;
        }
    }
    const core::Pose room{turned_, {}};
    const auto place = core::Placed(core::Inverse(room), hold_.Between(core::Placed(room, game)));
    loan_.Put(*hang, core::Placed(core::Inverse(hook), place));
    const std::lock_guard lock(g_report_lock);
    g_report.part = hold_.part();
    g_report.at = place;
    g_report.game = game;
}

void CareHands::Drop() noexcept {
    auto loan = loan_;
    if (!loan.left()) loan.Leave();
    *this = {};
    loan_ = loan;
}

void CareHands::Settle(std::uintptr_t player) noexcept {
    if (const auto& tables = GameCare()) loan_.Settle(player, *tables);
}

std::string CareHandsReport() {
    const std::lock_guard lock(g_report_lock);
    core::Json json;
    json.Add("state", g_report.state).Add("joint", g_report.joint).Add("part", g_report.part)
        .Add("apart", g_report.apart).Add("moved", g_report.moved).Add("frames", g_report.frames);
    const auto add = [&](const core::Pose& pose, const char* at, const char* turned) {
        char text[200];
        std::snprintf(text, sizeof text, "[%.3f, %.3f, %.3f]", pose.position.x, pose.position.y, pose.position.z);
        json.Raw(at, text);
        const auto& [x, y, z, w] = pose.orientation;
        std::snprintf(text, sizeof text, "[%.4f, %.4f, %.4f, %.4f]", x, y, z, w);
        json.Raw(turned, text);
    };
    if (g_report.at) add(*g_report.at, "at", "turned");
    if (g_report.game) add(*g_report.game, "game_at", "game_turned");
    return json.Text();
}

}  // namespace ds2
