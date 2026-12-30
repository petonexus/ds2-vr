// The form of the picture for the panel that compares them, and what the player says of it.
#include "decima/render_settings.h"
#include "ds2/eyes.h"
#include "ds2/one_eye.h"
#include "ds2/panel.h"
#include "ds2/picture_form.h"
#include "ds2/qpc.h"
#include "ds2/texture_room.h"
#include "ds2/view_probe.h"
#include "ds2/view_report.h"
#include "ds2/vr_session.h"

namespace ds2 {
namespace {

// Where he stands in the world and which way he looks, so that the same place can be found again.
std::string Place() {
    const auto made = MainCamera(GetTickCount64());
    const auto camera = made && made->built ? std::optional(made->built->frustum) : made ? made->input : std::nullopt;
    return camera ? "at " + views::Numbers(camera->position) + " towards " + views::Numbers(camera->axis_forward) : "at a place that is not known";
}

}  // namespace

void VrSession::NotePicture(Panel& panel, std::uint64_t now) {
    std::uint64_t read_at = 0;
    const auto free = memory_.Free(&read_at);
    TellCardRoom(free, memory_.Crowded(), now, read_at);
    CrowdTextures(memory_.Crowded());
    const auto form = CurrentPictureForm();
    const auto eyes = one_eye::Counted();
    auto picture = picture_watch_.Of(now, form, one_eye::Alone(), eyes.his || OneEyeShort());
    const float busy = shares_.busy();
    picture.ofxr_loaded = frame_generation_.load(std::memory_order_relaxed);
    picture.offered = own_frames_;
    picture.full = WholeEyesShort() || OneEyeShort(), picture.room = WholeEyesNeed();
    picture.pairs = static_cast<unsigned>(rate_.load());
    picture.card = busy < 0 ? -1 : static_cast<int>(busy * 100 + .5f);
    const auto share = EyeScale(&picture.pico_limit);
    picture.drawn = static_cast<int>(share * 100 + .5f);
    const auto width = static_cast<std::int32_t>(2 * eye_width_), height = static_cast<std::int32_t>(eye_height_);
    const auto scale = decima::SnapEyeScale(share, width, height);
    picture.drawn_px = {static_cast<unsigned>(decima::DrawnLength(width, scale) / 2),
                        static_cast<unsigned>(decima::DrawnLength(height, scale))};
    if (const auto wide = LoneEyeWidth()) picture.drawn_px[0] = static_cast<unsigned>(wide);
    picture.dlss_px = EyePixels({eye_width_, eye_height_});
    picture.headset_px = {headset_width_, headset_height_};
    std::int64_t period = 0;
    unsigned views = 0;
    if (panel_open_) {
        period = display_period_ns_.load(std::memory_order_relaxed);
        if (state_.load(std::memory_order_relaxed) == State::Eyes) views = eyes.views;
        const auto input = pair_path_.InputForPanel();
        if (input.present && input.Current(QpcTicks(), QpcFrequency())) {
            const auto high = static_cast<unsigned>(input.height);
            if (input.left > 0 && input.right > 0 && views != 1) {
                picture.measured_px = {static_cast<unsigned>(input.left), static_cast<unsigned>(input.right), high};
            } else if (views == 1 && form == PictureForm::OneEye && picture.offered && picture.pairs && !picture.full &&
                       !picture.room.build_failed && !picture.both && !picture.changing && ((input.left > 0) != (input.right > 0))) {
                // The active eye alternates. Show its input size without rebuilding the text for every switch.
                picture.measured_single = {static_cast<unsigned>(input.left ? input.left : input.right), high};
            }
        }
    }
    const bool larger = WholeEyesFit() || LargerEyeFits();
    panel.SetPicture(picture, period, views, larger);
    // Failure can arrive while the larger image is already unavailable. Report the change once.
    const std::array<int, 3> whole{static_cast<int>(form), larger, picture.room.build_failed ? 2 : static_cast<int>(picture.full)};
    if (ports_.log && whole != whole_told_) ports_.log("VR: the larger eyes: " + std::string(PictureFormKey(form)) + " " + WholeEyesReport());
    whole_told_ = whole;
    const auto best = panel.TakeBest();
    if (best && ports_.log) {
        ports_.log("VR: he finds the picture best in the form " + std::string(PictureFormKey(*best)) + " " + Place() + ", " + std::to_string(picture.pairs) +
                   " pairs a second, the card works " + std::to_string(picture.card) + " %, drawn at " + std::to_string(picture.drawn) + " %" + (picture.both ? ", both eyes" : ""));
    }
}

}  // namespace ds2
