// The camera for which the game places its markings, as seen from the head that each picture was drawn from.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <numbers>
#include <optional>

#include "core/frame_heads.h"
#include "decima/head_view.h"
#include "ds2/room_view.h"
#include "ds2/view_report.h"

namespace ds2 {

struct MarksCamera {
    float across = 0;  // tangent of half of the width of its lens
    core::Quat turn;   // as seen from the head of that frame
    std::optional<RoomCaption> caption{};
};

// The eyes get the head and the headset's lens in copies of their own. The camera that the markings are placed for keeps the
// game's: on foot it follows the look, and on a ride, a ladder or a rope it stays with that, whatever the head does.
inline std::optional<MarksCamera> MarksCameraOf(const views::Construction& made) noexcept {
    if (!made.input || !made.built || !(made.input->near_plane > 0)) return {};
    const auto turn = decima::TurnBetween(made.built->frustum, *made.input);
    return turn ? std::optional(MarksCamera{made.input->right / made.input->near_plane, *turn}) : std::nullopt;
}

// Written by the game's thread and read by the headset's.
class MarksFrames {
public:
    static constexpr std::uint64_t kFreshMs = 250;
    void Note(std::uint64_t head, std::uint64_t now, const MarksCamera& camera) {
        const std::lock_guard lock(lock_);
        const auto& old = frames_[(next_ + frames_.size() - 1) % frames_.size()].camera.caption;
        if (old && (!camera.caption || old->place != camera.caption->place || old->guide != camera.caption->guide ||
                    (old->quiet_focus && !camera.caption->quiet_focus)))
            for (auto& frame : frames_) frame.camera.caption.reset();  // never revive a withdrawn offer
        frames_[next_++ % frames_.size()] = {head, now, camera};
    }
    // Of the frame that was drawn from the head with this serial, or the newest one when that is not known.
    std::optional<MarksCamera> Of(std::uint64_t head, std::uint64_t now) const {
        const std::lock_guard lock(lock_);
        std::optional<MarksCamera> newest;
        for (std::size_t back = 1; back <= frames_.size(); ++back) {
            const auto& frame = frames_[(next_ + frames_.size() - back) % frames_.size()];
            if (!frame.at || (frame.at < now && now - frame.at > kFreshMs)) break;
            if (head && frame.head == head) {
                auto match = frame.camera;
                // Keep the native picture aligned a little longer than an action.
                if (frame.at < now && now - frame.at > 100) match.caption.reset();
                return match;
            }
            if (!newest) newest = frame.camera;
        }
        if (newest) newest->caption.reset();  // no matching head for this interface
        return newest;
    }

private:
    struct Frame {
        std::uint64_t head = 0, at = 0;
        MarksCamera camera;
    };
    mutable std::mutex lock_;
    std::array<Frame, 16> frames_{};  // more than the pictures on their way to the headset
    std::size_t next_ = 0;
};

// Of the heads that were sent, the one that the game drew this interface for. With the mod's own frames the picture before the eyes is
// up to a tenth of a second older than the newest interface, so the head of that picture would swing the markings with every turn. Issue 170.
template <typename Heads>
auto HeadOfMarks(const Heads& sent, const core::PictureHead& interface_head) -> decltype(&*sent.begin()) {
    const auto head = std::ranges::find_if(sent, [&](const auto& one) { return interface_head.Names(one.serial, one.lease); });
    return head == sent.end() ? nullptr : &*head;
}

// Degrees between two ways a head looks.
inline float TurnApart(core::Quat a, core::Quat b) {
    const float half = std::min(1.f, std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w));
    return 2 * std::acos(half) * 180 / std::numbers::pi_v<float>;
}

}  // namespace ds2
