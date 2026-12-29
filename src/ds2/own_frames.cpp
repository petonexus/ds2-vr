#include "ds2/own_frames.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "core/pair_pace.h"
#include "ds2/one_eye.h"
#include "ds2/own_body.h"
#include "ds2/own_cut.h"
#include "ds2/pair_load.h"
#include "ds2/qpc.h"
#include "render/card_steps.h"
#include "xr/convert.h"

namespace ds2 {
namespace {

std::array<float, 4> Spans(const XrFovf& fov) {
    return {std::tan(fov.angleLeft), std::tan(fov.angleRight), std::tan(fov.angleDown), std::tan(fov.angleUp)};
}

// When the camera of a pair was taken, in seconds. 0: it is no pair, or nobody knows.
double DrawnAt(const render::RingPicture& picture) {
    return picture.flat || picture.head.draw_qpc <= 0 ? 0 : static_cast<double>(picture.head.draw_qpc) / static_cast<double>(QpcFrequency());
}

bool Says(const wchar_t* name, wchar_t what) {
    wchar_t option[2]{};
    return GetEnvironmentVariableW(name, option, 2) == 1 && option[0] == what;
}

}  // namespace

bool OwnFrames::Asked() { return Says(L"DS2VR_OWN_FRAMES", L'1'); }
// Also in a game that starts with one eye at a time, whose pairs have none: the form of the picture may change to one with a middle.
bool OwnFrames::MiddleAsked() { return !Says(L"DS2VR_OWN_MIDDLE", L'0'); }

OwnFrames::Kind OwnFrames::KindOf(const render::RingPicture& picture) {
    return {picture.texture->GetDesc().Format, picture.color, picture.width, picture.height};
}

std::unique_ptr<OwnFrames> OwnFrames::Open(ID3D12Device* device, OwnFrameCounts& counts, Log log, std::string& error) {
    std::unique_ptr<OwnFrames> own(new OwnFrames(counts, std::move(log)));
    own->device_ = device;
    const D3D12_COMMAND_QUEUE_DESC desc{D3D12_COMMAND_LIST_TYPE_DIRECT};
    if (FAILED(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&own->queue_)))) {
        error = "the graphics card gives no second queue";
        return nullptr;
    }
    counts.Reset();
    GamePairGuides().Want(true);
    return own;
}

OwnFrames::~OwnFrames() {
    GamePairGuides().Want(false);
    GamePairGuides().WantMiddle(false);
}

std::shared_ptr<const render::RingPicture> OwnFrames::Newest(const render::FrameRing& ring, const FindHead& find) {
    // The headset's thread can stand still for longer than a pair takes, in the runtime mostly. With only the newest of the pairs that
    // came meanwhile nothing would lead to it, and the world would stand for two pairs more.
    if (const auto newest = ring.Newest(); newest && (!seen_ || newest->publication < seen_)) seen_ = newest->publication - 1;  // a first look
    for (auto& next : ring.After(seen_)) {
        if (!next) continue;
        seen_ = next->publication;
        waiting_.push_back(std::move(next));
    }
    const double due = display_ + refresh_;  // the refresh that comes next
    while (!waiting_.empty() && ring.Finished(*waiting_.front())) {
        if (const double drawn = DrawnAt(*waiting_.front()); drawn > 0) {
            playout_.Came(drawn, due, refresh_, core::RefreshesPerPair(std::llround(refresh_ * 1e9)) * refresh_);
            GamePairLoad().Finished(waiting_.front()->head.draw_qpc);
        }
        finished_.push_back(std::move(waiting_.front()));
        waiting_.pop_front();
    }
    playout_.GoOn(!past_late || *past_late != 0);
    playout_.Turn(due, refresh_);
    const auto turn = [&] {
        if (refused_ || !newest_.picture || !DrawnAt(*finished_.front())) return true;
        return playout_.Next(DrawnAt(*newest_.picture), finished_.size(), joined_);
    };
    while (!finished_.empty() && turn()) {
        auto picture = std::move(finished_.front());
        finished_.pop_front();
        auto head = picture->flat ? std::nullopt : find(*picture);
        Arrived(std::move(picture), std::move(head));
    }
    return newest_.picture;
}

render::RegionNewest OwnFrames::Newest(const render::RegionRing& ring, std::size_t part, const render::RegionNewest& held) {
    auto& waiting = parts_[part];
    if (!waiting.picture) waiting = ring.Newest(held);
    if (waiting.picture && !ring.Finished(*waiting.picture)) return held;
    return std::exchange(waiting, {});
}

