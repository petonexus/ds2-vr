// The way back from a flat screen: what still keeps the screen up, and a way out when the game's pictures stop on it.
#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace ds2 {

// With first person and a pair both held, the game can hand over no picture at all, and the last one of the screen then stays
// up until the next menu (run S050: 8, 14 and 4 s). Its pictures came back each time first person was let go, so
// the watch asks for that same release. The new try comes as soon as pictures flow again. Only a try that stops too, with no
// eyes in between, makes the next one wait, and never for long: the world moves on the screen meanwhile. It never asks for
// eyes: those still need every usual proof.
class ReturnWatch {
public:
    static constexpr std::uint64_t kStoppedMs = 2000, kRestMs = 3000, kLongestRestMs = 6000, kFlowing = 8;

    // `first`: exploration, with the camera's head taken. `screen`: the headset still shows the flat picture. True once per stop.
    bool Stopped(bool first, bool screen, std::uint64_t pictures, std::uint64_t now) {
        if (!screen) Forget();
        if (!first || !screen || !since_ || pictures != pictures_) {
            since_ = first && screen ? now : 0;
            pictures_ = pictures;
            return false;
        }
        if (now - since_ < kStoppedMs) return false;
        until_ = now + rest_;
        rest_ = rest_ ? kLongestRestMs : kRestMs;
        stopped_at_ = pictures;
        resting_ = true;
        since_ = 0;
        return true;
    }
    // A menu or a scene of the game's ends the rest: what comes after it is a new return.
    bool Resting(bool exploring, std::uint64_t pictures, std::uint64_t now) {
        if (!exploring) Forget();
        stopped_at_ = std::min(stopped_at_, pictures);  // the session opened again and counts from the start
        if (resting_ && now >= until_ && pictures - stopped_at_ >= kFlowing) resting_ = false;
        return resting_;
    }
    std::uint64_t Still(std::uint64_t now) const { return since_ ? now - since_ : 0; }

private:
    void Forget() {
        rest_ = until_ = 0;
        resting_ = false;
    }

    std::uint64_t pictures_ = 0, since_ = 0, stopped_at_ = 0;
    std::uint64_t rest_ = 0, until_ = 0;  // what the next stop waits, and the end of this wait
    bool resting_ = false;
};

// The first headset request can be renewed without ever acquiring the renderer. Wait through an uninterrupted
// interval of advancing flat pictures on that exact run. Once spent, the retry stays spent across a resize.
class FirstPairWatch {
public:
    void Pause() { run_ = 0; }

    bool Retry(std::string_view id, std::uint64_t pictures, std::uint64_t now) {
        if (spent_) return false;
        std::uint64_t run = 0;
        if (!id.empty() && id.front() != '0' && id.size() <= 20) {
            const auto end = id.data() + id.size();
            const auto parsed = std::from_chars(id.data(), end, run);
            if (parsed.ec != std::errc{} || parsed.ptr != end) run = 0;
        }
        if (!run || run != run_ || now < last_ || now - advanced_ > 500 || pictures < pictures_) {
            run_ = run;
            since_ = last_ = advanced_ = now;
            initial_ = pictures_ = pictures;
            return false;
        }
        last_ = now;
        if (pictures == pictures_) return false;
        pictures_ = pictures;
        advanced_ = now;
        if (now - since_ < 10000 || pictures - initial_ < ReturnWatch::kFlowing) return false;
        spent_ = true;
        return true;
    }

private:
    std::uint64_t run_ = 0, since_ = 0, last_ = 0, advanced_ = 0, initial_ = 0, pictures_ = 0;
    bool spent_ = false;
};

// After the room terminal, the camera can report first person while only native pictures keep arriving.
// Give a refused pair one fresh sample, then one ordinary camera release if the refusal persists.
class RoomReturn {
public:
    enum class Step { Wait, Sample, Release };
    enum class Attempt { Idle, Sampling, Refused };
    static constexpr std::uint64_t kWaitMs = 1000;

