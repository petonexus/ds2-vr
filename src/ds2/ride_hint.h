#pragma once

#include <cstdint>
#include <optional>

#include "decima/ride_offer.h"
#include "decima/rope_release.h"
#include "decima/zipline.h"

namespace ds2 {

class RideHint {
public:
    // Up to 25 Hz, and only during ordinary first-person exploration on foot.
    // Require the same owner-selected ticket and target twice before showing X.
    // The original HUD always takes precedence. While the game has a prompt of its own to draw (`coming`), wait for it, and
    // for the next one when it goes. If it never comes into view, show the X after all.
    static constexpr std::uint64_t kNativeFirstMs = 600;
    template <class Read>
    decima::RideAction Follow(const void* player, std::uint64_t now, bool native, Read read, bool pressed = false,
                              bool coming = false) {
        const auto action = Confirm(player, now, native, read, pressed);
        if (action == decima::RideAction::None || now < alone_since_) alone_since_ = now;
        return coming && now - alone_since_ < kNativeFirstMs ? decima::RideAction::None : action;
    }
    decima::RideAction source() const { return previous_.action; }
    decima::RideAction offered() const { return confirmed_; }  // what X does now, also while the game shows its own prompt
    std::uint64_t truck_target() const { return confirmed_ == decima::RideAction::Truck ? previous_.target : 0; }
    std::optional<unsigned> disabled_reason() const { return previous_.disabled_reason; }
    bool cargo_denied() const { return cargo_denied_; }
    // The game asks for a cut-in as the player gets on it.
    static bool HasCutIn(const decima::RideOffer& offer) {
        using enum decima::RideAction;
        return (offer.action == Board || offer.action == Truck || offer.action == Motorcycle) && offer.ticket && offer.target;
    }
    // The vehicle that a press gets on now. The game rewrites its records, so a look can miss: then the offer of the last look
    // counts, for a tenth of a second. The cut-in itself is checked against the vehicle that he got on.
    std::uint64_t CutInTarget(const void* player, std::uint64_t now, const decima::RideOffer& selected) const {
        if (!player) return 0;
        if (HasCutIn(selected)) return selected.target;
        return selected.action == decima::RideAction::Unavailable && player == player_ && now >= sampled_ && now - sampled_ <= 100 &&
               HasCutIn(previous_) ? previous_.target : 0;
    }

private:
    template <class Read>
    decima::RideAction Confirm(const void* player, std::uint64_t now, bool native, Read read, bool pressed) {
        using enum decima::RideAction;
        // Pressing X consumes a tap. A hold may continue only on a ticket
        // confirmed before the press. Never transfer the press to a new site.
        const bool hold = confirmed_ == Terminal || confirmed_ == Construction;
        if (pressed && (!hold || player != player_ || now < sampled_ || now - sampled_ > 100)) player = nullptr;
        if (!player || player != player_ || now < sampled_ || now - sampled_ > 100) {
            player_ = player;
            confirmed_ = None;
            previous_ = {};
            cargo_denied_ = false;
            if (!player) return None;
        } else if (now - sampled_ < 40) return native ? None : confirmed_;
        sampled_ = now;
        const auto sample = read(player);
        const bool entry = sample.action == Truck || sample.action == Motorcycle || sample.action == Terminal ||
                           sample.action == TerminalTap || sample.action == Construction || sample.action == ConstructionTap ||
                           sample.action == LadderTap;
        confirmed_ = entry && sample.ticket && sample.target && sample == previous_ ? sample.action : None;
        cargo_denied_ = sample.action == Disabled && sample.cargo_denial && sample == previous_;
        previous_ = pressed && confirmed_ == None ? decima::RideOffer{} : sample;
        return native ? None : confirmed_;
    }

