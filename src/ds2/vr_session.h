// One VR session on the game's own device: it shows what the game draws, and plays the game with the headset and the hands.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "core/eye_size.h"
#include "core/fit.h"
#include "core/fps_meter.h"
#include "core/gear_list.h"
#include "core/gun_events.h"
#include "core/gun_feel.h"
#include "core/lever_state.h"
#include "core/live.h"
#include "core/rumble.h"
#include "core/screen.h"
#include "core/spray_hand.h"
#include "core/stereo_issue.h"
#include "core/vitals.h"
#include "core/wrist.h"
#include "ds2/balance_note.h"
#include "ds2/eyes.h"
#include "ds2/eye_builds.h"
#include "ds2/eye_proof.h"
#include "ds2/goal_watch.h"
#include "ds2/late_ends.h"
#include "ds2/memory_watch.h"
#include "ds2/offer_count.h"
#include "ds2/own_frames.h"
#include "ds2/own_trial.h"
#include "ds2/pair_end.h"
#include "ds2/pair_flow.h"
#include "ds2/pair_intervals.h"
#include "ds2/pair_path.h"
#include "ds2/pair_wake.h"
#include "ds2/picture_form.h"
#include "ds2/return_watch.h"
#include "ds2/stereo_watch.h"
#include "ds2/scene_press.h"
#include "ds2/scene_show.h"
#include "ds2/share_watch.h"
#include "ds2/shown_turn.h"
#include "ds2/turn_image.h"
#include "ds2/vr_record.h"
#include "ds2/wrist_trace.h"

namespace render { class FrameRing; class RegionRing; }
namespace xr { class BodyFeed; struct StereoFrame; }

namespace ds2 {

class Panel;

// What the session needs from the game around it. Every function may be called from the session's own thread.
struct VrPorts {
    std::function<std::string(const std::string& request)> ask;  // a command of the game's, the host's or the mod's
    std::function<bool()> exploring;                              // on foot in the world, with no menu open
    std::function<bool()> exiting;                                // the native main loop has a confirmed stop request
    std::function<Drawn(std::uint64_t now)> showing;              // what fills the picture the game is about to show
    std::function<SceneWay()> scene = [] { return SceneWay::Flat; };  // how the scene that the game shows now is to be seen
    std::function<bool()> on_screen;                              // whether the pairs of now are for the big screen: the game holds the camera
    std::function<core::PictureHead(std::int64_t qpc)> drawn_head;  // a serial, or why there was none
    std::function<void(const std::optional<EyeLens>& lens)> lens;  // how the next pairs must be drawn
    std::function<bool(void (*body)(void*), void* context)> guard;  // runs body, and survives its faults
    std::function<double()> separation;                           // scales the distance between the eyes
    std::function<core::Motors(std::uint64_t now)> motors;        // what the game asks of its gamepad, since the last call
    std::function<std::array<core::Tick, 2>(core::FireInput)> felt;              // what each hand did that it should feel, once
    core::GearPort gear;  // headset requests, game thread validates
    std::function<core::GunEvents()> shots;  // snapshot for the reader, outside the frame loop
    std::function<std::string()> vehicle_fades;
    std::function<const char*()> screen;                          // why the game is not in exploration
    std::function<std::string()> left;                            // what the game's menus still hold, for the log
    std::function<bool()> drawn;                                  // a page of theirs is still drawn with the menus closed
    std::filesystem::path folder;                                 // the mod's own, for the panel's files; empty for none
    std::function<void(const std::string& line)> log;             // a line for the mod's log
};

class VrSession {
public:
    static inline const std::atomic<double>* spotter_test = nullptr;
    explicit VrSession(VrPorts ports);
    ~VrSession();  // waits for the GPU and for its thread
    VrSession(const VrSession&) = delete;
    VrSession& operator=(const VrSession&) = delete;

    // `soon` when the renderer has drawn pairs before in this process, so it needs no long rest before the first one.
    void Start(bool soon);
    // Lets go of the game and of the headset. The game's frames must keep coming meanwhile. False when it took too long.
    bool Stop(std::uint64_t limit_ms);
    bool on() const { return on_; }
    bool running() const { return on_ && !done_; }  // asked for, and not ended by itself
    bool controls_available() const { return running() && !panel_open_; }
    bool drew_pairs() const { return pairs_ > 0; }

