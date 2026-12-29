// Whether a scene of the game is shown with both eyes now, and what the headset's thread and the game's threads tell each other for it.
//
// The flat screen is what is left whenever something is not known: a film from a file, a menu over the scene, a loading screen, the
// player's room, the photo mode, a state that cannot be read, and a scene whose stereo pair has failed.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "core/fit.h"
#include "core/live.h"
#include "core/panel_place.h"
#include "core/pose.h"
#include "core/subtitles.h"
#include "decima/menu.h"
#include "ds2/scene_stand.h"

namespace ds2 {

// `clear`: a scene that the game draws as it goes has the picture, and no menu lies over it. Empty: that cannot be read. `asks`: it wants
// a button of him. Around him it stays around him, with the game's prompt before his eyes, and `leaves`
// brings back the window for it, which was his choice of the day before. Through his character's eyes it always goes to the window.
// `wide`: what it asks is larger than the strip that the mod reads prompts from. The game's own picture has it whole, in the same window without depth.
SceneWay WayOfScene(SceneWay wanted, std::optional<bool> clear, bool asks = false, bool wide = false, bool leaves = false);
// The same, with what he chose taken from his fit, in a build that has the scenes in depth or not.
SceneWay WayOfScene(const core::Fit& fit, std::optional<bool> clear, bool asks, bool in_depth = core::kScenesInDepth, bool wide = false, bool leaves = false);

// Whether a prompt goes on past an end of that strip, `width` wide: an answer to choose has its words on both sides of the button, and both
// were cut off (S068, trial 005). One of the game's ordinary prompts stands well inside it.
inline bool CutOff(const core::PixelRect& prompt, std::uint32_t width) {
    return prompt.width && (!prompt.left || prompt.left + prompt.width >= width);
}

// Whether a scene asks for a button, by the prompts that the mod reads in the game's interface. The hint of how to leave a scene goes
// after some 1.6 s, and what a scene asked for stood for 13 s (S040, 57:23 and 58:16), so a short one changes nothing.
class SceneAsk {
public:
    // `kWideMs`: words that are cut off are no such hint, which stands well inside the strip, and nobody can read them until then.
    static constexpr std::uint64_t kAsksMs = 2500, kWideMs = 1000, kGapMs = 300, kStaysMs = 3000;
    explicit SceneAsk(std::uint64_t asks = kAsksMs) : asks_(asks) {}
    // Once for each frame of the headset.
    bool Follow(bool prompt, std::uint64_t now) {
        if (prompt) {
            if (!last_ || now - *last_ > kGapMs) since_ = now;
            last_ = now;
            if (now - since_ >= asks_) until_ = now + kStaysMs;
        }
        return now < until_;
    }
    void Interrupt() { last_.reset(); }  // break an unfinished hold, preserve reading time after a completed one

private:
    std::uint64_t asks_, since_ = 0, until_ = 0;
    std::optional<std::uint64_t> last_;
};
// The game can draw all the labels of a choice together only on its native screen. A stereo window still needs the HUD layers.
enum class FullScene { No, Crop, Labels, Ear };

class ScenePrompts {
public:
    struct Frame {
        decima::SceneFront front = decima::SceneFront::Covered;
        bool native = false;  // the native picture actually reached the headset, not a stereo window
        bool offered = false;
        bool cut = false;
        bool ear = false;
        std::uint64_t labels = 0;  // ID of the sample that saw words outside the strip, zero otherwise
    };
    struct Result {
        bool asks;
        FullScene full;
        bool overlay;
    };
    Result Follow(const Frame& frame, std::uint64_t now);

private:
    static constexpr std::uint64_t kEarMs = 300, kLabelsMs = 200;
    SceneAsk ask_, wide_{SceneAsk::kWideMs}, ear_{kEarMs}, labels_{kLabelsMs};
    std::uint64_t last_labels_ = 0;
};
void NoteSceneAsks(bool asks, FullScene full) noexcept;  // from the headset's thread
FullScene SceneReading() noexcept;                      // why the player needs the native picture, from any thread
decima::SceneFront FrontOfScene() noexcept;
inline bool SceneIsClear() noexcept { return FrontOfScene() == decima::SceneFront::Live; }
// Whether the menu button is the scene's. However it is seen: an answer to choose that is shown flat is a scene all the same.
// In his room too, whose scenes are always flat.
bool SceneHasButton(bool exploring) noexcept;
// Where a card says for a moment that this scene has no pause, after a press of the menu button that the scene refused at `refused_at`.
// It stands over the middle of the picture, for the words and the prompts of a scene stand below, and
// never beside an answer to choose. Empty without one. From the headset's thread, once per frame.
inline constexpr std::uint64_t kNoPauseMs = 2000;
std::optional<core::PanelPlane> NoPauseCard(bool may, bool exploring, std::uint64_t refused_at, const core::EyePair& eyes, std::uint64_t now);

// With the mod: `scene.asks_window` 1 brings back the window for a scene around him that asks for a button.
void StartSceneShow(const live::Host& host);
// On the game's thread, once per frame: reads what the game shows and says what WantedScene answers from then on.
void SampleScene(const live::Host& host, bool wanted, const void* menu_ui, const void* menu_update);
SceneWay WantedScene() noexcept;  // from any thread
// What WantedScene, FrontOfScene and SceneHasButton answer from now on.
void SettleScene(SceneWay way, decima::SceneFront front) noexcept;
float SceneFocus() noexcept;      // metres to what the shot is about, by its camera
void ForgetScene() noexcept;

// The headset's head as a scene takes it: before the place where the big screen stands, upright, with the screen straight ahead.
struct SceneHead {
    // Beside the numbers of the leases of the player's own camera, which count up from one.
    static constexpr std::uint64_t kLease = ~0ull;
    std::uint64_t serial = 0;
    core::Pose pose;
};
void PublishSceneHead(const SceneHead& head);
std::optional<SceneHead> LastSceneHead();

// Why a run of pairs ended that a scene had for as long as it lasted.
inline constexpr std::string_view kSceneOver = "the scene is over, or something lies over it";

// The headset's side starts the stereo pair for a scene. After an unexpected end of that pair, the native screen carries the scene
// until exploration returns. Menu overlays and brief changes in the requested presentation do not clear the failure.
class SceneLead {
public:
    using Ask = std::function<std::string(const std::string&)>;
    // The answer that tells most of how the pairs stand, as `view pair` gives it, or nothing without a scene. `kept`: the answer to
    // `view pair keep` just now.
    std::string Follow(SceneWay way, std::string kept, const Ask& ask);
    void Leave();  // a confirmed return to exploration
    bool FellBack() const { return fallback_; }
    bool ShowedFlat(std::uint64_t picture);  // true once two distinct native pictures have reached the screen after the failure

private:
    bool FailedSince(const std::string& status);
    std::string previous_end_;
    std::uint64_t first_flat_ = 0;
    bool paired_ = false, fallback_ = false, shown_ = false;
};

}  // namespace ds2
