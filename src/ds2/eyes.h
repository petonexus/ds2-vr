// What the VR session and the render thread tell each other about the two eyes.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

#include "core/frame_heads.h"
#include "core/fresh_head.h"
#include "core/projection.h"
#include "core/pair_pace.h"
#include "core/pose.h"
#include "decima/eye_records.h"
#include "ds2/pair_wake.h"

namespace ds2 {

// How the headset's eyes see. They look in parallel, `separation` metres apart.
struct EyeLens {
    std::array<core::Frustum, 2> fields;  // left, right
    float separation;
    std::optional<core::Pose> from{};  // where both look from, in the head's axes: past the muzzle through a scope, else the head
    std::optional<std::array<core::Frustum, 2>> own{};  // what the headset is shown of `fields`, when those were made wider (one_eye::SameField)
    bool own_near = false;  // from as near as the game's view shows, and not from the 5 cm that his hands need
};

// From the next pair on. Without one, the pairs keep the centred lens of their command and 64 mm.
void SetEyeLens(const std::optional<EyeLens>& lens);
std::optional<EyeLens> CurrentEyeLens(std::uint64_t serial = 0);
void RecordEyeLens(std::uint64_t serial, const EyeLens& lens);

// The part of its size, in each direction, at which each eye is drawn before DLSS brings it to full size: 0.5 to 1, and 0.6
// until the player chooses. From any thread. The pairs go on at another one: the game draws into a part of targets that stay as
// large as the whole. A value that is not a number changes nothing.
void SetEyeScale(float fraction);
// Use both eyes within the smaller input textures, without editing the player's preference.
void LimitForPico(bool active);
// The one that goes with the newest pair. Pairs of which the game draws one eye (ds2/one_eye.h) cost far less than those with both, so they
// have a part of their own that the card's room finds (ShareWatch), never below the player's. Most of that goes to the width of the eye alone, which
// this does not tell (one_eye::LoneSizeOf).
float EyeScale(unsigned* pico_limit = nullptr);
float EyeScaleOfBoth();
bool FindEyeScale(float fraction);  // for one eye. False: a trial holds one, and nothing changed
void HoldEyeScale(std::optional<float> fraction);  // for both kinds, or nothing
bool EyeScaleHeld();
bool LoneEyeHasItsOwnSize();  // from any thread: the game draws at another size while it is alone
std::int32_t LoneEyeWidth();  // from any thread: pixels of the last eye drawn alone, where it is wider than its tile (one_eye::LoneWidth). Else 0

// Both eyes of one frame, from the game's own camera. Render thread only; the arguments are those of BuildEyeRecords.
// `half_width` is the tangent of half of each eye's width, or zero to keep the game's height. `serial` names the head, for LensOfPair.
std::optional<decima::EyeRecords> MakeEyes(const void* source, decima::ViewFrustum head, decima::EyeRecordBuilders builders,
                                           const std::array<std::int32_t, 4>& viewport, float half_width = 0,
                                           const decima::EyeRecords* last_frame = nullptr, std::uint64_t serial = 0);
// A scene all around him uses the headset lens and the full viewport width. Zero width is for the big screen (ds2/scene_lens.h):
// it gets both eyes, as the headset shows each on a screen that stands and not where a head was.
std::optional<decima::EyeRecords> MakeSceneEyes(const void* source, const decima::ViewFrustum& camera, const EyeLens& lens,
                                                decima::EyeRecordBuilders builders, const decima::EyeRecords* last_frame = nullptr, std::int32_t headset_width = 0);
// The eye that the game will draw first of the pair to come, told before MakeEyes. With one eye at a time the other one of last time: when
// that turns out otherwise, one frame has it wrong.
std::optional<decima::FirstEye> FirstEyeOf(const decima::ViewFrustum& head, const EyeLens& lens);
// The lens that MakeEyes takes: that of the head `serial`. A pair without one, or with one that nobody recorded, gets the lens of SetEyeLens,
// but with one eye at a time the last that was recorded. Render thread only.
std::optional<EyeLens> LensOfPair(std::uint64_t serial);
// The head whose lens the last of them has, for its picture to say (core::PictureHead::lens): the headset has to show it with the field it
// was drawn with. 0: nothing to say, always so without the option of one eye.
std::uint64_t PairLens();
// Of the heads that were sent, the one through whose lens a picture was drawn that does not name its own head. `lens` is what PairLens said.
template <class Heads>
auto* DrawnThrough(Heads& sent, std::uint64_t lens) {
    const auto found = lens ? std::ranges::find_if(sent, [&](const auto& head) { return head.serial == lens; }) : sent.end();
    return found == sent.end() ? nullptr : &*found;
}

// What fills the picture the game is about to show. Around a change it can be either, so nobody should show it.
enum class Drawn { Flat, Pair, Changing };

class DrawnEyes {
public:
    // The renderer settles for a few frames before its first whole pair, and a picture lags its camera.
    // Past kIdleMs without a view the next picture may be anything; past kGoneMs it is a menu or a loading screen.
    static constexpr std::uint64_t kSettleMs = 150, kLagMs = 60, kIdleMs = 100, kGoneMs = 500;

