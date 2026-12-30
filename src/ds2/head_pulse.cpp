#include "ds2/head_pulse.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <numbers>

namespace ds2 {
namespace {

template <class Number>
bool NextNumber(std::string_view& text, Number& number) {
    const auto first = text.find_first_not_of(' ');
    if (first == std::string_view::npos) return false;
    text.remove_prefix(first);
    const auto split = text.find(' ');
    auto token = text.substr(0, split);
    text.remove_prefix(token.size());
    if (token.starts_with('+')) {
        token.remove_prefix(1);
        if (token.starts_with('-') || token.starts_with('+')) return false;
    }
    if (token.empty()) return false;
    const auto result = std::from_chars(token.data(), token.data() + token.size(), number);
    return result.ec == std::errc{} && result.ptr == token.data() + token.size();
}

constexpr std::uint64_t kPacketAgeMs = 150, kReturnMs = 100;
// Without a new head the camera keeps the last one, unnamed: until the age where the lease's other checks give up as well, or for a
// short while after the headset said that it lost the head. Only then, with the pair over, it returns to neutral. A pair drawn on the
// way there is hung at the last head and shows the world aside, also long after: the thread that sends the heads shows the pictures.
constexpr std::uint64_t kSilenceMs = HeadPulse::kFreshnessMs, kLostMs = 100;
constexpr double kLean = 0.5;  // horizontal movement in metres, independent of bending the knees
constexpr float kBend = 1.25f, kRise = 0.5f;

// A reader may have sampled the clock before another thread published a newer pose or context.
// Only accepted samples get this treatment. Submit still rejects any packet from the future.
std::uint64_t Age(std::uint64_t now, std::uint64_t at) { return now >= at ? now - at : 0; }

bool AtEnd(std::string_view value) { return value.find_first_not_of(' ') == std::string_view::npos; }

std::optional<core::Quat> PacketRotation(core::Quat q) {
    const float norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (!std::isfinite(norm) || std::abs(norm - 1) > 0.001f) return {};
    const float scale = (q.w < 0 ? -1.f : 1.f) / std::sqrt(norm);
    return core::Quat{q.x * scale, q.y * scale, q.z * scale, q.w * scale};
}

std::optional<core::Pose> Fade(const core::Pose& from, std::uint64_t elapsed) {
    if (elapsed >= kReturnMs) return {};
    const float amount = static_cast<float>(elapsed) / kReturnMs;
    const float left = 1 - amount;
    const auto& rotation = from.orientation;
    const core::Quat q{rotation.x * left, rotation.y * left, rotation.z * left, rotation.w * left + amount};
    const float scale = 1 / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return core::Pose{{q.x * scale, q.y * scale, q.z * scale, q.w * scale}, from.position * left};
}

bool HasMotion(const core::Pose& pose) {
    const auto& q = pose.orientation;
    return core::Length({q.x, q.y, q.z}) >= 1e-7f || core::Length(pose.position) >= 1e-7f;
}

}  // namespace

std::optional<HeadRequest> ParseHeadPulse(std::string_view arguments) {
    std::array<float, 6> values{};
    for (float& value : values) {
        if (!NextNumber(arguments, value) || !std::isfinite(value)) return {};
    }
    std::uint64_t duration = 0;
    if (!NextNumber(arguments, duration) || duration < 100 || duration > 2000 ||
        !AtEnd(arguments)) return {};

    const auto [yaw, pitch, roll, right, up, forward] = values;
    const core::Vec3 offset{right, up, -forward};
    if (std::abs(yaw) > 5 || std::abs(pitch) > 5 || std::abs(roll) > 5 || core::Length(offset) > 0.05f) return {};
    constexpr float to_half_radians = std::numbers::pi_v<float> / 360;
    const core::Quat yaw_q{0, std::sin(-yaw * to_half_radians), 0, std::cos(yaw * to_half_radians)};
    const core::Quat pitch_q{std::sin(pitch * to_half_radians), 0, 0, std::cos(pitch * to_half_radians)};
    const core::Quat roll_q{0, 0, std::sin(roll * to_half_radians), std::cos(roll * to_half_radians)};
    const core::Quat q = core::Multiply(core::Multiply(yaw_q, pitch_q), roll_q);
    if (std::atan2(core::Length({q.x, q.y, q.z}), q.w) > 5 * to_half_radians + 1e-7f) return {};
    return HeadRequest{{q, offset}, duration};
}

std::optional<std::uint64_t> ParseHeadDuration(std::string_view arguments) {
    std::uint64_t duration = 0;
    if (!NextNumber(arguments, duration) || !AtEnd(arguments) || duration < 100 || duration > 120000) return {};
    return duration;
}

std::optional<std::uint64_t> ParseHeadId(std::string_view arguments) {
    std::uint64_t id = 0;
    if (!NextNumber(arguments, id) || !id || !AtEnd(arguments)) return {};
    return id;
}

std::optional<HeadPacket> ParseHeadPacket(std::string_view arguments) {
    HeadPacket packet{};
    if (!NextNumber(arguments, packet.id) || !packet.id || !NextNumber(arguments, packet.tick) ||
        !NextNumber(arguments, packet.serial) || !packet.serial) return {};
    const auto first = arguments.find_first_not_of(' ');
    if (first == std::string_view::npos) return {};
    arguments.remove_prefix(first);
    if (arguments.starts_with("neutral") && AtEnd(arguments.substr(7))) return packet;
    core::Quat q{};
    if (!NextNumber(arguments, q.x) || !NextNumber(arguments, q.y) || !NextNumber(arguments, q.z) ||
        !NextNumber(arguments, q.w)) return {};
    const auto rotation = PacketRotation(q);
    if (!rotation) return {};

    core::Vec3 position{};
    if (!AtEnd(arguments)) {
        if (!NextNumber(arguments, position.x) || !NextNumber(arguments, position.y) ||
            !NextNumber(arguments, position.z)) return {};
        if (!AtEnd(arguments) && (!NextNumber(arguments, packet.turned) || !(std::abs(packet.turned) <= 180) ||
                                  !AtEnd(arguments))) return {};
        const double reach = std::hypot(static_cast<double>(position.x), static_cast<double>(position.z));
        if (!std::isfinite(reach) || !std::isfinite(position.y)) return {};
        position.y = std::clamp(position.y, -kBend, kRise);
        if (reach > kLean) {
            const double scale = kLean / reach;
            position.x = static_cast<float>(position.x * scale);
            position.z = static_cast<float>(position.z * scale);
        }
    }
    packet.pose = core::Pose{*rotation, position};
    return packet;
}

void HeadPulse::Start(const HeadRequest& request, std::uint64_t now) {
    ++id_;
    stream_.reset();
    delta_ = request.delta;
    turned_ = 0;
    deadline_ = now + request.duration_ms;
    service_ = retry_service_ = 0;
    reason_ = "waiting for the game frame";
}

void HeadPulse::Begin(std::uint64_t duration_ms, std::uint64_t now) {
    Start({{}, duration_ms}, now);
    stream_.emplace();
    lease_ms_ = duration_ms;
}

std::optional<core::Pose> HeadPulse::StreamPose(std::uint64_t now) const {
    const auto& stream = *stream_;
    if (stream.returning) return Fade(stream.returning->from, Age(now, stream.returning->at));
    if (!stream.target) return {};
    return Fade(*stream.target, Age(now, *stream.tick + kSilenceMs));
}

void HeadPulse::StartReturn(std::uint64_t at) {
    auto& stream = *stream_;
    const auto current = StreamPose(at);
    if (current && HasMotion(*current)) {
        stream.returning = Return{*current, at};
    } else {
        stream.returning.reset();
    }
    stream.target.reset();
    stream.held_until.reset();
}

void HeadPulse::FinishStream(std::uint64_t at, std::string_view reason) {
    StartReturn(at);
    stream_->end_reason = reason;
    if (!stream_->returning) Cancel(reason);
    else reason_ = "returning to neutral";
}

HeadReply HeadPulse::Submit(const HeadPacket& packet, std::uint64_t now) {
    if (!Active(now) || !stream_ || !stream_->end_reason.empty() || packet.id != id_) return HeadReply::Expired;
    auto& stream = *stream_;
    // Two heads of the headset may share a tick, which moves in steps of 16 ms: their serials tell them apart.
    if (packet.tick > now || now - packet.tick >= kPacketAgeMs ||
        (stream.tick && (packet.tick < *stream.tick || packet.serial <= stream.serial))) {
        return HeadReply::Stale;
    }
    stream.serial = packet.serial;
    if (packet.pose) {
        stream.held_until.reset();
        stream.target = packet.pose;
        stream.target_serial = packet.serial;
        turned_ = packet.turned;
        stream.returning.reset();
    } else if (stream.target) {
        const auto until = std::min(packet.tick + kLostMs, *stream.tick + kSilenceMs);
        if (HasMotion(*stream.target)) stream.returning = Return{*stream.target, until};
        stream.target.reset();
        stream.held_until = until;
    }
    stream.tick = packet.tick;
    deadline_ = now + lease_ms_;
    return HeadReply::Accepted;
}

void HeadPulse::End(std::uint64_t id, std::uint64_t now) {
    if (id != id_ || !Active(now) || !stream_ || !stream_->end_reason.empty()) return;
    deadline_ = now;
    FinishStream(now, "ended");
}

std::optional<core::Pose> HeadPulse::Delta(std::uint64_t now) const {
    if (!Requested()) return {};
    if (!stream_) return delta_;
    const auto pose = StreamPose(now);
    return pose && HasMotion(*pose) ? pose : std::nullopt;
}

bool HeadPulse::SampleExpired(std::uint64_t now) const {
    return stream_ && stream_->target && Age(now, *stream_->tick) >= kPacketAgeMs;
}

bool HeadPulse::Fading(std::uint64_t now) const {
    if (!Requested() || !stream_) return false;
    if (stream_->held_until) return now < *stream_->held_until;
    return SampleExpired(now) && Age(now, *stream_->tick) < kSilenceMs;
}

std::uint64_t HeadPulse::Serial(std::uint64_t now) const {
    if (!Requested() || !stream_ || stream_->returning || !stream_->target || SampleExpired(now)) return 0;
    return stream_->target_serial;
}

bool HeadPulse::TrackedInContext(std::uint64_t now) const {
    const auto deadline = deadline_.load(std::memory_order_relaxed);
    return deadline > now && service_ && Age(now, context_at_) <= kFreshnessMs && Serial(now) != 0;
}

std::uint64_t HeadPulse::StalledSerial(std::uint64_t now, std::uint64_t route_age) const {
    if (deadline_.load(std::memory_order_relaxed) <= now || !service_ || Age(now, context_at_) > kFreshnessMs ||
        !SampleExpired(now) || stream_->returning || !stream_->end_reason.empty()) return 0;
    // Tracking must still have been valid at the last verified view, or have advanced since then.
    if (route_age > now || Age(now - route_age, *stream_->tick) >= kPacketAgeMs) return 0;
    return stream_->target_serial;
}

void HeadPulse::Cancel(std::string_view reason) {
    ended_.Set(reason);
    deadline_ = 0;
    stream_.reset();
    service_ = retry_service_ = 0;
    reason_ = reason;
}

void HeadPulse::LostView(std::string_view reason) {
    const auto camera = stream_ && stream_->target && stream_->end_reason.empty() ? service_ : 0;
    Cancel(reason);
    retry_service_ = camera;
}

std::uintptr_t HeadPulse::RetryCamera(std::uint64_t id, std::uint64_t now) const {
    return id == id_ && now >= context_at_ && now - context_at_ <= kFreshnessMs ? retry_service_ : 0;
}

bool HeadPulse::Active(std::uint64_t now) {
    const auto deadline = deadline_.load(std::memory_order_relaxed);
    if (deadline && now >= deadline) {
        if (!stream_) Cancel("expired");
        else if (stream_->end_reason.empty()) FinishStream(deadline, "expired");
        if (stream_ && !StreamPose(now)) Cancel(stream_->end_reason);
    }
    return Requested();
}

void HeadPulse::Context(std::uintptr_t service, std::uint64_t now) {
    if (!Active(now)) return;
    if (!service || (service_ && service_ != service)) {
        Cancel("first person or exploration context changed");
        return;
    }
    service_ = service;
    context_at_ = now;
    if (!stream_ || stream_->end_reason.empty()) reason_ = "armed";
}

bool HeadPulse::Ready(std::uint64_t now) {
    if (!Active(now) || !service_) return false;
    if (Age(now, context_at_) <= kFreshnessMs) return true;
    Cancel("the game frame sample became stale");
    return false;
}

}  // namespace ds2