void OwnFrames::Arrived(std::shared_ptr<const render::RingPicture> picture, std::optional<Head> head) {
    before_ = std::move(newest_);
    newest_ = {std::move(picture), nullptr, head};
    const auto& at = *newest_.picture;
    if (!at.flat) newest_.guide = GamePairGuides().Find(at.head.draw_id, true);
    const bool pairs = !at.flat && before_.picture && !before_.picture->flat && KindOf(at) == KindOf(*before_.picture);
    if (!at.flat) ++unhelped_;
    const bool heads = pairs && head && before_.head && head->epoch == before_.head->epoch;
    const bool known = heads && newest_.guide && before_.guide;
    const bool follows = known && newest_.guide->serial == before_.guide->serial + 1;
    Motion motion{newest_.guide, {}};
    for (std::size_t eye = 0; follows && eye < 2; ++eye) {
        const auto& view = newest_.guide->views[eye];
        const auto now = xr::ToCore(head->poses[eye]), then = xr::ToCore(before_.head->poses[eye]);
        const auto came = core::Rotate(core::Conjugate(now.orientation), now.position - then.position);
        motion.eyes[eye] = {view.now, view.before, view.near_plane, Spans(head->fov[eye]), Spans(before_.head->fov[eye]),
                            core::TurnedBefore(now, then), newest_.guide->camera[eye], {came.x, came.y, came.z}};
        motion.eyes[eye].body = BodyOfPair(*head, *before_.head, eye, at.head.pose_lease, GoesAlong(), hands.On());
    }
    const float turned = follows ? TurnedAlone(motion.eyes[0], motion.guide->motion.width, motion.guide->motion.height) : 0;
    const bool leads = follows && turned < kCutDegrees;
    snapped_ = turned > kSnapDegrees;
    if (pairs && !leads) ++(!heads ? counts_.no_head : !known ? counts_.no_motion : counts_.gaps);
    if (!leads) {
        joined_ = 0;
        motions_.clear();
        if (warp_) warp_->Restart();
    }
    playout_.Reach(DrawnAt(leads ? *before_.picture : at), !finished_.empty());
    if (!leads) return;
    ++joined_;
    motions_.push_back(std::move(motion));
}

void OwnFrames::Seen(const render::RingPicture* shown, std::int64_t display, std::int64_t refresh) {
    if (display <= 0 || refresh <= 0) return;
    display_ = static_cast<double>(display) * 1e-9;
    refresh_ = static_cast<double>(refresh) * 1e-9;
    if (!shown || shown != newest_.picture.get() || !newest_.head || newest_.head->display <= 0) return;
    // The picture has waited for its turn by now, so this holds the delay of the clock too.
    lead_.Saw(static_cast<double>(display - newest_.head->display) * 1e-9);
    counts_.lead_ms = static_cast<unsigned>(std::lround(lead_.seconds() * 1000));
}

std::optional<float> OwnFrames::Between(const render::RingPicture& shown) const {
    // Both pairs need their own motion: the older one's says how what the newest hides went on.
    if (refused_ || joined_ < playout_.kJoined || &shown != newest_.picture.get()) return {};
    const auto moment = playout_.Between(DrawnAt(*before_.picture), DrawnAt(shown));
    if (!moment.plain && !(snapped_ && moment.part > 1)) return moment.part;
    const auto gone = GoneOn(1);
    return core::Length(gone[0]) + core::Length(gone[1]) > 0 ? std::optional(1.f) : std::nullopt;
}

core::Magazines OwnFrames::MagazinesAt(float part) const {
    if (!newest_.head) return {};
    return before_.head ? core::Between(before_.head->magazines, newest_.head->magazines, part) : newest_.head->magazines;
}

bool OwnFrames::GoesAlong() { return place.On(); }

std::array<core::Vec3, 3> OwnFrames::GoneOn(float part) const {
    if (!look_ || !before_.head || !newest_.head || !GoesAlong()) return {};
    std::array<core::Vec3, 3> seen, now;
    for (std::size_t eye = 0; eye < 2; ++eye) {
        seen[eye] = core::PlaceAt(xr::ToCore(before_.head->poses[eye]).position, xr::ToCore(newest_.head->poses[eye]).position, part);
        now[eye] = xr::ToCore((*look_)[eye]).position;
    }
    seen[2] = core::PlaceAt(BodyOf(before_.head->poses, before_.head->look).neck, BodyOf(newest_.head->poses, newest_.head->look).neck, part);
    now[2] = BodyOf(*look_, xr::ToCore((*look_)[0]).orientation).neck;
    return core::GoneOn(seen, now);
}