    // On the game's thread that shows its pictures.
    void Show(const live::Presented& picture);
    std::string Report() const;
    std::string TraceCommand(std::string_view request);
    std::string EyeProofCommand(std::string_view request);
    // `panel ...`, from any thread: the session's panel answers, or says why it cannot.
    std::string PanelCommand(std::string_view request);
    std::string ShareCommand(std::string_view request);  // "", a percentage to hold for a trial, or "auto" to let ShareWatch find it again

private:
    struct Output;
    enum class State { Off, Waiting, Screen, Eyes, Stopping, Failed };

    void Run();
    void EnlargePicture();
    bool Open(std::string& error);
    bool Frame(std::string& error);
    void Lead(std::uint64_t now);
    void NotePicture(Panel& panel, std::uint64_t now);  // vr_picture.cpp. Before the panel follows the hands
    bool WatchReturn(ScreenHold hold, std::uint64_t now, bool& stopped);  // true when first person can be asked for again
    std::uint64_t Pictures() const;  // that the game has handed over
    void SayFirstPerson(bool first, bool exploring);  // vr_return.cpp
    void SayAway(std::uint64_t now, bool menu);
    void RefreshHead();
    bool Permitted(std::uint64_t now, std::string& error);
    void Close();
    bool ReleasePictures();
    void Say(State state, std::string why = {});
    void NoteReadingFrame(FullScene reading);
    void ServeHud(const live::Presented& picture, const core::PictureHead& head);
    void PlaceHud(const xr::StereoFrame& frame, const core::Fit& fit, bool menu);
    void OpenPanel();
    void RecordGun(std::uint64_t tick, unsigned state, const xr::BodyFeed& body, bool flat, bool world);

    VrPorts ports_;
    std::unique_ptr<Output> output_;
    std::jthread thread_;
    // The host may catch a fault in Show without running its destructors. Never block on that thread.
    struct Producer {
        std::atomic_flag busy{};
        bool try_lock() { return !busy.test_and_set(); }
        void unlock() { busy.clear(); }
    } producer_;
    std::atomic<std::shared_ptr<render::FrameRing>> ring_;
    EyeProof eye_proof_;
    EyeBuilds eye_builds_;  // the thread that shows the picture, or nobody
    // Parts of the game's interface while both eyes are drawn: the subtitles, the wrist's loupe, the notices, and the prompts
    // the view shows whenever the game offers one.
    std::array<std::atomic<std::shared_ptr<render::RegionRing>>, 4> hud_;
    core::WristSampler wrist_sampler_;
    std::atomic<unsigned> wrist_request_ = 0;
    std::atomic<std::uint32_t> prompt_box_ = 0;  // pixels of the last prompts: the width in the high half, the height in the low
    std::atomic<int> subtitles_hold_ = 0, prompt_hold_ = 0;  // render::Holds of the last subtitles and prompts: unknown, nothing or text
    std::atomic<unsigned> tracked_controllers_ = 0;
    std::atomic<core::SprayState> spray_{};
    std::atomic<bool> wrist_seen_ = false, panel_open_ = false;
    WristTrace wrist_trace_;
    std::atomic<float> subtitles_light_ = 0, wrist_light_ = 0, prompt_light_ = 0;
    std::atomic<std::uint64_t> subtitle_frames_ = 0, wrist_frames_ = 0, prompt_frames_ = 0, ear_frames_ = 0, room_frames_ = 0, way_frames_ = 0;  // frames that showed them
    std::atomic<std::uint64_t> notice_frames_ = 0, word_frames_ = 0;  // the same for the notices in the corner and the words after a scan
    std::atomic<int> marks_apart_ = -1;  // thousandths of a degree from the head of the picture to that of the markings over it; -1: not named
    std::atomic<std::uint64_t> wrist_upper_frames_ = 0;
    std::atomic<std::uint64_t> wrist_goal_frames_ = 0;
    std::atomic<decima::GoalState> wrist_goal_ = decima::GoalState::Off;
    std::atomic<unsigned> ride_action_ = 0;
    std::atomic<std::optional<unsigned>> ride_disabled_reason_{};
    std::atomic<std::uint64_t> ride_frames_ = 0, site_frames_ = 0;
    std::atomic<std::uint64_t> vital_frames_ = 0, water_cues_ = 0;
    BalanceNote balance_;
    std::atomic<std::uint64_t> spare_held_ = 0, spare_ready_ = 0, spare_pairs_ = 0, empty_pairs_ = 0;
    std::atomic<const char*> reload_refusal_ = "none";
    std::atomic<core::LeverState> truck_lever_{core::LeverState{}};
    std::atomic<core::BarState> handlebar_{core::BarState{}};
    std::atomic<core::Vitals> last_vitals_{core::Vitals{}};
    Microsoft::WRL::ComPtr<ID3D12Device> device_;  // written before ring_, read after it
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;  // the game's
    std::atomic<bool> own_frames_ = false;  // the mod makes the frames in between: the headset's work has a queue of its own
    OwnFramesTrial own_trial_;              // on the session's thread
    OwnFrameCounts own_counts_;

