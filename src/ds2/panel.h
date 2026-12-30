// The mod's panel in the headset, as the session plays it: the menu button that opens it, the right hand that points at it, the
// player's fit and the run's list that it shows and keeps in the mod's folder. The GPU draws it; this file knows nothing of that.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/checklist.h"
#include "core/ideas.h"
#include "core/eyes.h"
#include "core/fit.h"
#include "core/measure_arms.h"
#include "core/pair_pace.h"
#include "core/panel_place.h"
#include "core/rumble.h"
#include "core/sure_press.h"
#include "ds2/file_saver.h"
#include "ds2/picture_form.h"
#include "ds2/player_fit.h"
#include "ds2/rehearsals.h"
#include "render/panel_ui.h"
#include "xr/touch_input.h"

namespace ds2 {

// What `panel list PATH` needs from the disk, taken before any lock: a slow disk, or a name such as CON, would otherwise hold
// up every command and every frame, and a new version of the mod would wait for them.
struct ListRead {
    bool asked = false;  // the request was `panel list PATH`
    bool temporary = false, restore = false;
    std::string why;     // what went wrong with it, or empty
    std::filesystem::path path;
    std::optional<core::Checklist> list;
    std::optional<RehearsalCatalog> catalog;
};

// The controls of a hand that the game is still given as they were, or at rest, in the place of the player's, since the panel closed.
// Each is cleared when that control has come back to what the game has.
struct Withheld {
    bool trigger = false, squeeze = false, thumb = false, stick = false, click = false, primary = false, secondary = false;
};

// Used on the session's thread, except for Command, which any thread may call: both take the same lock.
class Panel {
public:
    using Log = std::function<void(const std::string& line)>;
    // `folder` is the mod's: fit.json is read from it and written to it at each change, and checklist.json is read and has
    // the marks written back. Empty, nothing is read or written there. The fit is made the player's (PlayerFit). The files are
    // written by a thread of the panel's own, a moment after the change, and what is still waiting is written when the panel
    // ends. `write` is how a file is written, for a test that holds the disk.
    explicit Panel(std::filesystem::path folder, Log log = {}, FileSaver::Write write = {},
                   std::optional<RehearsalCatalog> startup = {}, core::UiLanguage first_language = core::UiLanguage::English);
    // Returns once every file changed so far has been written.
    void Flush() { files_.Flush(); }

    // The layout, for the picture that draws it. Create that picture before the first frame of the layout.
    render::PanelUi& ui() { return ui_; }
    // Shows a tab and lays it out, for a picture to warm on, in a place where waiting is harmless.
    void Lay(render::PanelTab tab);

    // A player's copy of the mod: the guide of the first steps opens by itself once the headset has been worn for 3 s, until it
    // was closed once (fit.json remembers). `language` is the PC's, for a player with no fit.json yet.
    void Welcome(core::UiLanguage language);

