// The game's presentation thread owns these copies. The headset can run at a different pace.
#include "ds2/vr_session.h"

#include <windows.h>

#include "core/notice_corner.h"
#include "core/subtitles.h"
#include "core/wrist.h"
#include "ds2/eye_fsr.h"
#include "ds2/forced_view.h"
#include "ds2/one_eye.h"
#include "ds2/pair_load.h"
#include "ds2/picture_form.h"
#include "ds2/qpc.h"
#include "ds2/scene_show.h"
#include "ds2/subtitles.h"
#include "render/frame_ring.h"
#include "render/region_ring.h"

namespace ds2 {

std::string VrSession::TraceCommand(std::string_view request) {
    return pair_flow_.Command(request, running() && state_ == State::Eyes && !frame_generation_, QpcFrequency());
}

std::string VrSession::EyeProofCommand(std::string_view request) {
    return eye_proof_.Command(request, running() && state_ == State::Eyes && !frame_generation_ && !own_frames_ && !panel_open_, ports_.folder);
}

// Retaining the rings across starts keeps full-size textures and a stale first frame, sometimes on another queue.
bool VrSession::ReleasePictures() {
    std::unique_lock lock(producer_, std::try_to_lock);
    for (const auto until = GetTickCount64() + 40; !lock && GetTickCount64() < until; Sleep(1)) if (lock.try_lock()) break;
    if (!lock) return false;
    pair_flow_.Invalidate();
    eye_proof_.Invalidate();
    for (auto& part : hud_) part.store(nullptr);
    ring_.store(nullptr);
    eye_builds_.Forget();
    queue_.Reset();
    device_.Reset();
    return ForgetInterface();
}

void VrSession::Show(const live::Presented& picture) {
    HookTimer timer(Timed::Show);
    const std::unique_lock lock(producer_, std::try_to_lock);
    if (!lock || !on_ || stop_ || done_) return;
    auto ring = ring_.load();
    if (!ring) {
        std::string error;
        device_ = picture.device;
        queue_ = picture.queue;
        ring = render::FrameRing::Create(picture.device, picture.queue, error, own_frames_);
        if (!ring) return;
        ring_ = ring;
    }
    const bool for_screen = ports_.on_screen && ports_.on_screen();  // asked first: one that changes in between makes the next answer Changing
    const auto what = ports_.showing(GetTickCount64());
    const bool halves = what == Drawn::Pair && for_screen, flat = what == Drawn::Flat || halves;
    auto head = ports_.drawn_head ? ports_.drawn_head(picture.qpc) : core::PictureHead{};
    if (flat) {
        head.serial = head.draw_id = head.pose_lease = head.lens = 0;
        head.draw_qpc = 0;
    }
    if (picture.queue != queue_.Get()) {
        // An auxiliary queue on the same card stays outside this ring. A new card cannot inherit it.
        if (picture.device != device_.Get()) fsr::CheckPresentDevice(picture.device);
        return;
    }
    if (what == Drawn::Changing) return;
    if (!flat && !fsr::PairReady(head.draw_id)) return;
    const auto ticket = pair_flow_.ticket();
    render::PublicationTime observed{};
    // A pair that was drawn before the form changed may still have one eye alone.
    const bool in_turn = !flat && own_frames_ && (one_eye::Asked() || one_eye::Single(head.draw_id));
    if (!in_turn) {
        if (!flat && own_frames_ && MayPrepareEye()) eye_builds_.Warm(picture, ports_.log);
        else if ((!flat && !own_frames_) || !KeepEyeOnScreen()) eye_builds_.Rest();
    }
    const bool published = ring->Push(picture.buffer, static_cast<DXGI_COLOR_SPACE_TYPE>(picture.color_space), picture.id,
                                      picture.qpc, flat, head, ticket ? &observed : nullptr,
                                      in_turn ? eye_builds_.For(picture, head.draw_id, ports_.log) : render::FrameRing::Fill{}, halves);
    if (ticket) pair_flow_.Published(ticket, {{picture.id, observed.ordinal}, picture.qpc, observed.before, observed.after, flat});
    if (published) {
        if (what == Drawn::Pair) ++pairs_;
        if (!flat) GamePairLoad().Shown(ring->behind(), picture.queue, head.draw_qpc, picture.qpc);
        if (frame_generation_) pair_wake_.Signal();
    }
    // The interface is copied while both eyes are drawn, and for the screen that takes their place too: the game draws the
    // prompt of an interaction as the terminal it opens comes up as that screen.
    ServeHud(picture, head);
}

// The parts of the interface that the headset shows, copied on the game's queue after the frame that drew them.
void VrSession::ServeHud(const live::Presented& picture, const core::PictureHead& head) {
    bool fresh = false;
    const auto shot = TakeInterface(fresh);
    if (!shot || !shot->OnDevice(picture.device)) return;
    const auto desc = shot->picture->GetDesc();
    const auto width = static_cast<std::uint32_t>(desc.Width), height = desc.Height;
    const auto wrist = core::WristRectsOf(width, height);
    const auto wrist_request = wrist_request_.load();
    const auto tile = core::WristReader::TileOf(wrist_request);
    const auto left = tile ? core::WristReader::Crop(width, height, tile) : wrist.notices;
    const std::array boxes{core::SubtitleRect(width, height), left, core::NoticeRect(width, height), wrist.prompts};
    for (std::size_t part = 0; part < boxes.size(); ++part) {
        // Layer 1 carries only the notice or current loupe crop.
        if (part == 1 && !wrist_request) continue;
        auto ring = hud_[part].load();
        if (part == 2 && !LastForcedView(GetTickCount64()).notices) {  // none of the game's notices is up in first person
            if (ring) ring->Poll();
            continue;
        }
        if (part == 1 && !wrist_sampler_.Due(tile, tile ? GetTickCount64() : 0, fresh)) {
            if (ring) ring->Poll();  // a completed read need not wait for the next 125 ms copy
            continue;
        }
        if (!ring) {
            std::string error;
            using render::RegionUse;
            constexpr std::array uses{RegionUse::Subtitles, RegionUse::Wrist, RegionUse::Prompt, RegionUse::Prompt};
            if (!(ring = render::RegionRing::Create(picture.device, picture.queue, error, uses[part]))) return;
            hud_[part] = ring;
        }
        const bool hidden = part == 0 && subtitles_hold_.load() == static_cast<int>(render::Holds::Nothing) &&
                            subtitles_light_.load() == 0;
        ring->Push(shot->picture.Get(), shot->state, boxes[part], hidden, part == 1 ? wrist_request : 0, head,
                   part == 3 && SceneIsClear());
    }
}

}  // namespace ds2