    Step Follow(bool room_screen, Attempt attempt, std::uint64_t pictures, std::uint64_t pairs, std::uint64_t now) {
        if (!room_screen) *this = {};
        if (!room_screen || attempt == Attempt::Idle || last_ == Step::Release) {
            since_ = 0;
            return Step::Wait;
        }
        // A replacement sample can span several polls. Bridge only its 500 ms lifetime, and act only on a new refusal.
        if (pairs != pairs_ || pictures < pictures_ || now < last_refused_ || (sampling_ && now - last_refused_ > 500)) since_ = 0;
        sampling_ = attempt == Attempt::Sampling;
        if (sampling_) return Step::Wait;
        last_refused_ = now;
        if (!since_) {
            since_ = now;
            pictures_ = pictures;
            pairs_ = pairs;
        }
        if (now < since_ + kWaitMs || pictures - pictures_ < ReturnWatch::kFlowing) return Step::Wait;
        since_ = 0;
        return last_ = last_ == Step::Wait ? Step::Sample : Step::Release;
    }

private:
    std::uint64_t since_ = 0, pictures_ = 0, pairs_ = 0, last_refused_ = 0;
    bool sampling_ = false;
    Step last_ = Step::Wait;
};

// First person went in the world. The body feed waits two seconds before it asks again, because the game takes its camera a
// moment before it opens a menu or a terminal. One that the menu button gave back has a menu coming as well. The game's own
// opening of the terminal takes 1.33 to 1.52 s in the headset (twelve openings, run S007), and 0.7 to 0.9 s in the
// simulator. First person asked for before that came back for the last 0.3 s of it, and both eyes flashed up between two flat
// pictures. No menu that long after the last press, and some new pictures without one: none is coming.
class AwayWatch {
public:
    static constexpr std::uint64_t kNoMenuMs = 2000, kPictures = 8;

    void Begin(std::uint64_t pictures, std::uint64_t now) {
        since_ = now;
        pictures_ = pictures;
        given_ = false;
    }
    void End() { since_ = 0; }
    // `taken`: the game took its camera by itself, or did not say.
    void Answer(bool taken) { given_ = !taken; }
    // True once, when first person can be asked for again. `pressed`: when the game last had the menu button down.
    bool NoMenu(bool exploring, std::uint64_t pictures, std::uint64_t now, std::uint64_t pressed = 0) {
        if (!exploring) End();
        if (!since_ || !given_ || now < std::max(since_, pressed) + kNoMenuMs || pictures < pictures_ + kPictures) return false;
        End();
        return true;
    }

private:
    std::uint64_t since_ = 0, pictures_ = 0;
    bool given_ = false;
};

// First person is back and a page of the game's menus is still drawn. After one return it stayed for more than a minute, and no
// menu opened any more (run S038, issue 114). One line when it is clear that it stays, and one when it goes.
class PageWatch {
public:
    static constexpr std::uint64_t kStaysMs = 3000;
    enum class Say : std::uint8_t { Nothing, Stays, Gone };

    // `first`: first person in the world. `drawn` is asked for only when the answer is needed.
    template <class Drawn>
    Say Look(bool first, std::uint64_t now, Drawn&& drawn) {
        if (!first) return since_ = 0, Say::Nothing;
        if (!since_) since_ = now, looked_ = false;
        if (looked_ ? !left_ || now - at_ < kStaysMs : now - since_ < kStaysMs) return Say::Nothing;
        const bool was = std::exchange(left_, static_cast<bool>(drawn()));
        at_ = now, looked_ = true;
        return was == left_ ? Say::Nothing : left_ ? Say::Stays : Say::Gone;
    }

private:
    std::uint64_t since_ = 0, at_ = 0;  // first person came back, and the last look
    bool looked_ = false, left_ = false;
};

struct ScreenHold {
    bool screen = true;           // the headset shows the flat picture
    std::string_view game;        // why the game is not in exploration; empty when it is
    bool released = true;         // the camera command of the last screen has returned
    bool resting = false;
    bool head = false;            // the game's camera has the headset's head
    std::uint64_t start_at = 0;   // when the game last had the menu button down
    std::string_view pair;        // why there is no pair
    std::uint64_t still_ms = 0;   // since the last picture of the game
    std::string_view drawing;     // what the renderer has drawn lately
};

// The first condition that keeps the screen up, in the order the way back meets them. Empty with both eyes shown.
inline std::string ScreenReason(const ScreenHold& now) {
    if (!now.screen) return {};
    if (!now.game.empty()) return std::string(now.game);
    if (!now.released) return "the last camera command has not returned";
    if (now.resting) return "the game's pictures had stopped, so first person waits for them";
    if (!now.head) return "the game's camera has not taken the headset's head";
    if (!now.pair.empty()) return "no pair: " + std::string(now.pair);
    if (now.still_ms >= 500) return "no picture from the game for " + std::to_string(now.still_ms) + " ms, renderer: " + std::string(now.drawing);
    return "waiting for the first whole pair";
}

}  // namespace ds2
