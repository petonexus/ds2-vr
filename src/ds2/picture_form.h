// The player's image type is remembered in Fit. The development panel and game set picture.form compare types in one session.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/live.h"

namespace ds2 {

// The number is that of `picture.form`. 1 is left for a stronger distance.
enum class PictureForm : std::uint8_t {
    Today = 0,   // both eyes drawn, their middles through a DLSS of their own. What every opening started with up to R39: a trial's, to compare with
    OneEye = 2,  // one eye drawn in turn (ds2/one_eye.h), as large as the player chose
    Whole = 3,   // as today, and DLSS makes the whole of each eye once more in place of its middle, as large as the headset's image shows it
    Sharp = 4,   // as today, and the middle stands pixel for pixel on the headset's image (render/middle_ways.h)
};
// Default for a new profile and for trials. Keep FIRST in tools/picture_forms.py in sync.
inline constexpr PictureForm kFirstForm = PictureForm::Sharp;
inline constexpr std::array kPictureForms{PictureForm::Sharp, PictureForm::Whole, PictureForm::OneEye};  // those that he may choose, in the order in which the panel goes through them

void HearPictureForm(const live::Host* host);  // null when the mod goes
// From any thread. Whichever spoke last counts: ChoosePictureForm, or another number in `picture.form`. One that names no form changes nothing.
PictureForm CurrentPictureForm();
void ChoosePictureForm(PictureForm form);
// How large one drawn eye may become, when the player chose `least`. All of it, but in the form with one eye only where the larger DLSS makes the
// shown part of it: through that 100 % has 6 to 9 % more fine detail than 80 (S062, trial 003), through the other none. The first
// step up takes 222 MB of the card until the game closes, so it waits for room beside what the larger eyes keep free.
float MostEyeScale(float least);
std::string_view PictureFormKey(PictureForm form);  // for the log and the report: "today", "sharp", "one_eye", "whole"

// The form Whole takes hundreds of MB of the card, which the game may need. About 618 of them DLSS keeps from the first time until the game
// closes (seen on 24 December 2026). Textures of ours come to it, 157 to 190, and those of today's middles go, about 157: within a second
// when the card is tight, or else after ten. (By calculation.) What it holds already it does not ask for again: that is not free, and nothing
// more is taken for it. All in MB.
inline constexpr std::int64_t kRoomToBegin = 1700;               // free before anything of it was made. So every beginning leaves more than kWindowsPushes
inline constexpr std::int64_t kHeldByDlss = 600, kHeldByUs = 40;  // of that, once made. A little less than measured: rather ask for too much
inline constexpr std::int64_t kOfMiddles = 160;                  // more, when the textures of today's middles are not there to go for it
inline constexpr std::int64_t kTight = 1500;                     // with less free, what another form left goes at once
// Windows pushes memory off the card long before the game uses all that it grants. In 2836 looks of four headset runs (24 and 25 December 2026)
// some of the game's lay outside in 64 % of those with less than 800 MB free, 73 % of those with 800, 32 with 900, 5 with 1000, 2 with 1100, and in 3 of
// 1551 with more. What it pushes may be another program's: then the headset's own work went over the bus, and 30 pairs a second became 7.
inline constexpr std::int64_t kWindowsPushes = 1000;
// Under kRoomToKeep for kShortFor the form ends, and under kRoomToStay at once. The game's textures make room well before (ds2/texture_room.h).
// At an end today's middles are made again, 157 MB, a second before the larger textures go: that has to fit too.
inline constexpr std::int64_t kRoomToKeep = 900, kRoomToStay = 600;
// So much before kRoomToKeep the game's textures begin to make room: the card had it back 3 s later (S063, trial 006), and within 3 s
// his free memory fell by up to 392 MB on 24 December.
inline constexpr std::int64_t kRoomAhead = 300;
inline constexpr std::int64_t kRoomToDrawMore = 1430;  // the same before one eye alone is drawn larger than he chose. What that takes for good must not shut out Whole
// What the form with one eye takes beside its larger DLSS: the pictures from which the other eye is made. His first choice of it in his R39 test
// took 1331 MB, 600 of them DLSS's, and 513 to 558 more than the larger eyes took each later one. Nobody asked for them before they were made.
inline constexpr std::int64_t kOfOneEye = 730;
// The fixed buffers at 1792 x 2016 per eye used 317 MiB before the two passes shared 20.67 MiB.
// Credit less than they use. Leave the rest in the reserve for motion and the larger map's detail.
inline constexpr std::int64_t kPreparedEye = 280;
struct WholeHeld {
    bool dlss = false, textures = false;
    bool middles = true;  // those of today's form, which go for it
    bool turn = false;    // the pictures of one eye drawn in turn
    bool back = true;     // DLSS has made the crisper middle in this size, or cannot: the way back asks a full card for nothing more of it
    bool prepared = false;  // the maker's fixed buffers have already been counted in the card reading
};
constexpr std::int64_t RebuildRoom(WholeHeld held) { return held.turn ? 0 : kOfOneEye - (held.prepared ? kPreparedEye : 0); }
constexpr std::int64_t RoomFor(WholeHeld held, PictureForm form = PictureForm::Whole) {
    return kRoomToBegin - (held.dlss ? kHeldByDlss : 0) + (held.textures ? -kHeldByUs : held.middles ? 0 : kOfMiddles) +
           (form == PictureForm::OneEye ? RebuildRoom(held) : 0);
}

// Whether the form may go on, from what is free. While it is chosen and the card is full it waits and comes by itself: the room has to last, so
// that it does not come and go with every megabyte. For one thread, about once a frame.
class WholeRoom {
public:
    static constexpr std::uint64_t kLasts = 3000, kShortFor = 3000, kRests = 30000;  // ms: room before it comes by itself, short before it ends, after it ended
    static constexpr unsigned kCrowds = 2;  // times that it goes for a crowded card. After that only a new choice brings it back
    enum class State : std::uint8_t { Off, Unknown, Waits, On };
    // `chosen`: the form that he wants. Another one that takes room begins as anew. `crowded`: other programs keep the card busy (ds2/card_crowd.h).
    // Without its way back it waits, and gives way if it had begun (the picture has another size): an opening shows the crisper middle for its first pairs, whatever form it starts with. DLSS takes about 340 MB for
    // that, and a card that was full enough to end the form would not have had them (by calculation; his sessions so far all began with middles).
    State See(PictureForm chosen, std::optional<std::int64_t> free, WholeHeld held, bool crowded, std::uint64_t now, bool recent = true);
    bool FirstWait() const { return state_ == State::Waits && !rests_; }
    bool MayReuseTile() const { return state_ == State::Waits && continuing_; }
    bool MayStartTile(std::uint64_t now) const {
        return FirstWait() || (state_ == State::Waits && tile_since_ && now >= tile_since_ && now - tile_since_ >= kLasts);
    }

private:
    State state_ = State::Off;
    PictureForm form_ = PictureForm::Today;
    std::uint64_t since_ = 0, rests_ = 0;  // ms: how long it has had room, or been short of it. 0: not. And until when it rests
    std::uint64_t tile_since_ = 0;  // sustained room for reconstruction alone after a pressure stop
    bool continuing_ = false;  // a working reconstruction survived the loss of optional detail
    unsigned crowds_ = 0;
    bool crowded_ = false, first_ = false;  // the last: it waited for the way back alone, not for room
};

// One thread, about once a frame. `free` none: nobody knows, and it does not begin.
void TellCardRoom(std::optional<std::int64_t> free, bool crowded, std::uint64_t now, std::optional<std::uint64_t> read_at = {});
bool MayPrepareEye();  // the maker can start while the larger map still waits
// The full-size credit was measured only at 3584 x 2016. Smaller buffers may start, with the entire reserve until first use.
void EyePrepared(std::uint64_t now, bool measured = true);  // zero on release
void EyeUsed(std::uint64_t now);      // the first single eye made with them
void HoldWholeEyes(WholeHeld held);           // the render thread: what of the form is on the card. DLSS's part outlives the mod's own stop
void HoldWayBack(bool made);                  // the same of that part alone, as the hooks begin
void RefuseWholeEyes(std::string_view why);   // from any thread: DLSS or the card made nothing of them. Not tried again in this session
// A failed maker is independent of the optional larger DLSS image. Only a different selection retires the request.
std::uint64_t EyeBuildRequest();
void RefuseEyeBuild(std::uint64_t request);
bool EyeBuildFailed();
bool CardTight();                             // from any thread: so little is free that what another form left on the card goes at once
bool WholeEyesFit();                          // from any thread: the form is chosen, and there is room
bool LargerEyeFits();                         // the same for one eye drawn in turn, which has as much of DLSS as Whole and in the same places
// Width and height of an eye as DLSS gives it out now, whatever he chose; `own`: of the game's picture. From any thread.
std::array<unsigned, 2> EyePixels(std::array<unsigned, 2> own);
bool WholeEyesShort();                        // from any thread: it is chosen, and the picture is that of Sharp all the same
bool OneEyeAtSize();                          // reconstructing at the chosen output while the optional larger DLSS image is unavailable
bool OneEyeShort();                           // neither that path nor a larger output is available
bool KeepEyeOnScreen();  // keep a resident maker idle across a menu and a brief wait for the next reading
struct WholeNeeds {
    std::int64_t free = 0, needs = 0;  // MB, when the room was last looked at. For a card that nobody can read both are 0
    bool refused = false;              // by DLSS or the card, not for want of room
    bool build_failed = false;         // the second view cannot be reconstructed at either size
    bool operator==(const WholeNeeds&) const = default;
};
WholeNeeds WholeEyesNeed();
std::int64_t RoomToHave();     // from any thread: MB that the form of now needs free. Less, and the game's textures have to make room. 0: nobody can read the card
std::string WholeEyesReport();  // for the record: asked, on, refused, why, and the numbers behind it

// What the panel says beside the name of the form.
struct PictureNow {
    bool offered = false;   // the mod makes the frames between two pairs. Without it there is nothing to compare
    bool changing = false;  // the picture is not whole in the new form yet
    bool both = false;      // the form draws one eye, but just now the game draws both: an arm in view on a walk, a ride, a fast turn
    bool full = false;      // the form is not to be had just now: the picture is that of Sharp
    WholeNeeds room{};      // and why
    unsigned pairs = 0;     // drawn by the game in the last second
    int card = -1;          // percent of the time that the card works, or below 0 while nobody knows
    int drawn = 0;          // percent of its size at which the game draws an eye
    std::array<unsigned, 2> drawn_px{}, dlss_px{}, headset_px{};  // width and height of one eye: as the game draws it, as DLSS gives it, as the headset takes it. Zero: not known
    std::array<unsigned, 3> measured_px{};  // measured left width, right width and height at the upscaler input. drawn_px is an estimate.
    bool ofxr_loaded = false;  // A layer was detected in this process. It need not be generating frames.
    std::array<unsigned, 2> measured_single{};  // one actual input, width and height. Never assign pixels to the reconstructed eye.
    unsigned pico_limit = 0;  // temporary ceiling, in percent. A voluntary low scale has no ceiling here.
};

// When a form is whole after a change, and when it draws both eyes in place of one. For one thread, about once a frame.
class PictureWatch {
public:
    // `alone`: the newest pair has one eye. `his`: it has two for what the player does, so that waiting for one would never end.
    PictureNow Of(std::uint64_t now, PictureForm form, bool alone, bool his);

private:
    PictureForm form_ = PictureForm::Today;
    std::uint64_t since_ = 0, whole_ = 0, both_since_ = 0;  // ms, 0: never
};

}  // namespace ds2
