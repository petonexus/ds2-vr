#pragma once

#include <bitset>
#include <mutex>

#include "decima/render_settings.h"

namespace decima {

struct RenderSettingsTarget {
    const void* renderer;
    const void* modes;
    std::uint64_t lifetime;
    bool operator==(const RenderSettingsTarget&) const = default;
};

struct RenderSettingsSnapshot {
    RenderSettingsTarget target;
    RenderSettings settings;
    bool operator==(const RenderSettingsSnapshot&) const = default;
};

enum class RenderSetting { Antialiasing, Scale, SecondViewMode };
enum class RenderExchangeState { Verified, Changed, TargetChanged, Unavailable };
struct RenderExchange {
    bool wrote;
    RenderExchangeState state;
};

// The host must keep the target alive for the operation, with a new lifetime ID on replacement even at the same address.
// Exchange conditionally stores only the selected field. Validate the complete expected snapshot and target inside the
// operation. Changed means a value differed on the same target. TargetChanged means the target identity differed.
// Unavailable means the operation or its readback could not be confirmed. A completed store must report wrote=true
// even if its readback fails. Callbacks cannot reenter the lease.
struct RenderSettingsAccess {
    void* context;
    std::optional<RenderSettingsSnapshot> (*read)(void*) noexcept;
    RenderExchange (*exchange)(void*, const RenderSettingsSnapshot& expected, RenderSetting field,
                               const RenderSettings& replacement) noexcept;
};

enum class RenderLeaseState { Idle, Active, Restored, OwnershipLost, TargetLost, RestorePending };

// The host calls Begin only after explicit approval of a verified preflight snapshot. The host owns the clock and
// context checks. Tick and Release run at the same validated boundary as Begin. The host calls Release before it leaves
// that boundary for the last time. RestorePending requires another cleanup attempt. Destruction does not perform I/O.
class RenderSettingsLease {
public:
    explicit RenderSettingsLease(RenderSettingsAccess access) : access_(access) {}

    // With `dlss` the pair is drawn at `scale` of the full size (StereoRenderSettings).
    bool Begin(const RenderSettingsSnapshot& approved, std::uint64_t now, std::uint64_t until, bool exploration,
               bool dlss = false, float scale = 1.0f);
    // Holds the pair's settings. Where the game wrote its own values of before back, and nothing else, they are taken again: its layout
    // of the views does that (hook map, 0x6B49F0), most likely what took the pairs of a scene at three of its cuts (S040).
    // Any other value ends the lease.
    RenderLeaseState Tick(std::uint64_t now, bool exploration);
    // Another scale for a pair that goes through DLSS, from the game's next frame on. Any other pair, and a scale DLSS cannot take, stays.
    RenderLeaseState Rescale(float scale);
    RenderLeaseState Release();
    RenderLeaseState AbandonTarget();
    RenderLeaseState State() const;

private:
    RenderLeaseState RestoreLocked();
    RenderLeaseState LoseTarget();
    bool CheckTarget(const RenderSettingsSnapshot& snapshot);
    void Reconcile(const RenderSettings& live);
    bool TakeAgain(RenderSettingsSnapshot live);

    const RenderSettingsAccess access_;
    mutable std::mutex mutex_;
    RenderSettingsTarget target_{};
    RenderSettings baseline_{}, stereo_{};
    std::uint64_t until_ = 0;
    std::bitset<3> owned_;
    bool ownership_lost_ = false;
    RenderLeaseState state_ = RenderLeaseState::Idle;
};

}  // namespace decima