    // Once per frame, after the controllers were read. `seen` is what the game's menu shows, in any words. `eyes` is where
    // the head is, or none while it cannot be told: a panel that opens has to stand before it. `world`: the player is in the
    // game's world and not on one of its screens. `touched`: his finger on the watch asks for the game's menu. The menu button
    // opens the panel or the game's menu as core::MenuPress says, the other way round at a place of his room (ds2::RoomShown). Leaves
    // `controllers` as the game is to see them: the menu button as a short press of its own, and while the panel is open hands that press and
    // push nothing, keep their poses and keep their fingers as they were before it opened (the game lets go of a piece of cargo
    // when it reads the hand open), but for the trigger: the game's pad reads it, so it is let go, unless the hand holds its piece
    // by the trigger alone. After it closes each control goes back to the player only once it has come back to what the game was
    // given: a finger within 0.15 of it (a trigger that was let go, at once), the thumb to the same, a stick or a button at rest.
    // A hand opened, a grip squeezed for a tab or a stick leaning during the panel is no news to the game. True while it is open.
    bool Follow(xr::ControllerFrame& controllers, const std::optional<core::EyePair>& eyes, std::string_view seen, std::uint64_t now,
                bool world, bool touched = false, bool scene = false);  // `scene`: the game plays one, and the menu button is its own
    // Once per frame, before Follow: how the picture goes in the form of now (ds2/picture_form.h). While it is offered the settings have
    // the group "Compare picture", and from there he goes to the strip: the same plane, lower, with one bar at its foot, on which the
    // stick or the laser changes the form, A marks the best and B brings the panel back. A click on the render scale goes to the same
    // strip, with that setting in place of the forms: there is no need of anything to compare.
    // The period reported by OpenXR and the last view count handed to the game renderer. Zero means unavailable.
    void SetPicture(const PictureNow& now, std::int64_t period_ns = 0, unsigned views = 0, bool larger = false);
    std::optional<PictureForm> TakeBest();  // the form that he marked as the best since the last call, once
    bool comparing() const;                 // the strip is on view
    std::uint64_t GivenAt() const;  // when the game last had the menu button down
    // What the right hand is to feel of the panel since the last time this was asked.
    core::Tick TakeTick() { return std::exchange(tick_, {}); }
    core::PanelPlane plane() const { return plane_; }
    void Drew() { submitted_page_ = ui_.page_picture(); ++drawn_; }
    bool CanKeep() const { return submitted_page_ && submitted_page_ == ui_.page_picture(); }
    void NoteTips(const core::TipMemory& learned);  // for his file
    void SetWheelTutorial(int stage);
    std::optional<core::RecenterRequest> PendingRecenter() const;
    void RecenterResult(core::RecenterResult result);

    // Reads what a request needs from the disk, which is the list of `panel list PATH`; any other request needs nothing. Call it
    // with no lock held, and give what it returns to Command.
    static ListRead ReadList(std::string_view request);
    // `panel`, `panel where NAME`, `panel list PATH`, `panel close` and `panel set KEY VALUE`: one line of JSON. It never reads
    // the disk: `read` is what ReadList gave for this request. `panel` says whether either strip is on view ("comparing"). To compare,
    // `panel where` knows `group.4`, `compare.start`, `compare.form.N`, and on the strip `compare.previous`, `compare.next`,
    // `compare.best` and `compare.back`. The strip of the render scale has that setting's own two names, and `compare.back`.
    // `idea.map.less` and `idea.map.more` are the Off and On of a new thing, in the last group, `group.5` or without pictures `group.4`.
    std::string Command(std::string_view request, ListRead read = {});

    static unsigned HeadsetHz(std::int64_t period) { return core::HeadsetHz(period); }

private:
    void Open(const core::EyePair& eyes);
    void Stand(const core::EyePair& eyes);
    void Compare(bool strip, std::optional<std::size_t> alone = {});
    void Choose(PictureForm form);
    void PlayerRows();
    std::string PlayerScaleHint(core::FitKey key) const;
    void UpdatePlayerImage();
    void UpdatePlayerRate(unsigned hz);
    std::string PlayerImageTold() const;
    void PerformanceRows();
    void UpdatePerformance(std::uint64_t now);
    bool ShowingPerformance() const;
    std::string PerformanceTold() const;
    std::size_t performance_begin_ = 0;
    std::uint64_t next_performance_ = 0;
    std::int64_t period_ns_ = 0;
    unsigned player_hz_ = 0;
    unsigned views_sent_ = 0;
    bool larger_ = false;
    PictureForm player_choice_ = kFirstForm;
    std::string_view player_image_hint_;  // translated literals of the saved choice, empty for AMD FSR
    static std::size_t PlayerGroup(core::FitKey key);
    void PlayerAction(std::size_t row, bool more);
    bool ProblemChanged();
    std::size_t player_rows_ = 0;
    std::size_t turn_mode_ = 0;
    float last_turn_speed_ = 90;  // restore the speed in use before switching to snap turn
    unsigned problem_version_ = 0;
    void OfferIdeas();
    void TurnIdea(core::Idea idea, bool on);
    void RefreshPicture();
    void LayPicture();
    void Act(const render::PanelAction& action);
    void Refresh();
    void Changed(core::FitKey key);
    void ChangeWheelTutorial(int stage);  // the caller holds lock_
    void SetLanguage(core::UiLanguage language);
    void ArmRow();
    void ArmAction(render::PanelAction::Kind action);
    void ReadArms(const xr::ControllerFrame& controllers, const std::optional<core::EyePair>& eyes, std::uint64_t now);
    void SaveFit();
    void SaveList();
    void Say(const std::string& line) const;
    std::string Report() const;
    std::string Where(std::string_view name) const;
    std::string Use(ListRead read);
    void InstallRehearsals(RehearsalCatalog catalog);
    bool SelectRehearsal(std::size_t selection);
    bool Reviewing() const;
    std::string Set(std::string_view key, std::string_view value);

