// The game draws one eye of a pair, the left and the right one in turn, and the mod makes the other (render/eye_build.h). A form of the
// picture in the experimental mode, which comes and goes while the game runs (ds2/picture_form.h). Frames in which that goes wrong are
// drawn with both eyes, as without it.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "core/live.h"
#include "core/pose.h"
#include "decima/eye_pair.h"
#include "decima/eye_records.h"
#include "decima/sky_motion.h"
#include "ds2/eyes.h"
#include "render/build_frame.h"

namespace ds2 { struct HandsNow; }

namespace ds2::one_eye {

bool Asked();  // from any thread: the form of now draws one eye, and the card has room for its pictures
// The render thread, first for each pair: whether it goes by what is below. Goes() is the last answer, for the rest of the same pair: the form
// may change in between. When it stops nothing of it is left, and it begins anew the next time. `may`: false for a pair that needs both
// eyes whatever the form is.
bool Begin(bool may = true);
bool Goes();
// One field for both eyes, as wide as the two together. The game chooses the snow on far rocks and the far shadows by the field of the view
// that it draws: with a field of its own each eye had other mountains, and they blinked. Unchanged while the option is off, and once he
// has been on a ride for three seconds: that picture needs no pixels at the sides that nobody sees. Not in a walk or while a hand is quick,
// which come and go: each change of the field makes the game choose again, and the picture was a third sharper and then softer for it.
// The lens goes on saying what each eye had, for the headset is shown no more than that: spread over the common field its pixels were coarser.
EyeLens SameField(EyeLens lens);
// Null when the mod goes. own.single 2 (default) keeps one eye on foot, on a ride, in rain, through quick turns and with either hand in view.
// Both eyes start the histories after a cut or a missed pair and cover any time the maker is unavailable. The trials can ask for both throughout
// (own.single 0) or the changes of R42 (1). The motion, near-arm and rain rules below describe that comparison, unless explicitly forced.
// own.step 0: the kind of a pair changes two pairs
// before its size, as until R39; 2: pairs with both eyes have the lone eye's size too. own.field 1, as it starts: no common field, each eye keeps its
// own, so that 24 % more pixels lie side by side with his lens and nothing changes on the way between the kinds. The outer strip that only the made
// eye sees is then as old as its own last picture. He had it on in his test of 25 December, from 8:35. 0: the common one, as until R40.
// own.light 0: strands of light, sparks and gleams come from the drawn eye, as until R39 (EyeBuild::PreferOwn).
// own.hidden 0: at a change between two eyes and one, what is hidden is tested with the wrong lens for a frame, as until R40 (decima/hidden_before.h).
// own.edge 0: the edges of near things in the made eye as until R40, with the mends of eye_build.hlsl left out (EyeBuild::KeepEdges).
// own.rain 0: one eye also while it rains, as until R40. A strand of rain has no depth of its own, so the made eye showed the drawn one's strands at the
// place of what is behind them. 2: force both eyes in rain even with own.single 2, for a trial.
// own.quick: metres a second of a hand in view above which both eyes are drawn, for a trial. It stays at .5, for a higher one is no way to more pairs
// with one eye. Before R41 nobody counted how often a hand is the reason (Counts::whys). Played again over his motion log of 26 December it looks like
// the most frequent one (ESTIMATED).
// own.sky 1: the sky of the made eye has no depth, as that of the drawn one (EyeBuild::ClearSky). 0, as it starts: as until R41, a thing 100 km away.
// own.fill 1: a place that no picture shows gets the depth of what its colour was painted from (EyeBuild::FillWithOwnDepth). 0, as it starts: as until
// R41, that of what stands beside it in the row, even where the colour came from the column.
// own.room 0: how fast a hand goes is measured in the axes of the body of this update, as until R41. The arms were posed from the body of the update
// before, and he turns in steps: a hand at rest far before him seemed to go at 1 m/s in each larger one, and both eyes were drawn for it.
// own.empty 0: how fast an empty hand goes is measured 70 cm before it, where a gun would end, and it counts as quick for 200 ms after, as until R41.
// 1, as it starts: at its fingertips, and for 100 ms. In his 19 s of 26 December that, with own.room, takes a third off its pairs (CALCULATED).
// own.near 0, as it starts: an arm at rest in view is drawn with one eye, for the pace (drawing both eyes would cost as much as "Sharper all over"
// again). 1: both eyes while an arm or the frame on his back is well in view, also at rest. His chest and legs ask for nothing: he
// looks at the ground too often, and nobody saw crumbs there. With 0 the made eye has crumbs and strokes
// at their outlines, for the ground beside them is another one for each eye, and no mend took all of them away (runs S054 and S055).
// A hand was that far in view in 24 % of his test of 26 December (CALCULATED from its motion log).
// own.steps 0: the own way of a hand is that of one pixel, as until R41, and one below a step of the game's half floats counts as none: with one eye a slow
// glove was led up to a third of a pixel aside, twice a pair. Beside "Crisper middle" gloves had 14 to 18 % less fine detail and sleeves 28 % less, while
// what stands still had -8 to +8 % (run S055, trial 2). 1, as it starts: the mean of nine places on it (sky_motion.hlsl).
// Gloves then had 3 to 7 % less fine detail than there, with 0 11 to 28 % (MEASURED, S027, trial 1, the same place of each picture). Sleeves stay softer.
// own.leaps 0: the drawn eye grows step by step, three seconds each, as until R41. 1, as it starts: at once to what the card has room for (core::PairShare).
// own.yield, only with own.near 1. 0: both eyes for an arm at rest in view, whatever the pace. 1, as it starts: where they make the pairs late for
// 1.6 seconds, that arm gives way until it has gone (core::RestingArm). A quick hand, a walk, a fast turn, rain and a ride ask for both as before.
// own.each 0, as it starts: a quick hand asks for both eyes while anything of him is in view, his chest or his other hand too. 1: an empty one only while
// it is in view itself, from its elbow to its fingertips, or 12 cm beside. Of what holds something, the old rule stands. SEEN with 1: a hand that came in
// fast had no sleeve in the made eye for a pair, cut off upright behind the thumb; with 0 it was whole (run S056).
// own.across: an eye drawn alone may be wider than its tile, for the other half of what the game draws into is empty then. 0, as it starts:
// no, it is as large as each of both eyes. 1: as wide as the card has time for (LoneSizeOf), as in R40 and R41; the sun is then an oval, and as both eyes take over
// it shrinks in one of them (SEEN, S057), while the gain in fine detail is within what two visits differ. Another number: that many times
// its tile. Only with own.field 1, and only while the larger DLSS makes the eyes: that one alone has room for it. With a head that never rests, 9 to 18 %
// less fine detail than with both eyes drawn, and 16 to 22 % less as wide as its tile (S058, trials 006 and 005).
// own.arms 1 or 2: where the mod knows how both arms went from picture to picture (ds2/drawn_body.h), the made eye takes them along that way
// (render/eye_build.hlsl, OnArm), and a walk and, with 1, a quick hand keep one eye. 2, as it starts. 0: nobody is told and both ask for both eyes. Still both
// then: for 150 ms and four pictures after an arm came into view, for the made eye has never seen that sleeve; while more of a sleeve comes in fast over the
// edge of the picture; where an arm bent more between two pictures than its known way holds for; for a hand that holds something, for an arm that stops short of
// its controller, where one of the last four pictures could not be told where they were, and in a walk while his chest, his legs or the frame on his back are in view.
void Hear(const live::Host* host);
void Ready(bool made);              // from any thread: the other eye can be made from pictures of the size of now
bool HasPictures();                 // from any thread: what makes it is on the card
bool KeepsItsLight();               // from any thread: what the made eye itself saw last of a light in the air stays there
bool KnowsWhatHid();                // from any thread: own.hidden
bool KeepsEdges();                  // from any thread: own.edge
bool Leaps();                       // from any thread: own.leaps
bool MeansHands();                  // from any thread: own.steps
bool SkyHasNoDepth();               // from any thread: own.sky
bool FillsWithOwnDepth();           // from any thread: own.fill
bool MeasuresInRoom();              // from any thread: own.room
bool EndsAtFingers();               // from any thread: own.empty
bool EachHandForItself();           // from any thread: own.each
bool KnowsArms();                   // from any thread: own.arms
void LimbsTold(const core::LimbsPosed& limbs);  // the render thread, for each picture: what its maker is told of his arms
void Missed();                       // from any thread: a pair could not be made whole, so the next ones are drawn with both eyes
void Riding(bool on);               // from the thread of the camera
void PairLasts(double seconds, float busy = -1);  // from any thread: the time that a pair has, for own.yield and own.relief. 0: not known, and nothing gives way. `busy`: ShareWatch's
void Rained(std::uint64_t now);     // from any thread: rain falls where he is (GetTickCount64)
// From the thread that poses the arms, after each time. What goes along with the player and would tear in the made eye while he walks: lines
// from joint to joint in the axes of his head (right, up, backwards), in metres. `holds`: a thing in a hand, whose size nobody knows here.
// While none of it can be seen by either eye, nor soon, a walk is drawn with one eye too. `quick`: metres a second of the fastest hand in view, or of
// what it holds, past his head. For that both eyes are drawn: of a thing that turns so fast the made eye has one side in old pictures only.
using Line = std::array<core::Vec3, 2>;
bool InView(std::span<const Line> lines);  // from any thread: any of it is in the picture, or as far beside it as an arm counts
void Arms(std::uint64_t now, std::span<const Line> lines, bool holds, float quick = 0, std::size_t legs = 0);  // the last `legs` lines ask for nothing at rest
// Of each arm, how far it is outside what the eyes see, as in `Arms`, and whether the mod knows where it is in the picture. `more`: anything else of him may be seen.
struct ArmNow { float outside; bool known; };
float Beside(std::span<const Line> lines);  // from any thread
void ArmsKnown(std::uint64_t now, const std::array<ArmNow, 2>& arms, bool more);  // after Arms, from the same thread
void TellArms(std::uint64_t now, const HandsNow& hands);  // the same, from the posed body: both arms, his chest and his feet

enum class Way : std::uint8_t { Both, Left, Right };
struct Turn {
    std::uint32_t serial = 0;  // the renderer's count of frames
    Way way = Way::Both;
    std::array<float, 2> game{}, shift{};  // in pixels: what the game chose, what the frame was drawn with
    std::array<decima::ViewFrustum, 2> eyes{};  // left first, both of them always
    std::array<std::array<float, 4>, 2> spans{};  // as shown: tangents, left, right, bottom, top
    std::array<std::array<float, 4>, 2> own{};    // what the headset is shown of them
    double seconds = 0;
};

// The render thread, in this order in each frame. Which eyes the next pair is drawn with, and how both of them see. `follows`: a pair
// was drawn just before it.
Way Choose(const decima::EyeViews& eyes, const std::array<core::Frustum, 2>& fields, bool follows, const std::optional<std::array<core::Frustum, 2>>& own = {});
inline constexpr float kWidest = 1.5f;  // tiles: as many pixels as the larger DLSS makes side by side, and as the headset's image has
// From any thread. What the pixels go to that the card has time for: `share` squared is their part of a whole eye's (ShareWatch), `least` the part
// of its height that the player chose. First the width, up to half as much again: the game's picture keeps its size, so the pairs of both kinds
// have one size, and nothing new is asked of the card's memory. Only then the height, where that has room (MostEyeScale). SEEN in the simulator on 26 December.
struct LoneSize {
    float height = 1, tiles = 1;  // parts of the whole height, and how many tiles of that height's size the eye is wide
};
LoneSize LoneSizeOf(float share, float least);
// Right after Choose: how wide the eye of that pair is drawn, in pixels, where both together are `both` wide. 0: as its tile. `share`: 0 when a
// trial holds the size.
std::int32_t LoneWidth(std::int32_t both, float share, float least);
float MostShare(float most, float least);  // from any thread: what ShareWatch may find. Both of the height: what the memory has room for, and what he chose
// From any thread: whether the larger DLSS could make the eyes of a pair. One that it refused `wide` is not tried again, and with its tile it goes on.
void Enlarged(bool made, bool wide = false);
// The shift inside a pixel. An eye in turn has a row of its own, because every second one of the game's falls into the same half of it.
std::array<float, 2> ShiftOf(std::array<float, 2> game);
void Number(std::uint32_t serial);
// Once per pair handed to the renderer: both records, or the left tile alone as the game's first and single view.
decima::EyeSourceSet Sent(decima::EyeRecords& pair);
void Drew(std::uint64_t draw);  // the number that the picture of this pair carries from here on
void Rest();  // the pairs end, or something else came between two of them
std::optional<Turn> TurnOf(std::uint32_t serial);
bool Single(std::uint64_t draw);  // from any thread: that pair was drawn with one eye. 0, a picture that nobody can place: the last pair was
bool Alone();  // from any thread: the newest one is, or the next but one will be, which goes by the size that is told now
bool OneSize();  // from any thread: both kinds of pairs have the lone eye's size

// The way of the motion vectors of frame `now` and how DLSS remembers it. Each eye has a history of its own there.
struct Motion {
    std::optional<decima::sky::Transfer> way;
    bool forgets = true;  // DLSS starts anew
    std::array<std::optional<render::BuildFrame::Lead>, 2> leads{};  // as BuildFrame has them, left eye first
};
Motion MotionOf(const Turn& turn, const decima::sky::Stereo& now, const std::optional<decima::sky::Stereo>& last,
                const std::optional<decima::sky::Stereo>& older, decima::dlss::Size drawn, const decima::dlss::Constants& left,
                const decima::dlss::Constants& right);
// Moves the shift that DLSS is told to the one that the frame was drawn with. False: the game's own number is not where it was expected.
bool Tell(decima::dlss::Constants& constants, const Turn& turn);
std::optional<render::BuildFrame> FrameOf(const Turn& turn, const decima::sky::Stereo& now, const Motion& motion, decima::dlss::Size drawn);

inline constexpr std::size_t kReasons = 16;  // to draw both eyes
struct Counts {
    std::uint64_t single, both;  // pairs sent while one eye was selected, including waits and scene cameras
    const char* why;  // the last pair had both eyes, or ""
    bool his;         // for what the player did or because both keep the pace, and not because the form is still on its way
    float arms;       // metres from what Arms told to the nearest place that an eye sees; below zero inside it
    std::uint64_t yields;  // how often an arm at rest gave way to the pace (own.yield)
    std::uint64_t reliefs; // how often the pace changed the count of eyes, both ways (own.relief)
    // Of the pairs with both eyes, how many had them for what: one reason for each, so that `both` is their sum. Of two at once the first is told, in
    // the order rain, a ride, a turn, a hand, a walk. A pair whose size was told for both eyes counts for what was the case then, two pairs earlier.
    struct Why { const char* what; std::uint64_t pairs; };
    std::array<Why, kReasons> whys{};
    int views = 0;  // last submission in any form, 0 when there is no pair
    std::uint64_t other = 0;  // pairs with both views submitted in other forms
};
Counts Counted();

}  // namespace ds2::one_eye