    const void* player_ = nullptr;
    std::uint64_t sampled_ = 0, alone_since_ = 0;  // since when the X would show and the game shows nothing
    decima::RideOffer previous_{};
    decima::RideAction confirmed_ = decima::RideAction::None;
    bool cargo_denied_ = false;
};

// Taking the vehicle beside him apart. The game rewrites its record, so a look can miss: the last answer counts for a moment.
class ApartHint {
public:
    static constexpr std::uint64_t kLookMs = 40, kKeepMs = 200;
    template <class Read>
    std::optional<decima::TakeApart> Follow(const void* player, std::uint64_t now, Read read) {
        if (!player || player != player_ || now < looked_) {
            *this = {};
            player_ = player;
            if (!player) return {};
        } else if (now - looked_ < kLookMs) return offer_;
        looked_ = now;
        if (const auto offer = read(player)) offer_ = offer, seen_ = now;
        else if (now - seen_ > kKeepMs) offer_.reset();
        return offer_;
    }

private:
    const void* player_ = nullptr;
    std::uint64_t looked_ = 0, seen_ = 0;
    std::optional<decima::TakeApart> offer_;
};

// The camera of the last update on foot. The game can get him on in the very frame of the press, before its camera runs again
// (S046 / 024: the cut-in came 31 ms after it), so what the press starts from is what was there before it.
template <class View>
class ViewOnFoot {
public:
    static constexpr std::uint64_t kBeforeMs = 150;  // three frames of a slow game
    struct Seen {
        const void* mode = nullptr;
        View view{};
        std::uint64_t at = 0;
    };
    void Keep(const void* mode, const View& view, std::uint64_t now) { seen_ = Seen{mode, view, now}; }
    void Drop() { seen_.reset(); }
    const Seen* Before(const void* player, std::uint64_t press) const {
        return seen_ && player && seen_->view.player == player && press >= seen_->at && press - seen_->at <= kBeforeMs ? &*seen_ : nullptr;
    }

private:
    std::optional<Seen> seen_;
};

// How to let go of a rope, for as long as the player holds one. The game's own prompt comes first, as with the X above.
class RopeHint {
public:
    // `read` says whether a tap of X lets go now. Two readings have to agree, so passing states show nothing.
    template <class Read>
    bool Follow(const void* player, std::uint64_t now, bool native, bool coming, bool pressed, Read read) {
        if (!player || player != player_ || now < sampled_ || now - sampled_ > 100) {
            *this = {};
            player_ = player;
            sampled_ = now;
            held_ = player && read(player);
        } else if (now - sampled_ >= 40) {
            sampled_ = now;
            const bool held = read(player);
            shown_ = held && held_;
            held_ = held;
        }
        if (pressed) shown_ = held_ = false;  // the tap may have let go: ask again
        if (!shown_ || native) alone_since_ = now;
        return shown_ && !native && (!coming || now - alone_since_ >= RideHint::kNativeFirstMs);
    }

private:
    const void* player_ = nullptr;
    std::uint64_t sampled_ = 0, alone_since_ = 0;
    bool held_ = false, shown_ = false;
};

// Shows only a live native confirmation choice. Dismiss until the choice changes or the gate closes.
class ZiplineHint {
public:
    template <class Read>
    std::optional<decima::ZiplineChoice> Follow(const void* player, std::uint64_t now, bool choose, Read read) {
        if (!player) {
            *this = {};
            return {};
        }
        const bool reset = player != player_ || now < sampled_;
        if (reset || now - sampled_ >= 40) {
            const auto next = read(player);
            if (reset || !choice_ || !next || next->target_id != choice_->target_id) press_ = Press::WaitForRelease;
            player_ = player;
            sampled_ = now;
            choice_ = next;
        }
        if (!choice_ || !choice_->active || !choice_->source || !choice_->listed || !choice_->gate ||
            !choice_->target_id || !choice_->selected || choice_->selected > choice_->count) {
            press_ = Press::WaitForRelease;
            return {};
        }
        // These are the raw buttons. A press carried onto the line cannot confirm a destination.
        if (!choose && press_ == Press::WaitForRelease) press_ = Press::Ready;
        if (choose && press_ == Press::Ready) press_ = Press::Dismissed;
        return press_ == Press::Dismissed ? std::nullopt : choice_;
    }

private:
    enum class Press { WaitForRelease, Ready, Dismissed };
    const void* player_ = nullptr;
    std::uint64_t sampled_ = 0;
    std::optional<decima::ZiplineChoice> choice_;
    Press press_ = Press::WaitForRelease;
};

}  // namespace ds2
