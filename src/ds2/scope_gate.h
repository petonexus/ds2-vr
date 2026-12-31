// Between the camera's thread and the headset's: the game's own scope, which narrows the lens of the game's first person, and the
// mod's, which stands in for it. Only while the mod's own circle covers the view may the pair of eyes go on with such a lens: what
// the game hangs before its camera then is made for one flat picture, and two eyes would see it in pieces.
#pragma once

#include <atomic>
#include <cstdint>

namespace ds2 {

class ScopeGate {
public:
    static constexpr std::uint64_t kEnterMs = 300;  // the game may narrow its lens before the first circle is drawn
    static constexpr std::uint64_t kLeaveMs = 400;  // and widens it again after the last
    static constexpr std::uint64_t kFreshMs = 100;
    static constexpr float kNarrow = .5f;           // of the first lens. Aiming with any other gun leaves more

    // The game's lens as a part of the first one, for each picture. Gives it back.
    float Lens(float part, std::uint64_t now) {
        if (part < kNarrow && scope_) {
            if (!Narrow(now)) since_ = now;
            narrow_ = now;
        }
        return part;
    }
    // Whether the gun in the hand has a scope of its own. No other lens, however narrow, is one.
    bool Carry(bool scope) { return scope_ = scope; }
    // A new head takes the lens that it finds as the first one. In the game's own scope it would take that for the wide one, and two
    // eyes would see the scope in pieces: it waits for the aim to end.
    static bool Begins(float lens, float last, bool scope) { return !scope || !(last > 0) || lens >= kNarrow * last; }
    void Open(std::uint64_t now) { open_ = now; }  // for each frame in which the mod's scope is open
    bool Showing(std::uint64_t now) const { return scope_ && Within(open_, now, kFreshMs); }
    bool Narrow(std::uint64_t now) const { return Within(narrow_, now, kFreshMs); }
    bool Allows(std::uint64_t now) const { return Within(open_, now, kLeaveMs) || !Narrow(now) || Within(since_, now, kEnterMs); }

private:
    static bool Within(std::uint64_t then, std::uint64_t now, std::uint64_t most) { return then && now >= then && now - then <= most; }
    std::atomic<std::uint64_t> narrow_ = 0, since_ = 0, open_ = 0;
    std::atomic<bool> scope_ = false;
};

inline ScopeGate g_scope_gate;

}  // namespace ds2