    std::atomic<bool> on_ = false, stop_ = false, done_ = true, soon_ = false;
    std::atomic<State> state_ = State::Off;
    std::atomic<std::uint64_t> pairs_ = 0, frames_ = 0, rate_ = 0, started_ = 0, eyes_after_ = 0;
    std::atomic<core::FpsReading> fps_rates_{};
    std::atomic<std::uint64_t> fps_frames_ = 0;
    std::atomic<std::uint64_t> named_ = 0, guessed_ = 0;  // pairs whose head the picture named, and those whose head was guessed
    std::atomic<std::uint64_t> repeated_ = 0;  // frames that showed the image drawn last again: no new pair had come
    // Count submitted source IDs separately from XR frames, including transitions between status polls.
    ProjectionCounts projections_;
    LateEnds late_ends_;
    OfferCount offers_;
    PairPath pair_path_;
    MemoryWatch memory_;  // uses the ports and the rate, so it comes after them
    ShareWatch shares_;   // and so does this
    PictureWatch picture_watch_;  // on the session's thread
    std::array<int, 3> whole_told_{};  // of the larger eyes: the form, on, refused, as the log had it last
    PairEnd pair_end_;
    SceneLead scene_;
    std::atomic<std::uint64_t> scene_failed_ = 0, scene_flat_ = 0;
    std::atomic<FullScene> reading_shown_ = FullScene::No;
    std::atomic<std::uint64_t> reading_frames_ = 0;
    ReturnWatch back_;
    FirstPairWatch first_pair_;
    core::StereoStartup startup_;
    StereoWatch stereo_watch_;  // observed on the session thread, including across a resize
    std::uint64_t interrupted_at_ = 0;  // first person was taken back in the world, and no menu has come yet
    PageWatch page_;
    AwayWatch away_;
    std::future<bool> asked_;  // whether the game took its camera: the answer waits for a frame of the game's
    PairFlow pair_flow_;
    std::atomic<std::uint64_t> xr_failures_ = 0, xr_empty_ = 0;
    std::atomic<std::int64_t> display_period_ns_ = 0;
    std::atomic<std::uint64_t> board_fast_returns_ = 0;
    std::atomic<std::uint64_t> screens_reused_ = 0;
    std::atomic<std::uint64_t> pairs_after_wait_ = 0, measured_pairs_ = 0, present_to_copy_us_ = 0;
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(core::HeadMiss::Count)> misses_{};
    std::atomic<std::uint64_t> gpu_retries_ = 0;  // polls that deferred a new picture before starting an XR frame
    PairWake pair_wake_;
    std::atomic<std::uint64_t> ofxr_waits_ = 0, ofxr_pair_wakes_ = 0, ofxr_head_checks_ = 0, ofxr_heads_ = 0;
    TurnImage turn_image_;
    ShownTurn shown_turn_;
    VrRecord record_;
    std::atomic<bool> ofxr_clock_ = false;
    std::atomic<bool> frame_generation_ = false;  // the OFXR layer is loaded: repeated frames are not submitted
    bool frame_generation_known_ = false;          // asked once for each start, on the session's thread
    mutable std::mutex report_;
    core::BoardPresentation board_presentation_;  // one exit, published together under report_
    core::GunEvents gun_controls_;  // the XR thread writes changes, the status reader takes a copy under report_
    std::mutex panel_lock_;
    Panel* panel_ = nullptr;  // the session's, while it has one: a command never finds it half gone
    std::string why_, pair_, screen_, own_off_;  // `own_off_`: why the mod gave up its own frames
    std::optional<EyeLens> lens_;
    unsigned eye_width_ = 0, eye_height_ = 0, headset_width_ = 0, headset_height_ = 0;
    core::PictureSize opened_for_;  // the size of the picture the eyes were made for, on the session's thread
    bool resized_ = false;          // the picture changed size: the session ends to open again for it
    bool first_person_ = false;
};

}  // namespace ds2
