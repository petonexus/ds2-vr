// Two brief cards share the normal tutorial space. Between them, teach the next
// gesture on the actual watch and wheel. No input is captured by the lesson.
#pragma once

#include <cstdint>
#include <optional>

namespace core {

enum class WheelCue { Hidden, Look, Release, Directions, Center, Point, Confirm, Quick, DirectionsPage };

struct WheelMoment {
    bool safe = false;        // on foot, tracked, no combat or competing prompt
    bool free = false;        // both hands available for the first invitation
    bool wrist = false;
    bool ready = true;        // the right stick was centered with both hands open
    bool next_page = false;   // a wrist order page has priority over Actions
    WheelCue wheel = WheelCue::Hidden;
    bool chosen = false;      // accepted equipment, never a highlight or cancel
    bool disabled = false;
};

class WheelTutorial {
public:
    // Values in fit.json. Practice keeps guidance on the wrist without repeating
    // the initial invitation on every launch.
    static constexpr int kStart = 0, kPractice = 1, kShortcut = 2, kDone = 3;
    static constexpr unsigned kCalmMs = 2000, kInviteMs = 8000, kShortcutMs = 6500;

    WheelCue cue() const { return cue_; }
    bool card() const { return cue_ == WheelCue::Look || cue_ == WheelCue::Quick; }

    // The saved step also changes from the Guide, including while the game is paused.
    int Follow(int saved, const WheelMoment& frame, std::uint64_t now) {
        if (saved != stage_) Reset(saved);
        cue_ = WheelCue::Hidden;
        if (frame.disabled || stage_ == kDone) return Pause();
        if (stage_ < kShortcut && frame.chosen) Reset(kShortcut);
        if (stage_ == kStart && shown_ >= kInviteMs) Reset(kPractice);
        if (stage_ == kShortcut && shown_ >= kShortcutMs) Reset(kDone);
        if (!frame.safe || stage_ == kDone) return Pause();
        if (frame.wrist) {
            if (stage_ <= kPractice) {
                if (frame.wheel != WheelCue::Hidden) cue_ = frame.wheel;
                else if (!frame.ready) cue_ = WheelCue::Release;
                else cue_ = frame.next_page ? WheelCue::DirectionsPage : WheelCue::Directions;
                // A passing glance is easy to miss. Stop inviting once the wheel opens.
                if (stage_ == kStart && frame.wheel != WheelCue::Hidden) Reset(kPractice);
            }
            return Pause();
        }
        if (stage_ == kPractice || (stage_ == kStart && !frame.free)) return Pause();
        if (!last_ || now < *last_ || now - *last_ > kGapMs) calm_ = now;
        last_ = now;
        if (now - calm_ >= kCalmMs) cue_ = stage_ == kShortcut ? WheelCue::Quick : WheelCue::Look;
        return stage_;
    }

    // Only the headset submission callback earns reading time. Never charge
    // a loading gap or a higher priority overlay against a missed card.
    void Drew(std::uint64_t now) {
        if (!card()) return;
        if (drawn_ && now >= *drawn_ && now - *drawn_ <= kGapMs) shown_ += now - *drawn_;
        drawn_ = now;
    }

private:
    static constexpr unsigned kGapMs = 250;
    int Pause() {
        last_.reset();
        drawn_.reset();
        return stage_;
    }
    void Reset(int stage) {
        stage_ = stage;
        shown_ = 0;
        Pause();
    }
    int stage_ = kStart;
    WheelCue cue_ = WheelCue::Hidden;
    std::optional<std::uint64_t> last_, drawn_;
    std::uint64_t calm_ = 0, shown_ = 0;
};

}  // namespace core
