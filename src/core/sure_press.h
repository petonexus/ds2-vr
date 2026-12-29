// A button that the game can miss, such as the one for the menu: it takes none while a menu still moves, or while its camera
// goes into first person. The press is repeated until it has an effect.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace core {

class SurePress {
public:
    // A menu that is open takes 0.6 s to show what a press did. From the world the game's own opening takes far longer: 1.33 to
    // 1.52 s in the headset over twelve openings (run S007), all of them by the first press. A repeat before that
    // falls into the opening.
    static constexpr std::uint64_t kEffectMs = 900, kOpeningMs = 1800, kHoldMs = 200;
    static constexpr int kRepeats = 2, kOpeningRepeats = 1;  // the player looks at a flat picture of the world meanwhile

    // Once per frame. `down` is the player's button, and `seen` what it changes, in any words. `opening`: the press is to open a
    // menu over the world. True while the game should see the button down.
    bool Follow(bool down, std::string_view seen, std::uint64_t now, bool opening = false) {
        if (down && !down_) {
            before_ = seen;
            at_ = now;
            effect_ = opening ? kOpeningMs : kEffectMs;
            left_ = opening ? kOpeningRepeats : kRepeats;
        }
        down_ = down;
        if (left_ && seen != before_) left_ = 0;
        if (left_ && !down && now - at_ >= effect_) {
            at_ = now;
            --left_;
            until_ = now + kHoldMs;
        }
        return down || now < until_;
    }
    // The game was told to open a menu over the world, and it has neither shown one nor had the time to.
    bool opens() const { return left_ && effect_ == kOpeningMs; }
    // The press that was made is the only one.
    void Once() { left_ = 0; }

private:
    std::string before_;
    std::uint64_t at_ = 0, until_ = 0, effect_ = kEffectMs;
    int left_ = 0;
    bool down_ = false;
};

// The menu button of the headset, short or held. A held one is reported at its second, so it needs no end.
class HeldPress {
public:
    static constexpr std::uint64_t kLongMs = 1000;
    enum class Kind : std::uint8_t { None, Short, Long };

    // Once per frame, with the player's button. Each press is reported once.
    Kind Follow(bool down, std::uint64_t now) {
        if (down && !down_) since_ = now, long_ = false;
        const bool ends = down_ && !down;
        // The frame that sees a hold end counts too, so a late frame cannot turn a long hold into a short press.
        const bool held = (down || down_) && !long_ && now - since_ >= kLongMs;
        down_ = down;
        if (held) return long_ = true, Kind::Long;
        return ends && !long_ ? Kind::Short : Kind::None;
    }
    // The press of now ends as none.
    void Forget() { down_ = false; }

private:
    std::uint64_t since_ = 0;
    bool down_ = false, long_ = false;
};

// A button that the headset loses while it is held, which it gives as one that is up. For a moment it is as it was, and nothing is to be
// decided of it meanwhile. One that stays lost was not let go by the hand, so its press is nobody's, and only one that was seen up begins
// another (R41-57 of the review of 26 December 2026).
class KnownButton {
public:
    static constexpr std::uint64_t kLostMs = 100;
    struct Now {
        bool down = false;
        bool waits = false;  // held as far as anybody knows
        bool gone = false;   // true in one call: the press is over, and nobody let go
    };

    // Once per frame. `lost`: the headset says nothing of the button now.
    Now Follow(bool down, bool lost, std::uint64_t now) {
        if (lost && !lost_at_) lost_at_ = now;
        const bool gone = lost_at_ && down_ && now - lost_at_ >= kLostMs;
        if (!lost) lost_at_ = 0;
        gone_ = (gone_ || gone) && (lost || down);
        down_ = !gone && !gone_ && (lost ? down_ : down);
        return {.down = down_, .waits = lost && down_, .gone = gone};
    }

private:
    std::uint64_t lost_at_ = 0;           // 0: not now
    bool down_ = false, gone_ = false;    // `gone_`: the press that was lost may still be held
};

// Who gets the menu button: the mod's panel or the game's menu, and the press for the game, which can miss it. In the world a
// short press is the panel's, and a held one the game's menu, for hands that cannot reach the watch. On the game's own screens
// it is the other way round, because a short press is what closes them there, and so it is at a place of the player's room, where the
// game's menu is the terminal. With no head to stand the panel before, both
// presses are the game's. A new press ends the repeats of the one before, but one that comes while the game still opens its menu is
// nobody's: the panel would open over that menu, and a second Start would close it.
class MenuPress {
public:
    // The camera has up to 250 ms to give first person back before the game sees the press (StartGate, loader/live/pad.cpp), and
    // one that ends sooner is lost.
    static constexpr std::uint64_t kTapMs = 250;
    struct Place {
        bool world = false;     // the player is in the game's world, and in none of its menus or scenes
        bool room = false;      // and there at a place of his room
        bool can_open = true;   // there is a head to stand the panel before
        bool open = false;      // the panel is open: any press closes it, and the game gets none
        bool scene = false;     // the game plays a scene: a press that has any of it is the game's, held or not, and is made once
        bool lost = false;      // the headset says nothing of the button now, which it gives as one that is up
    };
    struct Out {
        bool game_down = false;  // the game's Start
        bool panel = false;      // true in one call only: the press opens the panel, or closes it
    };

    // Once per frame. `down` is the player's button and `seen` what the game's menu shows, in any words. `touched`: a finger on
    // the watch asks for the game's menu, as one press of its own.
    Out Follow(bool down, bool touched, std::string_view seen, std::uint64_t now, const Place& place) {
        const auto known = button_.Follow(down, place.lost, now);
        if (known.gone) held_.Forget();
        down = known.down;
        const bool opens = sure_.opens(), begins = down && !down_;
        down_ = down;
        if (begins) early_ = opens;
        if (early_) down = false;
        if (begins && !early_) {
            scene_ = false;
            sure_ = SurePress{};
            until_ = 0;
            world_ = place.world && !place.room;  // where it began: a menu that opens under a held button changes nothing about it
        }
        scene_ = scene_ || place.scene;  // a hold goes on past the end of a scene, and does not become the panel's there
        Out out;
        if (const auto kind = known.waits ? HeldPress::Kind::None : held_.Follow(down, now); kind != HeldPress::Kind::None) {
            out.panel = place.open || (!scene_ && place.can_open && (kind == HeldPress::Kind::Short) == world_);
            if (!out.panel) until_ = now + kTapMs;
        } else if (touched && !down && !opens) {
            scene_ = place.scene;
            sure_ = SurePress{};
            until_ = now + kTapMs;
        }
        if (place.open || out.panel) {
            sure_ = SurePress{};
            until_ = 0;
        }
        out.game_down = sure_.Follow(now < until_, seen, now, place.world);
        // Nobody has seen yet whether `seen` tells of the pause of a scene, and a repeat would end one that it does not. That holds for a
        // press that began in one and is made after it as well.
        if (scene_) sure_.Once();
        if (out.game_down) given_at_ = now;
        return out;
    }
    std::uint64_t given_at() const { return given_at_; }  // when the game last had the button down

private:
    KnownButton button_;
    HeldPress held_;
    bool scene_ = false;  // some of the press of now was in a scene
    SurePress sure_;
    std::uint64_t until_ = 0, given_at_ = 0;
    bool down_ = false, world_ = false, early_ = false;  // `world_`: a short press is the panel's
};

}  // namespace core