std::array<XrPosef, 2> OwnFrames::EyesAt(float part, std::array<XrPosef, 2> drawn) const {
    const auto gone = GoneOn(part);
    for (std::size_t eye = 0; before_.head && newest_.head && eye < drawn.size(); ++eye) {
        // A shift, since in the scope the heads kept here stand still at the origin (Scope::Still).
        const auto newest = xr::ToCore(newest_.head->poses[eye]).position;
        const auto shift = core::PlaceAt(xr::ToCore(before_.head->poses[eye]).position, newest, part) - newest + gone[eye];
        auto& at = drawn[eye].position;
        at = {at.x + shift.x, at.y + shift.y, at.z + shift.z};
    }
    return drawn;
}

std::optional<float> OwnFrames::HeadingAt(float part) const {
    if (!newest_.head) return {};
    return HeadingBetween(before_.head ? before_.head->heading : std::nullopt, newest_.head->heading, part);
}

std::optional<core::EvenTurn::Moment> OwnFrames::Turned(std::optional<float> part) const {
    const auto of = [](const std::optional<Head>& head) {
        return head && head->heading ? std::optional(core::EvenTurn::Moment{head->display, *head->heading}) : std::nullopt;
    };
    const auto newest = of(newest_.head);
    return newest ? std::optional(MomentBetween(part ? of(before_.head) : std::nullopt, *newest, part.value_or(1))) : std::nullopt;
}

const render::SbsSource* OwnFrames::Refuse(const std::string& why) {
    refused_ = true;
    if (log_) log_("VR: the mod makes no frames of its own: " + why);
    return nullptr;
}

const render::MiddleDetail* OwnFrames::DetailOf(ID3D12GraphicsCommandList* list, render::DenseEyes& dense, const Pair& pair, const Pair& other) {
    if (!pair.guide || !pair.guide->middle.width) return nullptr;
    read_.push_back(pair.guide);
    return dense.Of(list, pair.guide->middle, pair.guide->draw, other.guide ? other.guide->draw : 0);
}

void OwnFrames::LetGoWarp() {
    read_.push_back(std::shared_ptr<const void>(std::move(warp_)));
    read_.push_back(std::shared_ptr<const void>(std::move(made_)));
}

// The passes of one kind of queue cannot run on the other, so they are made anew. The headset goes on with the game's own pictures meanwhile.
void OwnFrames::Beside(bool on) {
    std::string why = "the graphics card gives no compute queue";
    if (on && !beside_) {
        const D3D12_COMMAND_QUEUE_DESC desc{D3D12_COMMAND_LIST_TYPE_COMPUTE};
        if (SUCCEEDED(device_->CreateCommandQueue(&desc, IID_PPV_ARGS(&beside_queue_)))) beside_ = render::GpuWork::Create(device_.Get(), beside_queue_.Get(), why);
        beside_refused_ = !beside_;
        if (beside_refused_ && log_) log_("VR: the mod's frames stay on the drawing queue: " + why);
    }
    on = on && beside_;
    if (std::exchange(beside_on_, on) == on) return;
    if (making_.valid()) making_.get();  // for the other queue
    if (warp_) LetGoWarp();
    last_made_ = {};
    if (log_) log_(on ? "VR: the mod makes its frames on a compute queue, beside the game's drawing" : "VR: the mod makes its frames on the drawing queue");
}

std::optional<const render::SbsSource*> OwnFrames::Ahead(render::GpuWork& draws, const render::SbsBlit& blit, std::optional<float> part,
                                                       render::DenseEyes* dense) {
    if (beside_refused_ && beside.On()) beside.Turn(false);  // his menu says what holds
    const bool wanted = beside.On();
    if (wanted != beside_on_) Beside(wanted);
    if (dense && !dense->Beside(beside_on_)) {  // the middle stays as it is, and so all goes back to the queue that it is on
        beside_refused_ = true;
        if (log_) log_("VR: the mod's frames go back to the drawing queue: the graphics card refused what makes the sharper middle there");
        beside.Turn(false), Beside(false);
    }
    if (!beside_on_) return {};
    const render::SbsSource* made = nullptr;
    std::string why;
    // The list before may still read what this one writes, and the pictures of the pairs change their state in both.
    const bool sent = beside_->After(draws) && beside_->Run([&](ID3D12GraphicsCommandList* list) { made = Record(list, blit, part, dense); }, why) &&
                      draws.After(*beside_);
    return sent ? made : Refuse(why.empty() ? "the graphics card is gone" : why);
}

