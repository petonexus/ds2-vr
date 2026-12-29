#include "core/wrist.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/prompt.h"

namespace core {
namespace {

constexpr float kBack = 0.05f, kWristward = 0.03f;  // metres: from the grip out of the back of the hand, and toward the wrist

PixelRect Part(std::uint32_t width, std::uint32_t height, int left, int top, int right, int bottom) {  // in hundredths
    return {width * left / 100, height * top / 100, width * (right - left) / 100, height * (bottom - top) / 100};
}

}  // namespace

WristRects WristRectsOf(std::uint32_t width, std::uint32_t height) {
    if (width < 64 || height < 64) return {};
    return {Part(width, height, 2, 3, 30, 33), Part(width, height, 70, 3, 98, 33), PromptRect(width, height)};
}

PixelRect WristReader::Crop(std::uint32_t width, std::uint32_t height, unsigned tile) {
    if (tile == kWhole && width >= 64 && height >= 64) return {0, 0, width, height};
    if (tile == kObjectives && width >= 64 && height >= 64) return Part(width, height, 0, 0, 50, 25);
    if (!tile || tile > kSide * kSide) return {};
    const auto size = WristRectsOf(width, height).status;
    if (!size.width || !size.height) return {};
    const auto x = (tile - 1) % kSide, y = (tile - 1) / kSide;
    return {(width - size.width) * x / (kSide - 1), (height - size.height) * y / (kSide - 1), size.width, size.height};
}

unsigned WristReader::Follow(bool enabled, Vec3 hand, const Pose& head, std::uint64_t now) {
    awaiting_ = false;
    const auto relative = hand - head.position;
    const float distance = Length(relative);
    enabled = enabled && std::isfinite(distance) && distance > .05f &&
              (tile_ || LookingAtWrist(head, hand, WristGlance::kLet));
    if (!enabled || !active_ || now < last_ || now - last_ > 150) {
        ready_ = extend_ = false;
        tile_ = 0;
        if (enabled) generation_ += kRequestStride;
    }
    active_ = enabled;
    if (!enabled) return 0;
    last_ = now;
    if (!ready_ || extend_) {
        ready_ = true;
        extend_ = distance < .35f;
        start_ = hand;
        relative_ = relative;
        reach_ = distance;
        toward_ = relative * (-1 / distance);
        return 0;
    }

    return 0;  // the magnifier that a pull of the wrist used to open is gone
}

bool WristReader::Whole(bool wanted, std::uint64_t picture, unsigned tag) {
    if (wanted && !whole_) stale_ = picture;
    whole_ = wanted;
    return wanted && tag == kWhole && picture > stale_;
}

bool WristReader::Current(unsigned request, std::uint64_t picture, bool confirmed) {
    if (!request || request != this->request()) return false;
    if (picture != picture_) {
        picture_ = picture;
        changed_ = last_;
    }
    const bool expired = !picture || last_ < changed_ || last_ - changed_ >= 500;
    awaiting_ = tile_ && expired;
    return confirmed && !expired;
}

bool WristSampler::Due(unsigned tile, std::uint64_t now, bool fresh_hud) {
    if (!fresh_hud) return false;
    if (!tile || tile == WristReader::kWhole) {  // markings over the world follow the head, so every frame counts
        last_.reset();
        return true;
    }
    if (last_ && now >= *last_ && now - *last_ < 125) return false;
    last_ = now;
    return true;
}

Pose WristPanel(const Pose& grip) {
    // OpenXR grip: -Y runs toward the fingers and -Z toward the thumb, as arm_retarget.cpp reads the same pose.
    const auto fingers = Rotate(grip.orientation, {0, -1, 0}), back = Rotate(grip.orientation, {-1, 0, 0});
    const auto little = Rotate(grip.orientation, {0, 0, 1});  // the side of the hand away from the thumb
    return {FromAxes(fingers, little, back), grip.position + back * kBack - fingers * kWristward};
}

Pose WristCounter(const Pose& grip, bool right, const Pose& head) {
    constexpr float kUpTheArm = .06f;  // further than the monitor: clear of the gun's grip
    const auto fingers = Rotate(grip.orientation, {0, -1, 0}), back = Rotate(grip.orientation, {right ? 1.f : -1.f, 0, 0});
    const auto spot = grip.position + back * kBack - fingers * kUpTheArm;
    const auto unit = [](Vec3 v) { return v * (1 / std::max(Length(v), 1e-4f)); };
    const auto front = unit(head.position - spot), side = unit(Cross(Rotate(head.orientation, {0, 1, 0}), front));
    return {FromAxes(side, Cross(front, side), front), spot};
}

Pose WristLoad(const Pose& left, const Pose& head) {
    // The watch is 80 mm wide and at most 78 mm high, the bar 23 mm high. Leave space for the tilted watch too.
    const auto centre = WristPanel(left).position;
    const auto unit = [](Vec3 v) { return v * (1 / std::max(Length(v), 1e-4f)); };
    const auto front = unit(head.position - centre);
    const auto across = Cross(Rotate(head.orientation, {0, 1, 0}), front);
    const auto side = Length(across) > 1e-4f ? unit(across) : Rotate(head.orientation, {1, 0, 0});
    const auto up = Cross(front, side);
    return {FromAxes(side, up, front), centre + up * .085f};
}

Pose WristRoll::Follow(const Pose& panel, Vec3 up, std::uint64_t now) {
    const auto x = Rotate(panel.orientation, {1, 0, 0}), y = Rotate(panel.orientation, {0, 1, 0}),
               z = Rotate(panel.orientation, {0, 0, 1});
    const auto flat = up - z * Dot(up, z);
    const float length = Length(flat);
    // Hysteresis: it goes edge-on below 0.2 of a unit and comes back above 0.35.
    edge_ = !(length > (edge_ ? .35f : .2f));
    if (!edge_) {
        // The panel's top is to lie along `flat`: turn by this angle about its normal, from its own top.
        const float target = std::atan2(-Dot(flat, x), Dot(flat, y));
        if (!known_ || !last_ || now < *last_ || now - *last_ > 500) {
            angle_ = target;
        } else {
            constexpr float pi = std::numbers::pi_v<float>;
            float turn = std::remainder(target - angle_, 2 * pi);
            angle_ += turn * (1 - std::exp(-static_cast<float>(now - *last_) / 120));
        }
        known_ = true;
    }
    last_ = now;
    const float c = std::cos(angle_), s = std::sin(angle_);
    return {FromAxes(x * c + y * s, y * c - x * s, z), panel.position};
}

bool WristGlance::Follow(const Pose& head, const Pose& panel) {
    const auto toward = head.position - panel.position;
    const float distance = Length(toward);
    if (distance < 0.05f || distance > (shown_ ? kLetReach : kReach)) return shown_ = false;
    const auto to_eyes = toward * (1 / distance);
    const auto within = [](float degrees) { return std::cos(degrees * std::numbers::pi_v<float> / 180); };
    const bool facing = Dot(Rotate(panel.orientation, {0, 0, 1}), to_eyes) > within(shown_ ? kLet : kTake);
    const bool looked_at = Dot(Rotate(head.orientation, {0, 0, -1}), to_eyes * -1) > within(kTake);
    return shown_ = facing && (shown_ || looked_at);  // the look takes hold, and the back of the wrist keeps it
}

bool WristFacing::Follow(Vec3 eyes, const Pose& panel, float take, float let, float nearest) {
    const auto offset = eyes - panel.position;
    const float distance = Length(offset);
    if (!(distance >= nearest && distance <= (shown_ ? WristGlance::kLetReach : WristGlance::kReach))) return shown_ = false;
    const float degrees = shown_ ? let : take;
    return shown_ = Dot(Rotate(panel.orientation, {0, 0, 1}), offset) >
                    distance * std::cos(degrees * std::numbers::pi_v<float> / 180);
}

bool WristFacing::Hold(Vec3 eyes, const Pose& panel, std::uint64_t now, bool opens) {
    if (!shown_ && !opens) return false;
    const bool was = shown_;
    if (Follow(eyes, panel)) {
        seen_ = now;
        return true;
    }
    return shown_ = was && now >= seen_ && now - seen_ < kLingerMs;
}

bool WristFacing::Looked(const Pose& head, const Pose& panel, std::uint64_t now, bool stays) {
    const float height = panel.position.y - head.position.y;
    if (LookingAtWrist(head, panel.position, looked_ ? kGazeLet : WristGlance::kTake)) {
        gazed_ = now;
        read_ = height;
        return looked_ = true;
    }
    const bool up = stays && height >= kUp && height >= read_ - kSink;
    return looked_ = looked_ && (up || (now >= gazed_ && now - gazed_ < kLingerMs));
}

bool LookingAtWrist(const Pose& head, Vec3 wrist, float degrees) {
    const auto delta = wrist - head.position;
    return Dot(Rotate(head.orientation, {0, 0, -1}), delta) >
           Length(delta) * std::cos(degrees * std::numbers::pi_v<float> / 180);
}

void WristScreen::Restart() {
    place_.Restart();
    last_.reset();
    angle_ = target_ = 0;
}

Pose WristScreen::Follow(const EyePair& eyes, std::uint64_t now) {
    // A horizon panel was nearly outside the view on a 54 degree glance at the hand.
    // Keep it just above the line of sight on a deep glance. Return to level with the reader.
    const float y = Rotate(HeadFromEyes(eyes).orientation, {0, 0, -1}).y;
    const float down = std::asin(std::clamp(-y, -1.0f, 1.0f)) * 180 / std::numbers::pi_v<float>;
    const bool low = down > (target_ > 0 ? 23 : 30);
    const float wanted = low ? std::clamp(down - 6, 32.0f, 70.0f) : 0;
    if (std::abs(wanted - target_) > 4) target_ = wanted;
    if (last_ && now >= *last_) {
        const float ms = static_cast<float>(std::min<std::uint64_t>(now - *last_, 100));
        angle_ += (target_ - angle_) * (1 - std::exp(-ms / 170));
    } else {
        angle_ = target_;
    }
    last_ = now;
    place_.Set(kDistance, angle_);
    return place_.Follow(eyes, now);
}

std::array<ScreenPart, 3> WristScreenLayout(const std::array<PixelSize, 3>& pictures) {
    std::array<ScreenPart, 3> parts;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        parts[i].width = pictures[i].width * WristScreen::kPixel;
        parts[i].height = pictures[i].height * WristScreen::kPixel;
    }
    auto& [status, notices, prompts] = parts;
    const auto gap = [](float before, float after) { return before > 0 && after > 0 ? WristScreen::kGap : 0.0f; };
    const float column = std::max(notices.width, prompts.width);  // the right one
    const float between = gap(status.width, column), stacked = gap(notices.height, prompts.height);
    const float wide = status.width + between + column;
    const float tall = std::max(status.height, notices.height + stacked + prompts.height);
    const auto put = [](ScreenPart& part, float left, float top) {  // by its top left corner, from the middle of the whole
        part.x = left + part.width / 2;
        part.y = top - part.height / 2;
    };
    put(status, -wide / 2, tall / 2);
    put(notices, -wide / 2 + status.width + between, tall / 2);
    put(prompts, -wide / 2 + status.width + between, tall / 2 - notices.height - stacked);
    return parts;
}

}  // namespace core
