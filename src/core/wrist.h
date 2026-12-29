// The screen that comes up before the player when the left wrist is turned to the eyes, as at a watch: the state of the
// game's cargo and its notices. The back of the wrist takes it up and keeps it, and the wrist turned away or lowered puts it down.
// The game's button prompts are shown in the view, not on the wrist's screen.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "core/subtitles.h"

namespace core {

enum class WristPage { Previous = -1, None = 0, Next = 1 };

// Which crop of the game's HUD the wrist asks for. No pull of the wrist opens a loupe on it any more: the tile stays closed.
class WristReader {
public:
    static constexpr unsigned kSide = 5;
    static constexpr unsigned kObjectives = kSide * kSide + 1;
    static constexpr unsigned kWhole = kObjectives + 1;  // the game's whole interface, for the hand at the ear
    static PixelRect Crop(std::uint32_t width, std::uint32_t height, unsigned tile);
    unsigned Follow(bool enabled, Vec3 hand, const Pose& head, std::uint64_t now);
    bool ready() const { return ready_; }
    bool awaiting() const { return awaiting_; }
    bool extend() const { return extend_; }
    unsigned tile() const { return tile_; }  // 0 closed, 1..25 in reading order
    // Zero is closed. The notice and every loupe cell carry a fresh generation.
    unsigned request() const { return whole_ ? kWhole : active_ ? generation_ + tile_ : 0; }
    // Asks for the whole interface. True once `picture` is a copy made since then, so an old visit is never shown.
    bool Whole(bool wanted, std::uint64_t picture, unsigned tag);
    static constexpr unsigned TileOf(unsigned request) { return request % kRequestStride; }
    bool Current(unsigned request, std::uint64_t picture, bool confirmed);

private:
    static constexpr unsigned kRequestStride = 32;
    static_assert(kWhole < kRequestStride);
    std::uint64_t last_ = 0, picture_ = 0, changed_ = 0;
    Vec3 start_{}, relative_{}, toward_{};
    float reach_ = 0;
    unsigned tile_ = 0, generation_ = 0;
    std::uint64_t stale_ = 0;
    bool whole_ = false;
    bool active_ = false, ready_ = false, extend_ = false, awaiting_ = false;
};

// On the presentation thread. Do not start a burst of copies as the wrist moves.
class WristSampler {
public:
    bool Due(unsigned tile, std::uint64_t now, bool fresh_hud = true);

private:
    std::optional<std::uint64_t> last_;
};

// Where the game draws them in an interface of this size: the state of the cargo at the top left, notices at the top right
// and prompts low and a little right of the middle.
struct WristRects {
    PixelRect status, notices, prompts;
};
WristRects WristRectsOf(std::uint32_t width, std::uint32_t height);

// The back of the hand, for the grip pose of the left controller (OpenXR: the palm faces +X of a left grip, -Y runs along the
// fingers and -Z toward the thumb). Its front faces out of the back of the hand, in the middle of it, a little toward the
// wrist. Its lines run toward the fingers, and their tops point to the little finger's side, so it reads upright when the
// forearm lies across the body, as a watch does. The glance reads where it is and where it faces.
Pose WristPanel(const Pose& grip);
// The rounds of a gun, at the same place on the hand that holds it. A gun is held with the thumb up, so the back of that hand
// faces away from the eyes: this one turns to them instead, upright for the viewer.
Pose WristCounter(const Pose& grip, bool right, const Pose& head);
// Above the monitor in the plane facing the eyes, even if the left wrist is turned sideways.
Pose WristLoad(const Pose& left, const Pose& head);

// The monitor turns in its own plane so that its top follows the viewer's up, as a watch read at any angle does, whichever way
// the forearm lies. `up` is the head's up. Seen edge-on, where the viewer's up lies along the panel's normal, it keeps the roll
// it had; the turn is smoothed so a moving hand does not make it swing.
class WristRoll {
public:
    Pose Follow(const Pose& panel, Vec3 up, std::uint64_t now);

private:
    float angle_ = 0;  // radians from the panel's own top, about its normal
    bool known_ = false, edge_ = false;
    std::optional<std::uint64_t> last_;
};

// Whether to show the screen: it takes hold when the back of the wrist is turned to the eyes and looked at, from close by.
// Then the head may look anywhere, up at the screen as well: it stays while the back still faces the eyes, and goes when
// the wrist turns away or out of reach. It lets go at a wider angle than it takes hold, so it does not flicker at the edge.
class WristGlance {
public:
    static constexpr float kTake = 35, kLet = 65, kReach = 0.9f, kLetReach = 1.1f;  // degrees, degrees, metres, metres

