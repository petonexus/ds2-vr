// A bounded camera trial. Its caller serializes access with the view observations.
#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <string_view>

#include "core/pose.h"
#include "ds2/pair_end.h"

namespace ds2 {

struct HeadRequest {
    core::Pose delta;
    std::uint64_t duration_ms;
};

struct HeadPacket {
    std::uint64_t id, tick;
    std::optional<core::Pose> pose;  // the neutral packet releases both components
    float turned = 0;                // degrees to the right, of the neutral view itself
    std::uint64_t serial = 0;        // names this head among those of the session, counting up
};

enum class HeadReply { Accepted, Stale, Expired };

std::optional<HeadRequest> ParseHeadPulse(std::string_view arguments);
std::optional<std::uint64_t> ParseHeadDuration(std::string_view arguments);
std::optional<HeadPacket> ParseHeadPacket(std::string_view arguments);
std::optional<std::uint64_t> ParseHeadId(std::string_view arguments);

class HeadPulse {
public:
    // How old the game's last frame may be while the head, its camera and the pair are kept. A slow game is no lost one: at 100 ms
    // a game under ten pictures a second let go of the head between any two of them, and the eyes never came up.
    static constexpr std::uint64_t kFreshnessMs = 500;

    void Start(const HeadRequest& request, std::uint64_t now);
    void Begin(std::uint64_t duration_ms, std::uint64_t now);
    HeadReply Submit(const HeadPacket& packet, std::uint64_t now);
    void End(std::uint64_t id, std::uint64_t now);
    void Cancel(std::string_view reason);
    // A changed lens ends the lease. Only its owner can ask whether the same camera is still in first person.
    void LostView(std::string_view reason);
    std::uintptr_t RetryCamera(std::uint64_t id, std::uint64_t now) const;
    bool Requested() const { return deadline_.load(std::memory_order_relaxed) != 0; }
    bool Active(std::uint64_t now);
    void Context(std::uintptr_t service, std::uint64_t now);
    bool Ready(std::uint64_t now);

    std::optional<core::Pose> Delta(std::uint64_t now) const;
    // The serial of the head that Delta gives now, when it gives that head as it came; 0 while it fades or returns.
    std::uint64_t Serial(std::uint64_t now) const;
    bool TrackedInContext(std::uint64_t now) const;
    // A sequence watermark for a stalled first resize. Never identifies a usable pose.
    std::uint64_t StalledSerial(std::uint64_t now, std::uint64_t route_age) const;
    // The camera goes on with the last head, which has lost its name. False as soon as it leaves that head for neutral.
    bool Fading(std::uint64_t now) const;
    bool SampleExpired(std::uint64_t now) const;
    float turned() const { return turned_; }  // of the last sample with a head
    std::uintptr_t service() const { return service_; }
    std::uint64_t id() const { return id_; }
    std::string_view reason() const { return reason_; }
    const CancelNote& ended() const { return ended_; }  // the last end, whatever the state has moved on to

private:
    struct Return {
        core::Pose from;
        std::uint64_t at;  // the pose is kept until then
    };
    struct Stream {
        std::optional<std::uint64_t> tick;
        std::optional<std::uint64_t> held_until;  // since the headset said that it lost the head
        std::uint64_t serial = 0, target_serial = 0;
        std::optional<core::Pose> target;
        std::optional<Return> returning;
        std::string_view end_reason;
    };

    void StartReturn(std::uint64_t at);
    void FinishStream(std::uint64_t at, std::string_view reason);
    std::optional<core::Pose> StreamPose(std::uint64_t now) const;

    std::optional<Stream> stream_;
    std::uint64_t lease_ms_ = 0;  // of a stream, counted again from each sample
    core::Pose delta_;
    float turned_ = 0;
    std::uint64_t id_ = 0, context_at_ = 0;
    std::atomic<std::uint64_t> deadline_ = 0;
    std::uintptr_t service_ = 0, retry_service_ = 0;
    std::string_view reason_ = "idle";
    CancelNote ended_;
};

}  // namespace ds2