const render::SbsSource* OwnFrames::Record(ID3D12GraphicsCommandList* list, const render::SbsBlit& blit, std::optional<float> part,
                                           render::DenseEyes* dense) {
    made_now_ = kept_ = false;
    const auto* before = dense ? DetailOf(list, *dense, before_, newest_) : nullptr;
    detail_newest_ = dense ? DetailOf(list, *dense, newest_, before_) : nullptr;
    detail_made_ = before && detail_newest_ ? dense->Between(*before, *detail_newest_) : nullptr;
    render::OwnSteps().Mark("middle");
    if (refused_ || !newest_.picture) return nullptr;
    std::string why;
    const auto& picture = *newest_.picture;
    if (!motions_.empty()) {
        const auto kind = KindOf(picture);
        // The player chose another size of the picture, or HDR.
        if (warp_ && (kind != kind_ || !warp_->Fits(motions_.back().guide->motion))) {
            LetGoWarp();
        }
        // The driver takes a third of a second for the first one on a computer. The headset goes on with the game's own pictures.
        if (!warp_ && !making_.valid()) {
            kind_ = kind;
            making_ = std::async(std::launch::async, [device = device_, queue = beside_on_ ? beside_queue_ : queue_, kind] {
                Making made;
                made.warp = render::FrameWarp::Create(device.Get(), queue.Get(), kind.format, kind.width, kind.height, made.why);
                return made;
            });
        }
        if (!warp_ && making_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            if (motions_.size() > 2) motions_.erase(motions_.begin(), motions_.end() - 2);  // it starts from two pairs
            ++counts_.plain;
            return nullptr;
        }
        if (!warp_) {
            const auto transfer = render::SbsTransferForColorSpace(kind_.color);
            auto made = making_.get();
            if (!made.warp && beside_on_) {  // Ahead goes back to the drawing queue at the next refresh
                beside_refused_ = true;
                if (log_) log_("VR: the mod's frames go back to the drawing queue: " + made.why);
                return nullptr;
            }
            if (!made.warp) return Refuse(made.why);
            if (!transfer) return Refuse("the color space of the picture is not known");
            if (!(made_ = blit.Bind(made.warp->picture(), *transfer, why))) return Refuse(why);
            warp_ = std::move(made.warp);
            if (kind != kind_) {  // it changed meanwhile, and the next pair makes another
                ++counts_.plain;
                return nullptr;
            }
        }
        for (auto& motion : motions_) {
            read_.push_back(motion.guide);
            const bool last = &motion == &motions_.back();  // (the pictures of an older one are gone)
            if (!warp_->RecordMotion(list, motion.guide->motion, motion.eyes, last ? before_.picture->texture.Get() : nullptr,
                                     last ? picture.texture.Get() : nullptr, why)) return Refuse(why);
        }
        motions_.clear();
        render::OwnSteps().Mark("motion");
    }
    const auto middles = detail_made_ ? std::optional(render::FrameWarp::Middles{*before, *detail_newest_, *detail_made_}) : std::nullopt;
    render::FrameWarp::Later later{};
    if (part && newest_.head) {
        const auto gone = GoneOn(*part);
        for (std::size_t eye = 0; eye < later.eyes.size(); ++eye) {
            const auto look = xr::ToCore(newest_.head->poses[eye]).orientation;
            later.eyes[eye] = InView(look, gone[eye]), later.neck[eye] = InView(look, gone[2]);
        }
    }
    const Made asked{picture.publication, part.value_or(0), made_.get(), detail_made_ ? detail_made_->eyes[0] : nullptr, later};
    kept_ = part && warp_ && warp_->ready() && asked == last_made_;
    if (kept_) ++counts_.stood;
    if (!kept_) last_made_ = {};
    if (kept_ || (part && warp_ && warp_->ready() &&
        warp_->RecordPicture(list, before_.picture->texture.Get(), picture.texture.Get(), *part, why, middles ? &*middles : nullptr, later))) {
        made_now_ = true;
        last_made_ = asked;
        unhelped_ = 0;
        ++counts_.made;
        if (*part > 1) ++counts_.beyond;
        return made_.get();
    }
    ++counts_.plain;
    return nullptr;
}

void OwnFrames::Submitted(const render::GpuWork& gpu, std::shared_ptr<const render::RingPicture> shown,
                          const std::array<render::RegionNewest, 4>& parts) {
    while (!held_.empty() && gpu.finished(held_.front().list)) held_.pop_front();
    const auto list = gpu.submitted();
    counts_.list_us = gpu.least_us();
    if (!held_.empty() && held_.back().list == list && read_.empty()) return;
    if (std::exchange(made_now_, false) && !kept_ && warp_) {
        warp_->Submitted(list);
        for (auto known = list; known > 0 && list - known < 8; --known) {
            if (!gpu.finished(known)) continue;
            counts_.card_us = warp_->MicrosecondsOf(known);
            break;
        }
    }
    Held held{list, std::exchange(read_, {})};
    held.what.push_back(before_.picture);
    held.what.push_back(newest_.picture);
    held.what.push_back(std::move(shown));
    for (const auto& part : parts) held.what.push_back(part.picture);
    held_.push_back(std::move(held));
}

}  // namespace ds2
