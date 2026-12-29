#include "ds2/eye_builds.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include "core/eye_size.h"
#include "ds2/one_eye.h"
#include "ds2/picture_form.h"
#include "render/eye_stops.h"

namespace ds2 {
namespace {

constexpr unsigned kUnused = 300;  // pairs: ten seconds

// PictureForEyes chooses whole blocks up to the player's ceiling. No early allocation above the measured size.
constexpr bool FitsPreparation(std::uint64_t width, unsigned height) {
    const unsigned blocks = height / 144;
    return blocks >= core::kLeastBlocks && blocks <= 14 && width == 256 * blocks && height == 144 * blocks;
}

// A pair whose detail lies in part with what the game wrote.
struct Shared {
    std::shared_ptr<const PairGuide> pair, written;
};

}  // namespace

// The driver takes a while for the first one. Until then the game draws both eyes.
void EyeBuilds::Warm(const live::Presented& picture, const Log& log) {
    // The output stays the same when the render scale changes.
    const auto desc = picture.buffer->GetDesc();
    if (!FitsPreparation(desc.Width, desc.Height) || one_eye::HasPictures()) return Rest();
    Prepare(picture, log);
}

bool EyeBuilds::Prepare(const live::Presented& picture, const Log& log) {
    if (EyeBuildFailed()) return false;
    const auto request = EyeBuildRequest();
    const auto desc = picture.buffer->GetDesc();
    const auto width = static_cast<UINT>(desc.Width);
    const bool retry = refused_ && request != request_ && (MayPrepareEye() || LargerEyeFits());
    if (retry || desc.Format != format_ || width != width_ || desc.Height != height_) {
        // A measured maker can resume at the chosen size. Its credit cannot buy another
        // one, even for a single view already in flight when the output changed.
        if ((OneEyeAtSize() || OneEyeShort()) && (build_ || !MayPrepareEye())) return Rest(), false;
        if (making_.valid()) {  // for another size
            if (making_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
            making_.get();
        }
        one_eye::Ready(false);
        EyePrepared(0);
        // Warm still excludes sizes outside its limit. The normal path may already have admitted one.
        // In either case only actual use and a subsequent card reading can cover the motion.
        warming_ = true;
        build_.reset();
        pairs_ = {}, lent_ = {}, last_ = {};
        format_ = desc.Format, width_ = width, height_ = desc.Height;
        refused_ = false;
        request_ = request;
        const Microsoft::WRL::ComPtr<ID3D12Device> device = picture.device;
        const Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue = picture.queue;
        making_ = std::async(std::launch::async, [device, queue, format = desc.Format, width, height = desc.Height] {
            Making made;
            made.build = render::EyeBuild::Create(device.Get(), queue.Get(), format, width, height, made.why);
            return made;
        });
    }
    if (!build_ && !refused_ && making_.valid() && making_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto made = making_.get();
        build_ = std::move(made.build);
        refused_ = !build_;
        if (refused_) RefuseEyeBuild(request_);
        if (build_ && warming_) EyePrepared(GetTickCount64(), width_ == 3584 && height_ == 2016);
        if (log && !build_) log("VR: the game goes on drawing both eyes: " + made.why);
    }
    return build_ != nullptr;
}

bool EyeBuilds::Make(ID3D12GraphicsCommandList* list, ID3D12Resource* buffer, ID3D12Resource* picture, render::FrameRing::Held& held,
                     std::uint64_t draw, const Log& log) {
    const auto written = GamePairGuides().Written(draw);
    if (!written || !written->turn) return false;
    const auto place = std::ranges::find_if(pairs_, [](const auto& at) { return !at || at.use_count() == 1; });
    if (place == pairs_.end()) return false;
    if (!*place) *place = std::make_shared<PairGuide>();
    auto& pair = **place;
    render::EyeBuild::Made made{pair.motion};
    std::string why;
    const auto& drawn = written->turn->drawn;
    const bool single = drawn[0] != drawn[1];
    const std::size_t other = drawn[0] ? 1 : 0;
    auto& lent = lent_[static_cast<std::size_t>(place - pairs_.begin())];
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> replaced;  // nobody holds this pair, so the card has finished with it
    unlent_ = written->middle.width ? 0 : unlent_ + 1;
    if (unlent_ > kUnused)  // also from those whose turn may never come again
        for (std::size_t i = 0; i < pairs_.size(); ++i) if (pairs_[i] && pairs_[i].use_count() == 1) pairs_[i]->middle = {}, lent_[i].Reset();
    render::EyeBuild::Lending lending{&written->middle};
    if (Microsoft::WRL::ComPtr<ID3D12Device> device; single && written->middle.width && SUCCEEDED(buffer->GetDevice(IID_PPV_ARGS(&device))) &&
                                                     render::StopsOf(device.Get(), written->middle.width, written->middle.height, lent, replaced)) {
        lending.to = lent.Get();
        if (const auto& then = last_[other]) lending.then = &then->middle, lending.then_serial = then->serial, held.push_back(then);
    }
    build_->PreferOwn(one_eye::KeepsItsLight());
    build_->KeepEdges(one_eye::KeepsEdges());
    build_->ClearSky(one_eye::SkyHasNoDepth());
    build_->FillWithOwnDepth(one_eye::FillsWithOwnDepth());
    if (const auto said = limbs_->Look(list, written->motion, *written->turn); said && log) log(*said);
    held.push_back(limbs_);
    const auto request = EyeBuildRequest();
    if (!build_->Record(list, buffer, written->motion, *written->turn, picture, made, why, &lending)) {
        if (made.motion_failed) {
            one_eye::Ready(false);
            RefuseEyeBuild(request);
        }
        if (log && !std::exchange(told_, true)) log("VR: an eye could not be made: " + why);
        return false;
    }
    held.push_back(build_);
    held.push_back(written);
    // A prepared pipeline alone has no picture of the other eye. The ring may have
    // skipped the fill or the first pair may have been missing its guide.
    if (!single && !one_eye::HasPictures()) {
        one_eye::Ready(true);
        if (log) log("VR: a recorded pair is ready for single-view rendering");
    }
    if (warming_ && single) EyeUsed(GetTickCount64()), warming_ = false;
    ++made_;
    for (std::size_t eye = 0; eye < 2; ++eye) if (drawn[eye]) last_[eye] = written->middle.width ? written : nullptr;
    card_us_ = build_->microseconds();
    if (made.given) return true;  // PairGuides::Find goes on finding what the game wrote
    pair.motion = made.motion;
    pair.draw = draw;
    pair.serial = written->serial;
    for (std::size_t eye = 0; eye < 2; ++eye) {
        pair.views[eye] = {made.eyes[eye].drawn, made.eyes[eye].drawn_before, made.eyes[eye].near_plane};
        pair.camera[eye] = made.eyes[eye].camera;
    }
    pair.middle = {};
    std::shared_ptr<const PairGuide> whole = *place;
    if (written->middle.width && (made.lent || !single)) {
        pair.middle = written->middle;
        pair.middle.dense.Reset(), pair.middle.plain.Reset();  // (of another form)
        if (single) pair.middle.stops[other] = lent, pair.middle.has[other] = true, pair.middle.place[other] = written->turn->parts[other];
        const auto shared = std::make_shared<Shared>(*place, written);
        whole = {shared, shared->pair.get()};
    }
    GamePairGuides().Complete(whole);
    held.push_back(whole);
    return true;
}

render::FrameRing::Fill EyeBuilds::For(const live::Presented& picture, std::uint64_t draw, const Log& log) {
    const bool ready = Prepare(picture, log);
    return [this, ready, draw, &log](ID3D12GraphicsCommandList* list, ID3D12Resource* buffer, ID3D12Resource* to, render::FrameRing::Held& held) {
        if (ready && Make(list, buffer, to, held, draw, log)) return true;
        if (ready) {
            build_->Restart();
            one_eye::Ready(false);  // no usable history until a complete pair has been recorded again
        }
        if (one_eye::Single(draw)) return ++skipped_, one_eye::Missed(), false;  // half of it is empty
        list->CopyResource(to, buffer);
        return true;
    };
}

void EyeBuilds::Drop() {
    one_eye::Ready(false);
    EyePrepared(0);
    warming_ = false;
    build_.reset();
    pairs_ = {}, lent_ = {}, last_ = {};
    format_ = DXGI_FORMAT_UNKNOWN;
    width_ = height_ = 0;
    told_ = false;
}

void EyeBuilds::Rest() {
    if (making_.valid()) {
        if (making_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        // A pressure stop can overlap a failed construction. Releasing it must not schedule a retry.
        if (!making_.get().build) RefuseEyeBuild(request_);
    }
    if (format_ != DXGI_FORMAT_UNKNOWN) Drop();
}

void EyeBuilds::Forget() {
    if (making_.valid()) making_.wait(), making_ = {};
    Drop();
}

}  // namespace ds2
