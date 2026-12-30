#include "decima/render_settings_lease.h"

namespace decima {
namespace {

constexpr std::array kFields{RenderSetting::Antialiasing, RenderSetting::Scale, RenderSetting::SecondViewMode};

RenderSettings WithField(RenderSettings settings, RenderSetting field, const RenderSettings& from) noexcept {
    switch (field) {
    case RenderSetting::Antialiasing: settings.antialiasing = from.antialiasing; break;
    case RenderSetting::Scale: settings.scale = from.scale; break;
    case RenderSetting::SecondViewMode: settings.modes[1] = from.modes[1]; break;
    }
    return settings;
}

}  // namespace

bool RenderSettingsLease::Begin(const RenderSettingsSnapshot& approved, std::uint64_t now,
                                std::uint64_t until, bool exploration, bool dlss, float scale) {
    const std::lock_guard lock(mutex_);
    const auto stereo = StereoRenderSettings(approved.settings, dlss, scale);
    if (state_ == RenderLeaseState::Active || state_ == RenderLeaseState::RestorePending || !exploration || now >= until ||
        !access_.read || !access_.exchange || !approved.target.renderer || !approved.target.modes || !approved.target.lifetime ||
        !stereo) return false;
    if (access_.read(access_.context) != approved) return false;

    target_ = approved.target;
    baseline_ = approved.settings;
    stereo_ = *stereo;
    ownership_lost_ = false;
    owned_.reset();
    state_ = RenderLeaseState::Idle;
    auto expected = approved;
    for (std::size_t i = 0; i < kFields.size(); ++i) {
        const auto replacement = WithField(expected.settings, kFields[i], stereo_);
        if (replacement == expected.settings) continue;
        const auto exchange = access_.exchange(access_.context, expected, kFields[i], replacement);
        if (exchange.wrote) owned_.set(i);
        if (!exchange.wrote || exchange.state != RenderExchangeState::Verified) {
            if (exchange.state == RenderExchangeState::TargetChanged) {
                LoseTarget();
            } else if (owned_.any()) {
                ownership_lost_ = exchange.state == RenderExchangeState::Changed;
                state_ = RenderLeaseState::RestorePending;
                RestoreLocked();
            }
            return false;
        }
        expected.settings = replacement;
    }
    if (const auto current = access_.read(access_.context)) {
        if (!CheckTarget(*current)) return false;
        if (current->settings == stereo_) {
            until_ = until;
            state_ = RenderLeaseState::Active;
            return true;
        }
        Reconcile(current->settings);
    }
    state_ = RenderLeaseState::RestorePending;
    RestoreLocked();
    return false;
}

RenderLeaseState RenderSettingsLease::LoseTarget() {
    owned_.reset();
    state_ = RenderLeaseState::TargetLost;
    return state_;
}

bool RenderSettingsLease::CheckTarget(const RenderSettingsSnapshot& snapshot) {
    if (snapshot.target == target_) return true;
    LoseTarget();
    return false;
}

void RenderSettingsLease::Reconcile(const RenderSettings& live) {
    auto expected = baseline_;
    for (std::size_t i = 0; i < kFields.size(); ++i) {
        if (!owned_.test(i)) continue;
        expected = WithField(expected, kFields[i], stereo_);
        if (WithField(live, kFields[i], stereo_) != live) owned_.reset(i);
    }
    ownership_lost_ = ownership_lost_ || live != expected;
}

RenderLeaseState RenderSettingsLease::RestoreLocked() {
    if (state_ != RenderLeaseState::Active && state_ != RenderLeaseState::RestorePending) return state_;
    state_ = RenderLeaseState::RestorePending;
    for (std::size_t i = kFields.size(); i-- > 0;) {
        if (!owned_.test(i)) continue;
        const auto current = access_.read(access_.context);
        if (!current || !CheckTarget(*current)) return state_;
        Reconcile(current->settings);
        if (!owned_.test(i)) continue;
        const auto replacement = WithField(current->settings, kFields[i], baseline_);
        const auto exchange = access_.exchange(access_.context, *current, kFields[i], replacement);
        if (exchange.state == RenderExchangeState::TargetChanged) return LoseTarget();
        if (exchange.wrote) owned_.reset(i);
        if (exchange.state == RenderExchangeState::Changed) ownership_lost_ = true;
    }
    const auto confirmed = access_.read(access_.context);
    if (!confirmed || !CheckTarget(*confirmed)) return state_;
    Reconcile(confirmed->settings);
    if (owned_.none()) state_ = ownership_lost_ ? RenderLeaseState::OwnershipLost : RenderLeaseState::Restored;
    return state_;
}

bool RenderSettingsLease::TakeAgain(RenderSettingsSnapshot live) {
    std::bitset<3> back;
    auto whole = live.settings;
    for (std::size_t i = 0; i < kFields.size(); ++i) {
        if (!owned_.test(i) || WithField(live.settings, kFields[i], baseline_) != live.settings) continue;
        back.set(i);
        whole = WithField(whole, kFields[i], stereo_);
    }
    if (whole != stereo_) return false;
    for (std::size_t i = 0; i < kFields.size(); ++i) {
        const auto replacement = WithField(live.settings, kFields[i], stereo_);
        if (!back.test(i) || replacement == live.settings) continue;
        const auto exchange = access_.exchange(access_.context, live, kFields[i], replacement);
        if (exchange.state == RenderExchangeState::TargetChanged) LoseTarget();
        if (!exchange.wrote || exchange.state != RenderExchangeState::Verified) return false;
        live.settings = replacement;
    }
    return true;
}

RenderLeaseState RenderSettingsLease::Tick(std::uint64_t now, bool exploration) {
    const std::lock_guard lock(mutex_);
    if (state_ == RenderLeaseState::Active && exploration && now < until_) {
        if (const auto current = access_.read(access_.context)) {
            if (!CheckTarget(*current)) return state_;
            if (current->settings == stereo_ || TakeAgain(*current) || state_ != RenderLeaseState::Active) return state_;
        }
    }
    return RestoreLocked();
}

RenderLeaseState RenderSettingsLease::Rescale(float scale) {
    const std::lock_guard lock(mutex_);
    if (state_ != RenderLeaseState::Active || !UsesDlss(stereo_) || scale == stereo_.scale || !(scale >= 0.5f && scale <= 1.0f)) return state_;
    if (ScaledPico(baseline_) && scale > kStandardEyeScale) return state_;
    auto next = stereo_;
    next.scale = scale;
    const auto exchange = access_.exchange(access_.context, {target_, stereo_}, RenderSetting::Scale, next);
    if (exchange.state == RenderExchangeState::TargetChanged) return LoseTarget();
    if (exchange.wrote) {
        owned_.set(static_cast<std::size_t>(RenderSetting::Scale), scale != baseline_.scale);  // at the game's own there is nothing to give back
        stereo_ = next;
    }
    return exchange.state == RenderExchangeState::Verified ? state_ : RestoreLocked();
}

RenderLeaseState RenderSettingsLease::Release() {
    const std::lock_guard lock(mutex_);
    return RestoreLocked();
}

RenderLeaseState RenderSettingsLease::AbandonTarget() {
    const std::lock_guard lock(mutex_);
    if (state_ == RenderLeaseState::Active || state_ == RenderLeaseState::RestorePending) return LoseTarget();
    return state_;
}

RenderLeaseState RenderSettingsLease::State() const {
    const std::lock_guard lock(mutex_);
    return state_;
}

}  // namespace decima