    bool Follow(const Pose& head, const Pose& panel);
    // The eyes or the hand are lost: it goes, and comes back only with a new look at the wrist. Gives false.
    bool Drop() { return shown_ = false; }

private:
    bool shown_ = false;
};

// The monitor follows the wrist's facing even when the head is looking ahead.
class WristFacing {
public:
    // The back of the hand must lie within `take` degrees of the eyes to show, and `let` to stay, no nearer than `nearest` metres.
    bool Follow(Vec3 eyes, const Pose& panel, float take = WristGlance::kTake, float let = WristGlance::kLet,
                float nearest = .05f);
    // The same, but a wrist or a gaze that slips out must stay out for `kLingerMs` before the screen goes.
    static constexpr std::uint64_t kLingerMs = 400;
    static constexpr float kGazeLet = 55;  // degrees off the wrist: a level look over a hand held low is a look away
    // The wrist is up while it is no lower than the elbow of a hanging arm, and hardly lower than where he last looked at it. On 25
    // December 2026 he looked aside from a wrist 22 to 32 cm under his eyes, and lowering it took it to 64 cm and more.
    static constexpr float kUp = -.50f, kSink = .15f;  // metres, from the eyes and from that place
    // A hand that is full does not open it (`opens`), but one already open may stay.
    bool Hold(Vec3 eyes, const Pose& panel, std::uint64_t now, bool opens = true);
    bool shown() const { return shown_; }
    // Whether what he reads there stays: from a look at the wrist until he lowers it, wherever he looks meanwhile. Without `stays`,
    // and with the hand low, a look away ends it.
    bool Looked(const Pose& head, const Pose& panel, std::uint64_t now, bool stays = true);
    void Drop() { shown_ = looked_ = false; }

private:
    bool shown_ = false, looked_ = false;
    std::uint64_t seen_ = 0, gazed_ = 0;  // when each was last true by its angle
    float read_ = 0;                      // how high over the eyes the wrist was as he last looked at it
};

bool LookingAtWrist(const Pose& head, Vec3 wrist, float degrees = WristGlance::kTake);

// Where the screen stands, and how big its pictures are: the text of the interface, about 24 pixels tall in one of 1440,
// takes 0.8 degrees at 1.2 m, so it reads easily.
struct WristScreen {
    static constexpr float kDistance = 1.2f;              // metres from the head
    static constexpr float kPixel = 0.0007f;              // metres on the screen for a pixel of the interface
    static constexpr float kGap = 0.02f;                  // metres between two parts

    Pose Follow(const EyePair& eyes, std::uint64_t now);
    void Restart();

private:
    SubtitlePlace place_{kDistance, 0};
    std::optional<std::uint64_t> last_;
    float angle_ = 0, target_ = 0;  // degrees below the horizon
};

struct PixelSize {
    std::uint32_t width = 0, height = 0;
};
// Where a part stands on the screen and how big: its middle from the middle of the whole (x to the right, y up) and its
// size, in metres.
struct ScreenPart {
    float x = 0, y = 0, width = 0, height = 0;
};

// The pictures of the cargo, the notices and the prompts, laid out as the game does: the cargo at the left, the notices at
// the right and the prompts under them, closed up with a gap between, the whole centred. A part without a picture (0 by 0)
// takes no room and leaves no gap: the wrist's screen gives it only the cargo and the notices.
std::array<ScreenPart, 3> WristScreenLayout(const std::array<PixelSize, 3>& pictures);

}  // namespace core