    // On every call of the view consumer. `screen`: the pair is from the camera that the game holds, for the big screen.
    void Drew(bool pair, std::uint64_t now, bool screen = false);
    Drawn Showing(std::uint64_t now) const;
    // Of the pairs that Showing tells of: whether they belong on the screen. One kind never follows the other without Changing between.
    bool OnScreen() const { return state_.load().screen; }

private:
    struct State {
        std::uint64_t changed = 0, last = 0;
        bool pair = false, screen = false;
    };
    std::atomic<State> state_{};
};

DrawnEyes& GameEyes();  // of the game's own renderer

// The XR thread publishes a period only while the player has asked for half-rate stereo, or a frame generator takes the pairs.
// The main camera waits before reading the head: for the time of the next pair, or with a generator for a head it has not drawn.
// The presentation and XR threads never wait here.
class PairClock {
public:
    // `own`: the mod makes the frames in between itself, so the game has more than two refreshes for a pair. It holds their pace
    // behind a panel too: Reflex rests, and nothing else would hold the game there.
    void Start(bool requested, bool generated, bool own = false);
    // `world`: a tracked head goes to the game now. Behind an open `panel` the game keeps drawing pairs, and a generator needs them
    // at its own pace there too. Let go, the game drew 33 to 40 for 25 to 30 loops.
    void Pulse(std::int64_t period_ns, bool world, bool panel = false);
    void Stop();
    void BeforeCamera();
    unsigned Limit() const;
    bool enabled() const { return enabled_.load(); }
    void Adjust(int us) { phase_us_.store(us, std::memory_order_relaxed); }
    int phase_us() const { return phase_us_.load(std::memory_order_relaxed); }
    std::uint64_t waits() const { return waits_.load(); }
    std::uint64_t waited_us() const { return waited_us_.load(); }

private:
    void FreshHead();

    // The last head sent to the game, for the generator, and when the next one is due. No head while the world is not shown.
    struct Sent {
        std::uint64_t head = 0;
        double until = 0, loop = 0;
    };
    std::atomic<bool> enabled_ = false, generated_ = false, restart_ = false, own_ = false;
    std::atomic<Sent> sent_{};
    std::uint64_t heads_ = 0;  // the XR thread alone, and
    core::UsualLoop loop_;
    PairWake woke_;
    core::FreshHead fresh_;  // the main camera alone
    std::atomic<core::PairPulse> pulse_{};
    std::atomic<int> phase_us_ = 0;
    std::atomic<std::uint64_t> waits_ = 0, waited_us_ = 0;
    std::atomic_flag busy_{};
    core::PairPace schedule_;  // the main camera alone
};

PairClock& GamePairClock();

// The head each frame of the game's own renderer was drawn with, on the clock of QpcTicks: the consumer of its views tells
// it, and the session asks it for every picture.
core::FrameHeads& GameHeads();

}  // namespace ds2
