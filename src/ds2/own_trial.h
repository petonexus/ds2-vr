// Whether an error that ended the headset's session is the fault of the frames that the mod makes itself.
#pragma once

#include <cstdint>

namespace ds2 {

class OwnFramesTrial {
public:
    static constexpr std::uint64_t kProven = 5000;  // milliseconds that they have been in the headset without an error
    static constexpr int kMost = 2;                 // errors before that, one after the other

    // Before each opening of a session. Errors in a row are still counted.
    void Open() { shown_ = made_ = 0; }
    // After each picture in the headset. Those that the mod made count from their first one on: a menu needs none.
    void Shown(bool made, std::uint64_t now) {
        if (!shown_) shown_ = now;
        if (made && !made_) made_ = now;
        if (made_ && now - made_ >= kProven) early_ = 0;
    }
    // After an error. True: the session opens again with them. They worked, so the headset or its program had the fault, or it is
    // their first error soon after the start.
    bool Again(std::uint64_t now) {
        const auto since = made_ ? made_ : shown_;
        Open();
        return (since && now - since >= kProven) || ++early_ < kMost;
    }

private:
    std::uint64_t shown_ = 0, made_ = 0;  // when the first came, 0: not yet
    int early_ = 0;
};

}  // namespace ds2
