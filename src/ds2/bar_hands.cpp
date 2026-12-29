#include "ds2/bar_hands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <utility>

#include "ds2/near_people.h"

namespace ds2 {
namespace {

constexpr unsigned kMotorcycleCamera = 181, kTruckCamera = 182;
constexpr int kRiding = 14;

core::Vec3 InModel(const ArmAnchor& anchor, core::Vec3 from_eyes) {
    return anchor.eyes + anchor.right * from_eyes.x + anchor.up * from_eyes.y + anchor.back * from_eyes.z;
}

struct BarFrame {
    std::uint64_t tick;
    decima::BodyFrame rider;
    std::optional<LocalBars> bars;
    std::array<std::optional<core::Vec3>, 2> palms, thumbs, wrists;  // the first two of the animation, the last as drawn
    std::array<bool, 2> kept;
    std::array<float, 2> off;  // metres from the drawn wrist to the animation's
    core::Vec3 eyes, back;     // the neutral eyes, and the way behind them
};
constexpr std::size_t kKept = 512, kAnswered = 60;
std::mutex g_lock;
std::array<BarFrame, kKept> g_frames;
std::uint64_t g_count = 0;
struct Ride {
    std::uint64_t last = 0, frames = 0, without_bar = 0;
    std::array<std::uint64_t, 2> kept{};
    std::array<float, 2> off{};
    float turned = 0;
} g_ride;

void Append(std::string& row, double value, int decimals) {
    char text[40];
    row.append(text, static_cast<std::size_t>(std::snprintf(text, sizeof text, "%s%.*f", row.back() == '[' ? "" : ",", decimals, value)));
}

// number, tick, then the rider's root in the world with its forward and up, and all the rest in the axes of that root: the bar
// with its right, forward and up, the throttle, the bike with its forward and up, then the angle, the steering and the game's
// signed speed. Then for each hand the handle, the direction of its thumb, the drawn wrist, its distance and whether it is kept;
// at the end the neutral eyes and the way behind them.
std::string Row(std::uint64_t number, const BarFrame& frame) {
    std::string row = "[";
    Append(row, static_cast<double>(number), 0);
    Append(row, static_cast<double>(frame.tick), 0);
    const auto vec = [&](core::Vec3 v) { for (const float value : {v.x, v.y, v.z}) Append(row, value, 4); };
    for (const double value : frame.rider.position) Append(row, value, 4);
    vec(frame.rider.forward);
    vec(frame.rider.up);
    const auto at = [&](const decima::BodyFrame& part) { vec(frame.rider.Point(part.position)); };
    const auto axis = [&](core::Vec3 world) { vec(frame.rider.Direction(world)); };
    const auto none = [&](int numbers) { while (numbers--) row += row.back() == '[' ? "null" : ",null"; };
    if (frame.bars) {
        const auto& [bike, bar, throttle, index, steering, angle, drive, longitudinal] = frame.bars->sample;
        at(bar), axis(bar.right), axis(bar.forward), axis(bar.up);
        at(throttle);
        at(bike), axis(bike.forward), axis(bike.up);
        for (const float value : {angle, steering, longitudinal}) Append(row, value, 4);
    } else none(27);
    for (std::size_t side = 0; side < 2; ++side) {
        for (const auto& point : {frame.palms[side], frame.thumbs[side], frame.wrists[side]}) {
            if (point) vec(*point);
            else none(3);
        }
        Append(row, frame.off[side], 4);
        Append(row, frame.kept[side], 0);
    }
    vec(frame.eyes);
    vec(frame.back);
    return row + "]";
}

}  // namespace

std::optional<core::Pose> AnimatedGrip(const decima::ArmPoseSample& pose, const ArmAnchor& anchor, std::size_t side) noexcept {
    // The same hand as in ReachGrips, the other way round.
    constexpr float kPalm = 0.08f, kDepth = 0.03f;
    const auto& knuckles = pose.hands[side];
    if (!knuckles) return {};
    const auto wrist = pose.joints[3 * side + 2].model;
    auto fingers = knuckles->middle - wrist, thumbward = knuckles->index - knuckles->little;
    const float length = core::Length(fingers);
    if (!(length > 0.0001f)) return {};
    fingers = fingers * (1 / length);
    thumbward = thumbward - fingers * core::Dot(thumbward, fingers);
    const float width = core::Length(thumbward);
    if (!(width > 0.0001f)) return {};
    thumbward = thumbward * (1 / width);
    // OpenXR: the fingers of a fist leave along -Y, the thumb is at -Z, and the palm faces +X of a left grip, -X of a right.
    const auto across = core::Cross(fingers, thumbward);
    const auto palm = wrist + fingers * kPalm + across * (side == 0 ? kDepth : -kDepth);
    const auto axis = [&](core::Vec3 v) { return core::Vec3{core::Dot(v, anchor.right), core::Dot(v, anchor.up), core::Dot(v, anchor.back)}; };
    const auto place = anchor.FromEyes(palm);
    if (!std::isfinite(core::Length(place))) return {};
    return core::Pose{core::FromAxes(axis(across), axis(fingers * -1.f), axis(thumbward * -1.f)), place};
}

void BarHands::Follow(const decima::ArmPoseSample& pose, const ArmAnchor& anchor, const std::optional<decima::HandState>& held,
                      unsigned camera, std::uint64_t now) noexcept {
    constexpr float kOnBar = .20f;  // metres that a full turn of the bar moves a hand
    constexpr std::uint64_t kWithoutFingers = 150;  // ms that a hand keeps its place while its joints cannot be read
    const auto before = std::exchange(handles_, {});
    if (camera != kMotorcycleCamera || !held || held->action != kRiding) {
        riding_ = {};
        return;
    }
    const bool weapon = decima::WeaponOut(*held);
    for (std::size_t side = 0; side < handles_.size(); ++side) {
        if (held->cargo[side] || (weapon && side == 1)) continue;
        const auto grip = AnimatedGrip(pose, anchor, side);
        if (!grip) {
            if (now >= seen_[side] && now - seen_[side] <= kWithoutFingers) handles_[side] = before[side];
            continue;
        }
        seen_[side] = now;
        const auto palm = InModel(anchor, grip->position);
        if (!weapon) riding_[side] = palm;
        else if (!riding_[side] || core::Length(palm - *riding_[side]) > kOnBar) continue;
        handles_[side] = grip;
    }
}

void SayRide(core::Json& controls, unsigned camera, const std::optional<core::Vec3>& lever, const Handles& handles) {
    const auto place = [](core::Vec3 at) {
        char value[100];
        std::snprintf(value, sizeof value, "[%.9g,%.9g,%.9g]", at.x, at.y, at.z);
        return std::string(value);
    };
    controls.Add("board", false);
    if (camera == kTruckCamera) {
        controls.Add("truck", true);
        if (lever) controls.Raw("truck_handle", place(*lever));
    }
    if (camera != kMotorcycleCamera) return;
    controls.Add("motorcycle", true).Raw("left_handle", handles[0] ? place(handles[0]->position) : "null")
        .Raw("right_handle", handles[1] ? place(handles[1]->position) : "null");
}

void NoteBars(std::uint64_t now, const decima::BodyFrame& rider, const decima::ArmPoseSample& pose, const ArmAnchor& anchor,
              const Handles& handles, const ArmSampleTrial& trial) {
    constexpr std::uint64_t kSameRide = 1000;
    static std::optional<LocalBars> known;  // the arms are posed under one lock
    BarFrame frame{now, rider, LocalBikeBars(now, known), {}, {}, {}, {}, {}, anchor.eyes, anchor.back};
    known = frame.bars;  // after a missed reading the next one looks for the joints again
    const auto& current = trial.report().current;
    for (std::size_t side = 0; side < 2; ++side) {
        if (const auto& handle = handles[side]) {
            const auto thumb = core::Rotate(handle->orientation, {0, 0, -1});
            frame.palms[side] = InModel(anchor, handle->position);
            frame.thumbs[side] = anchor.right * thumb.x + anchor.up * thumb.y + anchor.back * thumb.z;
        }
        if (!current || !current->arms[side]) continue;
        frame.wrists[side] = current->arms[side]->ik.solved_wrist;
        frame.kept[side] = handles[side] && trial.on_bar(side);
        frame.off[side] = core::Length(*frame.wrists[side] - pose.joints[3 * side + 2].model);
    }
    const std::lock_guard lock(g_lock);
    if (frame.tick < g_ride.last || frame.tick - g_ride.last > kSameRide) g_ride = {};
    g_ride.last = frame.tick;
    ++g_ride.frames;
    if (frame.bars) g_ride.turned = std::max(g_ride.turned, std::abs(frame.bars->sample.angle));
    else ++g_ride.without_bar;
    for (std::size_t side = 0; side < 2; ++side) {
        if (!frame.kept[side]) continue;
        ++g_ride.kept[side];
        g_ride.off[side] = std::max(g_ride.off[side], frame.off[side]);
    }
    g_frames[g_count++ % kKept] = frame;
}

std::string BarFrames(std::uint64_t after) {
    const std::lock_guard lock(g_lock);
    auto number = std::max(after, g_count > kKept ? g_count - kKept : 0);
    const auto end = number >= g_count ? g_count : std::min<std::uint64_t>(g_count, number + kAnswered);
    std::string rows = "[";
    while (number < end) {
        const auto& frame = g_frames[number % kKept];
        if (rows.size() > 1) rows += ',';
        rows += Row(++number, frame);
    }
    return core::Json().Add("ok", true).Add("count", g_count).Raw("frames", rows + "]").Text();
}

std::string BarSummary() {
    const std::lock_guard lock(g_lock);
    if (!g_ride.frames) return "null";
    return core::Json().Add("frames", g_ride.frames).Add("frames_without_bar", g_ride.without_bar).Add("left_kept", g_ride.kept[0])
        .Add("right_kept", g_ride.kept[1]).Add("left_off_cm", g_ride.off[0] * 100.).Add("right_off_cm", g_ride.off[1] * 100.)
        .Add("bar_turned_deg", g_ride.turned * 57.29578).Text();
}

}  // namespace ds2
