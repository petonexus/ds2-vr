#include "ds2/cargo_view.h"

#include <windows.h>

#include "core/eyes.h"
#include "core/ideas.h"
#include "ds2/cargo_label.h"
#include "ds2/cargo_list.h"
#include "ds2/load_settle.h"
#include "ds2/steering.h"
#include "ds2/vehicle_list.h"
#include "xr/convert.h"
#include "xr/tracked_body.h"

namespace ds2 {
namespace {

// The list stands before him, a little under the level of his eyes, and stays there: he may turn his head to read it, and the arm
// behind his back turns his trunk with it. Check comfort in a headset.
constexpr float kAway = 1.1f, kBelow = 10, kPixel = .00085f;
// The load has settled: a thump and a smaller one. Nothing to settle feels as a piece that stays where it is.
constexpr core::Tick kSettled{.7f, 45, 110, .35f, 35};
// What became of the load is written in the list for so long, and the list waits for the second time with it when the hand is gone.
constexpr std::uint64_t kNoteMs = 4000, kNoteAloneMs = 1500;

}  // namespace

void CargoView::Follow(const xr::StereoFrame& frame, xr::ControllerFrame& controllers, const xr::BodyFeed& body, bool world, bool hands) {
    const auto eyes = xr::ToEyes(frame.views);
    const auto tick = GetTickCount64();
    // The clock of the headset's frames, for two of them can fall into one tick of the other.
    const auto now = frame.display_time > 0 ? static_cast<std::uint64_t>(frame.display_time) / 1'000'000 : tick;
    const bool same = std::exchange(epoch_, frame.ReferenceEpoch()) == frame.ReferenceEpoch();
    const bool may = world && same && controllers.focused && xr::Tracked(frame, true);
    FollowLabel(now, tick, core::HeadFromEyes(eyes), body, may && core::Ideas::On(core::Idea::Label));
    FollowList(now, tick, eyes, controllers, body, may && hands);
}

void CargoView::FollowLabel(std::uint64_t now, std::uint64_t tick, const core::Pose& head, const xr::BodyFeed& body, bool may) {
    const auto held = may ? HeldBoxNow(tick) : std::nullopt;
    const auto to = held ? body.GripsToTracking(head) : std::nullopt;
    std::optional<core::Vec3> face;
    if (to) {
        const auto& box = held->box;
        const auto turn = [&](core::Vec3 v) { return core::Rotate(to->orientation, v); };
        face = core::FaceToward({to->position + turn(box.at), turn(box.right), turn(box.forward), turn(box.up), box.low, box.high}, head.position);
    }
    const float aspect = static_cast<float>(render::kCargoLabelWidth) / static_cast<float>(render::CargoLabelHeight(held && held->goal));
    card_.reset();
    if (label_.Follow(now, head, face, held && held->calm)) card_ = core::LabelOnBox(head, *face, aspect);
    if (card_) facts_ = held->facts, goal_ = held->goal;
}

void CargoView::FollowList(std::uint64_t now, std::uint64_t tick, const core::EyePair& eyes, xr::ControllerFrame& controllers,
                           const xr::BodyFeed& body, bool may) {
    using Step = core::CargoListHand::Step;
    auto& right = controllers.input.right;
    const auto& grip = controllers.pose.right.grip;
    const bool stick_available = controllers.focused && right.active && !right.stick_inactive;
    const bool bound = stick_available && !right.squeeze_inactive && !right.trigger_inactive;
    // On foot and at rest or walking. Once open, a stumble does not close it.
    const void* player = !may || !bound ? nullptr : list() ? RestPlayerLately(tick) : RestPlayer(tick);
    const auto address = reinterpret_cast<std::uintptr_t>(player);
    const core::ListHand hand{grip.valid ? std::optional(grip.pose.position) : std::nullopt, grip.valid && grip.tracked,
                              right.squeeze, right.trigger, body.hand_free(1),
                              // Of a grip pose -Y points from the wrist to the fingers.
                              core::Ideas::On(core::Idea::Side) ? std::optional(core::Rotate(grip.pose.orientation, {0, -1, 0})) : std::nullopt};
    const auto behind = bed_.open() ? Step::None : hand_.Follow(now, core::HeadFromEyes(eyes), hand, player && core::Ideas::On(core::Idea::List));
    const auto vehicle = RightHandAtVehicle(tick);
    const auto beside = hand_.open() || behind != Step::None ? Step::None
        : bed_.Follow(now, vehicle.rested, vehicle.at, right.squeeze, right.trigger, player != nullptr);
    const auto step = behind != Step::None ? behind : beside;
    const auto say = [&](core::CargoNote note) { note_ = note, noted_ = now; };
    if (step == Step::Opens) {
        lit_ = 0;
        note_ = core::CargoNote::None;
        page_.reset();
        board_ = core::PanelBefore(eyes, kAway, kBelow, render::kCargoListWidth * kPixel, render::kCargoListHeight * kPixel);
        tick_ = core::StrongerTick(tick_, {.35f, 25});
    } else if (step == Step::Takes) {
        const auto* row = page_ ? page_->Row(lit_) : nullptr;
        if (row && row->settles) AskToSettleLoad(tick, address);
        else if (row && TakeFromCargoList(tick, *row)) hand_.Took(), bed_.Took();  // the hand feels the piece itself, as with any other
        else {
            say(row ? core::CargoNote::NoFit : core::CargoNote::None);
            tick_ = core::StrongerTick(tick_, core::kStowBlocked);
        }
    }
    if (shove_.Follow(now, core::HeadFromEyes(eyes), hand, hand_.open() && MaySettleLoad())) AskToSettleLoad(tick, address);
    if (const auto settled = TakeLoadSettled()) {
        say(*settled);
        tick_ = core::StrongerTick(tick_, *settled == core::CargoNote::Settled ? kSettled : core::kStowBlocked);
    }
    const bool of_load = note_ != core::CargoNote::None && note_ != core::CargoNote::NoFit;
    if (list()) listed_ = now;
    if (of_load && now - noted_ >= kNoteMs) note_ = core::CargoNote::None;
    const int rows = stick_.Follow(now, right.stick_x, right.stick_y, list(), stick_available);
    if (stick_.owns()) right.stick_x = right.stick_y = 0;
    const auto on_view = [&](bool shown) { g_cargo_list_note = shown ? note_ : core::CargoNote::None; };
    note_alone_ = !list() && page_ && player && of_load && note_ != core::CargoNote::None && now - listed_ < kNoteAloneMs;
    on_view(list() || note_alone_);
    if (note_alone_) return;  // the last page stays under it, and nothing on it can be taken
    if (!list()) {
        page_.reset();
        return;
    }
    const auto lit = core::ListRow(lit_, rows, page_ ? page_->total : 0);
    if (lit != lit_) {
        if (!of_load) note_ = core::CargoNote::None, on_view(true);
        tick_ = core::StrongerTick(tick_, {.15f, 12});
    }
    g_cargo_list_row = lit_ = lit;
    WantCargoList(tick, address, bed_.open());
    page_ = CargoListNow(tick, lit_);
}

core::PanelPlane CargoView::DrawList(render::PanelUi& ui, std::uint32_t& width, std::uint32_t& height) const {
    ui.CargoList(page_ ? &*page_ : nullptr, lit_, note_);
    width = render::kCargoListWidth;
    height = render::kCargoListHeight;
    return board_;
}

core::PanelPlane CargoView::DrawLabel(render::PanelUi& ui, std::uint32_t& width, std::uint32_t& height) const {
    ui.CargoLabel(facts_, goal_);
    width = render::kCargoLabelWidth;
    height = render::CargoLabelHeight(goal_.has_value());
    return *card_;
}

}  // namespace ds2