    std::filesystem::path folder_, list_path_;
    Log log_;
    mutable std::mutex lock_;
    render::PanelUi ui_;
    render::PanelView view_;
    core::Fit fit_;
    core::MeasureArms arms_;
    HeightReference height_{};
    std::optional<core::RecenterRequest> recenter_;
    std::uint64_t recenter_id_ = 0;
    std::optional<bool> recentered_;
    std::vector<core::FitKey> rows_;
    std::optional<core::Checklist> list_;
    struct KeptList {
        std::filesystem::path path;
        std::optional<core::Checklist> list;
    };
    std::optional<KeptList> kept_list_;
    std::optional<RehearsalCatalog> rehearsals_;
    std::size_t rehearsal_ = 0;  // zero denotes the ordinary checklist
    KeptList ordinary_{};
    // Only the review plan chosen at startup. Its file holds the verdicts, never the times.
    struct Review {
        std::string id;
        unsigned revision;
        std::map<std::string, std::string> at;
    };
    std::optional<Review> review_;
    core::MenuPress menu_;
    std::optional<render::PanelPlace> left_;  // where the player closed it last
    core::PanelPlane plane_{};
    PictureNow picture_{};
    std::string FormTold() const;  // what the strip and the group say of the form in use, for trials: its facts, its state, its hint
    PictureForm form_ = kFirstForm;  // the one in use, as the layout shows it
    std::optional<PictureForm> best_;        // marked, and not taken yet
    bool saved_ = false;                     // he marked the form in use: the strip says so until it changes
    bool comparing_ = false, low_ = false;   // the strip in the place of the panel, and the plane where the strip has it
    std::optional<std::size_t> alone_;       // the row that it changes, and not the form
    std::vector<core::Idea> ideas_;          // those with a row, the last of the settings: the group "New", after the one that compares pictures
    bool open_ = false;
    bool shown_ = false;  // the last frame was the panel's: neutral hands, though it may have been closed since
    // A lost click ends off the panel. Only a known release can arm the next press.
    struct Press {
        bool down = false, waiting = false, cancelled = false;
        bool Follow(bool available, float value, float on = .5f, float off = .5f) {
            const bool was = down;
            available = available && value >= 0 && value <= 1;
            cancelled = was && !available;
            waiting = !available || (waiting && value >= off);
            down = !waiting && (was ? value >= off : value > on);
            return down && !was;
        }
    };
    Press click_, accept_, back_, left_grip_, right_grip_;
    bool panel_click_ = false;  // this pull began while the panel was visible
    // Each hand as the game was given it in the last frame before the panel opened, and what the game is shown of its fingers while it is open.
    std::array<xr::HandInput, 2> before_{}, frozen_{};
    std::array<Withheld, 2> withheld_{};
    std::string hovered_;
    std::optional<std::array<float, 2>> pointer_;
    std::uint64_t last_ = 0;
    bool player_ = false;        // a player's copy, not development's
    bool known_player_ = false;  // a fit.json was loaded
    bool keep_fit_ = false;      // the player's existing file could not be loaded
    bool welcome_ = false;       // the guide has still to open by itself, or is open for the first time
    std::uint64_t worn_since_ = 0;
    core::Tick tick_;
    std::atomic<std::uint64_t> drawn_ = 0;
    std::uint64_t submitted_page_ = 0;  // XR thread only, reset at each opening and change of plane
    FileSaver files_;  // the last: it ends first, and writes what is waiting while the rest is still there
};

}  // namespace ds2
