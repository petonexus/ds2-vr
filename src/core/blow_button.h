// When the game's button for a blow, right B, may begin one. He wants a blow in the gesture alone, and nothing on B: with bare hands, with a
// gun and with a box in the hand (26 December 2026). The mod asks for some of its own blows with the same button, so that one has to pass.
// And so has the press that frees him from whatever has hold of him, which is a blow for the game too.
#pragma once

#include <atomic>
#include <cstdint>

namespace core {

class BlowButton {
public:
    // After the mod has last held the button itself: the game sees it a frame or two later. A fist that has its blow with no button lets
    // none of his through, so what counts is the press and not the punch.
    static constexpr std::uint64_t kToldMs = 200;

    void Tell(std::uint64_t now) { told_ = now; }
    void Forget() { told_ = 0; }
    // An escape is valid only while held. An offer, even one made this tick, never arms a later press.
    bool May(std::uint64_t now, bool chosen, bool clung = false) const { return chosen || clung || Since(told_, now, kToldMs); }

private:
    static bool Since(std::uint64_t at, std::uint64_t now, std::uint64_t most) { return at && now >= at && now - at <= most; }
    std::atomic<std::uint64_t> told_ = 0;  // two threads of the game, and that of the headset
};

}  // namespace core
