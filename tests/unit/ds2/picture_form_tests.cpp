// The form of the picture changes while the pairs go on: from both eyes to one in turn and back, and nothing of the one is left in the other.
#include "ds2/picture_form.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>
#include "ds2/eyes.h"
#include "ds2/one_eye.h"
#include "ds2/own_frames.h"
#include "ds2/texture_room.h"
#include "render/middle_ways.h"
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_room.h"
#endif

namespace {

using namespace ds2;
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "picture form: %s\n", why);
    std::exit(1);
}

std::atomic<double> g_asked = -1, g_single = 1;
const std::atomic<double>* Value(const char* name, double first) {
    if (!std::strcmp(name, "picture.form") && g_asked < 0) g_asked = first;  // as the game's live numbers begin
    return !std::strcmp(name, "picture.form") ? &g_asked : !std::strcmp(name, "own.single") ? &g_single : nullptr;
}

constexpr std::array<core::Frustum, 2> kOwn{{{-1.2f, 1, -1, 1}, {-1, 1.2f, -1, 1}}};
std::uint32_t g_serial = 0;

struct Seen {
    one_eye::Way way;
    bool turn;    // DLSS is told of the eyes in turn
    bool common;  // both eyes have one field
};
// A pair as the render thread draws it: the head's lens, both eyes, the shift, the number and the picture.
Seen Pair() {
    ++g_serial;
    const auto lens = one_eye::SameField({kOwn, .06f});
    RecordEyeLens(g_serial, lens);
    decima::ViewFrustum eye{};
    eye.axis_forward = {0, 1, 0}, eye.axis_right = {1, 0, 0}, eye.axis_up = {0, 0, 1};
    const auto drawn = *LensOfPair(g_serial);
    const auto way = one_eye::Goes() ? one_eye::Choose({eye, eye}, drawn.fields, g_serial > 1) : one_eye::Way::Both;
    if (one_eye::Goes()) one_eye::ShiftOf({.25f, .25f}), one_eye::Number(g_serial);
    one_eye::Drew(1000 + g_serial);
    Check(one_eye::Single(1000 + g_serial) == (way != one_eye::Way::Both), "each picture knows whether it has one eye");
    Check(one_eye::Single(0) == (way != one_eye::Way::Both), "and so does one that nobody can place");
    return {way, one_eye::TurnOf(g_serial).has_value(), !std::memcmp(&drawn.fields[0], &drawn.fields[1], sizeof drawn.fields[0])};
}
void Watch() {
    PictureWatch watch;
    Check(watch.Of(100, PictureForm::Whole, false, false).changing && !watch.Of(900, PictureForm::Whole, false, false).changing && !watch.Of(900, PictureForm::Whole, false, false).both,
          "larger eyes are whole soon too, and both are drawn all the time");
    Check(watch.Of(1000, PictureForm::Today, false, false).changing && !watch.Of(1800, PictureForm::Today, false, false).changing, "today's form is whole soon");
    Check(!watch.Of(1810, PictureForm::Today, false, false).both, "and both eyes are nothing to tell of there");
    for (std::uint64_t at = 2000; at < 5000; at += 100) Check(watch.Of(at, PictureForm::OneEye, false, false).changing, "one eye is not whole before a pair has one");
    Check(watch.Of(5000, PictureForm::OneEye, true, false).changing && !watch.Of(5700, PictureForm::OneEye, true, false).changing, "and soon after it");
    Check(watch.Of(5710, PictureForm::OneEye, false, true).both && watch.Of(5900, PictureForm::OneEye, true, false).both, "a pair with both is told, long enough to be read");
    Check(!watch.Of(6200, PictureForm::OneEye, true, false).both, "and no longer");
    Check(watch.Of(7000, PictureForm::Today, false, false).changing, "every change begins anew");
    Check(watch.Of(8000, PictureForm::OneEye, false, true).changing, "also while he walks with an arm in view,");
    const auto walks = watch.Of(8800, PictureForm::OneEye, false, true);
    Check(!walks.changing && walks.both, "which has both eyes, and nothing to wait for");
}

std::uint64_t g_now = 1000;
void TellRoom(std::optional<std::int64_t> free, std::uint64_t later = 10, bool crowded = false) { TellCardRoom(free, crowded, g_now += later); }
void ChooseAnew(std::int64_t free) { ChoosePictureForm(PictureForm::Today), TellRoom(5000), ChoosePictureForm(PictureForm::Whole), TellRoom(free); }

bool Says(std::string_view words) { return WholeEyesReport().find(words) != std::string::npos; }

#ifdef DS2VR_WITH_REPLAYS
// The evening on which the form was chosen for 21 minutes and was there for 67 seconds: what DLSS kept of it counted as missing. Second by second
// with what the form takes itself.
void HisEvening() {
    constexpr int kOurs = 190, kTodays = 157;  // MB: the textures of this form, and those of today's middles that go for them within a second
    int asked = 0, on = 0, low = 0, longest = 0, lasts = 0;  // the last: seconds in a row
    bool dlss = false, waits = false;
    TextureReserve reserve;
    int held = 0;  // seconds in a row. The least that the game's textures gave back is there 3 s later
    std::vector<int> refused;
    std::size_t row = 0;
    for (int at = 0; at < kRecordedEnd; ++at) {
        while (row + 1 < std::size(kRecordedRoom) && kRecordedRoom[row + 1].at <= at) ++row;
        const auto& now = kRecordedRoom[row];
        const bool ours = lasts > 0;
        const int free = now.free - (ours ? kOurs : 0) + (lasts > 1 ? kTodays : 0) + (held > 3 ? 770 : 0);
        HoldWholeEyes({dlss, ours});
        ChoosePictureForm(static_cast<PictureForm>(now.form));
        TellRoom(free, 1000);
        held = reserve.Holds({free, RoomToHave(), true, false}, g_now) ? held + 1 : 0;
        lasts = WholeEyesFit() ? lasts + 1 : 0;
        if (lasts) dlss = true, ++on;
        if (now.form == static_cast<int>(PictureForm::Whole)) ++asked;
        if (WholeEyesShort() && !waits) refused.push_back(at);
        waits = WholeEyesShort();
        low = WholeEyesFit() && free < kRoomToKeep ? low + 1 : 0;
        longest = std::max(longest, low);
    }
    const auto told = "on " + std::to_string(on) + " of " + std::to_string(asked) + " s, short for " + std::to_string(longest) + " s, refused " + std::to_string(refused.size()) + " times";
    Check(asked > 1200 && on > asked * 9 / 10, ("the form is there while he asks for it: " + told).c_str());
    Check(longest <= 4, ("and never lets the card fill up: " + told).c_str());
    Check(refused.size() <= 3 && (refused.empty() || refused.front() >= 801), ("before the other place it was never refused: " + told).c_str());
    ChoosePictureForm(PictureForm::Today), TellRoom(5000), HoldWholeEyes({});
}
#endif

// The larger eyes take card memory that the game may need.
void WholeEyesNeedRoom() {
    const auto is = [](bool fit, bool lacks) { return WholeEyesFit() == fit && WholeEyesShort() == lacks; };
    TellRoom(5000);
    Check(is(false, false), "today's form asks for none");
    TellRoom({});
    Check(!CardTight(), "no reading does not report pressure");
    TellRoom(kTight);
    Check(!CardTight(), "ordinary retirement at the threshold");
    for (const int free : {1499, 1, -1, 0}) {
        TellRoom(free);
        Check(CardTight(), "zero MiB free is a known tight budget, just like one MiB over");
    }
    TellRoom(5000);
    ChoosePictureForm(PictureForm::Whole);
    Check(is(false, false) && !one_eye::Asked(), "nothing begins before anyone knows how much is free, and both eyes are drawn");
    TellRoom({});
    Check(is(false, false) && Says("nobody knows"), "also when that cannot be read");
    TellRoom(kRoomToBegin);
    Check(is(true, false) && Says("\"on\": true"), "it begins with enough free");
    TellRoom(kRoomToKeep), TellRoom({}), TellRoom(kRoomToKeep, 60000);
    Check(is(true, false), "what it takes itself does not end it");
    TellRoom(kRoomToKeep - 1), TellRoom(kRoomToKeep, 2900), TellRoom(kRoomToKeep - 1), TellRoom(kRoomToKeep - 1, 2900);
    Check(is(true, false), "nor does a moment with less");
    TellRoom(kRoomToKeep - 1, 200);
    Check(is(false, true) && Says("too little") && Says("\"free_mb\": 899, \"needs_mb\": 1700"), "a card that stays nearly full does, and the record says why");
    TellRoom(5000), TellRoom(5000, 20000);
    Check(is(false, true), "and it does not come and go with every megabyte");
    TellRoom(5000, 10000), TellRoom(kRoomToBegin - 1), TellRoom(5000), TellRoom(5000, 2900);
    Check(is(false, true), "the room has to last,");
    TellRoom(5000, 200);
    Check(is(true, false), "and then it comes back by itself");
    TellRoom(kRoomToStay - 1);
    Check(is(false, true), "a full card ends it at once");
    ChooseAnew(kRoomToBegin - 1);
    Check(is(false, true) && WholeEyesNeed() == WholeNeeds{kRoomToBegin - 1, kRoomToBegin, false}, "with too little free it does not begin");
    ChooseAnew(5000);
    Check(is(true, false), "he may choose it again");

    HoldWholeEyes({true, true});
    ChooseAnew(kRoomToBegin - kHeldByDlss - kHeldByUs);
    Check(is(true, false), "what it holds already it does not ask for again");
    HoldWholeEyes({true, false});
    ChooseAnew(kRoomToBegin - kHeldByDlss - kHeldByUs);
    Check(is(false, true) && WholeEyesNeed().needs == kRoomToBegin - kHeldByDlss, "but for our textures, once they have gone");
    ChooseAnew(kRoomToBegin - kHeldByDlss);
    Check(is(true, false), "which need far less than the first time");
    for (const auto held : {WholeHeld{}, WholeHeld{true, false}, WholeHeld{true, true}})
        Check(RoomFor(held) - (held.dlss ? 0 : 618) - (held.textures ? 0 : 190 - 157) > kWindowsPushes, "every beginning leaves more than what Windows begins to push at");
    Check(RoomFor({true, false}) <= 1100, "1100 MB are enough once DLSS holds its part");
    HoldWholeEyes({true, false, false});
    ChooseAnew(RoomFor({true, false}));
    Check(is(false, true) && WholeEyesNeed().needs - 190 > kRoomToKeep, "after one eye, whose form has no middles to give back, it asks for theirs too");
    Check(RoomFor({true, true, false}) == RoomFor({true, true}), "but not when all of it is there");
    HoldWholeEyes({});

    RefuseWholeEyes("DLSS refused it");
    Check(is(false, true) && Says("\"why\": \"DLSS refused it\"") && WholeEyesNeed().refused, "DLSS that refused is not asked again, and the record says so");
    TellRoom(5000, 60000);
    Check(is(false, true), "however long he waits");
    ChoosePictureForm(PictureForm::Today), TellRoom(5000);
    Check(is(false, false) && PictureFormKey(PictureForm::Whole) == "whole", "and today's form knows nothing of it");
}

// A game that opens with a form that takes room shows the crisper middle for its first pairs. What DLSS takes for that is there then, before the card
// may be so full that the form has to go back to it.
void TheWayBackComesFirst() {
    for (const auto form : {PictureForm::Whole, PictureForm::OneEye}) {
        const auto there = [&] { return form == PictureForm::Whole ? WholeEyesFit() : one_eye::Asked() && LargerEyeFits(); };
        const auto lacks = [&] { return form == PictureForm::Whole ? WholeEyesShort() : OneEyeShort(); };
        ChoosePictureForm(PictureForm::Today), HoldWholeEyes({}), TellRoom(5000), HoldWayBack(false), ChoosePictureForm(form);
        for (int i = 0; i < 100; ++i) {
            TellRoom(5000, 100);
            Check(!there() && lacks() && Says("the crisper middle comes first"), "it waits for the way back, however much is free and however long");
        }
        HoldWholeEyes({});
        TellRoom(5000);
        Check(there(), "and begins with the next pair once that is there");
        HoldWayBack(false), TellRoom(5000);
        Check(!there() && lacks(), "a picture of another size makes its own way back first");
        HoldWayBack(true), TellRoom(5000);
        Check(there(), "and goes on at once");

        // The headset's thread looks at the card in the menus too, before the game's DLSS is hooked and knows what it holds.
        ChoosePictureForm(PictureForm::Today), TellRoom(5000), ChoosePictureForm(form), TellRoom(5000);
        Check(there(), "nobody said that the way back is missing");
        HoldWayBack(false), TellRoom(5000);
        Check(!there() && Says("the crisper middle comes first"), "the hooks do, and it waits after all");
        HoldWayBack(true), TellRoom(5000);
        Check(there(), "until it is made");

        ChoosePictureForm(PictureForm::Today), TellRoom(5000), HoldWayBack(false), ChoosePictureForm(form), TellRoom(5000), HoldWholeEyes({}), TellRoom(1000);
        Check(!there() && Says("too little"), "it asks for its room all the same");
        TellRoom(5000), TellRoom(5000, 2900);
        Check(!there(), "and that has to last once it was missing");
        TellRoom(5000, 200);
        Check(there(), "before it comes by itself");
    }
    ChoosePictureForm(PictureForm::Today), HoldWholeEyes({}), TellRoom(5000);
}

// A pair with two views can bypass Choose when the requested form is unavailable.
void CheckBothSent(const char* why) {
    const auto before = one_eye::Counted();
    decima::EyeRecords pair{};
    Check(!one_eye::Begin() && one_eye::Sent(pair).count == 2, "an unavailable maker sends the full pair");
    const auto after = one_eye::Counted();
    Check(after.single == before.single && after.both == before.both + 1 && !std::strcmp(after.why, why), "the two views and their reason are reported");
}

// Declining the larger map must not double the work of a card with a functioning single-eye history.
void ARefusalKeepsTheTile() {
    ChoosePictureForm(PictureForm::Today), HoldWholeEyes({}), TellRoom(5000), ChoosePictureForm(PictureForm::OneEye), TellRoom(5000);
    Check(one_eye::Asked() && !OneEyeShort() && RoomToHave() > kWindowsPushes, "one eye is there, and keeps its room");
    RefuseWholeEyes("DLSS refused it");
    CheckBothSent("larger eye refused");
    Check(!one_eye::Asked() && !LargerEyeFits() && OneEyeShort() && render::MiddleWays::OnPixels(0) && render::MiddleWays::OnPixels(1), "both eyes are drawn again, with the crisper middle");
    Check(WholeEyesNeed().refused && Says("\"why\": \"DLSS refused it\""), "the menu can say why");
    Check(RoomToHave() == kWindowsPushes, "and the game's textures need not make room for it any more");
    TellRoom(5000, 60000);
    Check(!one_eye::Asked() && MayPrepareEye(), "reserve reconstruction without trying the refused enlargement");
    EyePrepared(g_now), TellRoom(1500);
    Check(one_eye::Asked() && !LargerEyeFits() && WholeEyesNeed().refused, "a refused enlargement still allows native-sized Performance");
    Check(RoomToHave() >= kWindowsPushes + RebuildRoom({.prepared = true}), "room for motion even when DLSS refuses the map");
    EyeUsed(g_now), HoldWholeEyes({false, false, true, true}), TellRoom(1200);
    Check(one_eye::Asked() && !OneEyeShort(), "a single eye without a larger output");
    Check(RoomToHave() == kRoomToKeep + kRoomAhead, "reserve only the safety margin for a resident reconstruction");
    const auto activity = [] {
        const auto report = WholeEyesReport();
        return report.substr(report.find("\"on_ms\""));  // on_ms, begun and ended_full
    };
    const auto refused = activity();
    TellRoom(450);
    Check(!one_eye::Asked() && !MayPrepareEye(), "no memory override for a refused larger map");
    TellRoom(5000, WholeRoom::kRests), TellRoom(5000, WholeRoom::kLasts);
    Check(one_eye::Asked() && !LargerEyeFits() && activity() == refused, "recovering the tile cannot stop or restart a refused map");

    // A failure of the maker itself is different from the earlier refusal of the optional map.
    const auto old = EyeBuildRequest();
    RefuseEyeBuild(old);
    CheckBothSent("eye reconstruction failed");
    Check(CurrentPictureForm() == PictureForm::OneEye && !one_eye::Asked() && !OneEyeAtSize() &&
          WholeEyesNeed().build_failed && WholeEyesNeed().refused && RoomToHave() == kWindowsPushes &&
          Says("\"build_failed\": true") && Says("\"rebuild_mb\": 0") && Says("\"map_mb\": 0"),
          "the two refusals coexist without a reservation or a change of preference");
    ChoosePictureForm(PictureForm::OneEye), TellRoom(5000, 60000);
    Check(EyeBuildRequest() == old && EyeBuildFailed() && !MayPrepareEye(), "repeated choices and room do not retry a failed maker");
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
    ChoosePictureForm(PictureForm::OneEye), TellRoom(800);
    RefuseEyeBuild(old);
    Check(EyeBuildRequest() != old && !EyeBuildFailed() && !one_eye::Asked() && !MayPrepareEye(),
          "an obsolete failure does not reject the new request or waive admission");
    // At this point only the larger DLSS was refused. Let the existing cache reserve make
    // room for the maker, even while there is still too little free to begin allocating.
    TextureReserve reserve;
    constexpr auto enough = kWindowsPushes + kOfOneEye;
    TellRoom(enough - 1);
    Check(!MayPrepareEye() && OneEyeShort() && RoomToHave() == enough &&
          reserve.Holds({enough - 1, RoomToHave(), true, false}, g_now),
          "one MB short of native reconstruction still asks textures to make room");
    ChoosePictureForm(PictureForm::Sharp);
    Check(RoomToHave() == kWindowsPushes, "leaving Performance drops the native reserve immediately");
    TellRoom(5000), ChoosePictureForm(PictureForm::OneEye), TellRoom(enough - 1);
    Check(RoomToHave() == enough && !MayPrepareEye(), "only the active request can reserve for native reconstruction");
    const auto old_sample = g_now;
    g_now += 2001;
    TellCardRoom(enough - 1, false, g_now, old_sample);
    Check(!MayPrepareEye() && RoomToHave() == kWindowsPushes, "a stale budget cannot request a new native reserve");
    TellRoom(1800);
    Check(MayPrepareEye() && !one_eye::Asked(), "one fresh preparation fits without the larger map");
    EyePrepared(g_now), TellRoom(1500);
    Check(one_eye::Asked() && OneEyeAtSize() && !LargerEyeFits() && !EyeBuildFailed() && WholeEyesNeed().refused,
          "Performance can recover at the selected size while DLSS still declines enlargement");
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
}

// On 28 December the larger DLSS already existed when the player switched from Whole. At first the card was 167 MB short.
void WarmOneEye() {
    // A low sample during preparation has not interrupted a running reconstruction. There is no cooldown to pay.
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
    ChoosePictureForm(PictureForm::OneEye), TellRoom(1900);
    EyePrepared(g_now), TellRoom(599);
    Check(!MayPrepareEye() && !one_eye::Asked(), "no allocation on a critical sample during warmup");
    EyePrepared(0), TellRoom(1900);
    Check(MayPrepareEye(), "resume immediately when only the fixed buffers were warming");
    EyePrepared(g_now), TellRoom(1500), EyeUsed(g_now), HoldWholeEyes({false, false, true, true}), TellRoom(1200);
    Check(OneEyeAtSize(), "use one view before a transient low budget");
    TellRoom(850);
    Check(!one_eye::Asked(), "respect the current reserve on a noncritical dip");
    EyePrepared(0), HoldWholeEyes({}), TellRoom(1900);
    Check(MayPrepareEye(), "a brief low sample above the urgent threshold does not cost thirty seconds");
    EyePrepared(g_now), TellRoom(1500), EyeUsed(g_now), HoldWholeEyes({false, false, true, true}), TellRoom(1200);
    TellRoom(599), EyePrepared(0), HoldWholeEyes({}), TellRoom(1900);
    Check(!MayPrepareEye(), "critical pressure on an active reconstruction still starts a cooldown");
    ChoosePictureForm(PictureForm::Sharp), TellRoom(1900), ChoosePictureForm(PictureForm::OneEye), TellRoom(1900);
    Check(MayPrepareEye(), "choosing a new profile in the panel explicitly restarts admission");
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);

    using enum WholeRoom::State;
    constexpr WholeHeld from_whole{true, true, false}, still_loaded{true, false, true};
    WholeRoom room;
    Check(room.See(PictureForm::Whole, 2359, from_whole, false, 10) == On, "the larger DLSS is in use");
    const auto next = [&](std::int64_t free, WholeHeld held, std::uint64_t now) { return room.See(PictureForm::OneEye, free, held, false, now); };
    Check(next(1623, from_whole, 100) == Waits, "do not allocate the history below the reserve");
    const auto need = RoomFor(still_loaded, PictureForm::OneEye);
    Check(next(need - 1, still_loaded, 2100) == Waits, "the textures were released and must be budgeted again");
    Check(next(need + kRoomAhead - 1, still_loaded, 2200) == Waits, "a small recovery still needs to last");
    Check(next(2165, still_loaded, 2300) == On, "ample room beside a warm DLSS starts one eye without another three seconds");
    Check(next(kRoomToStay - 1, still_loaded, 2400) == Waits, "a sharp drop still protects the card");
    Check(next(5000, still_loaded, 2500) == Waits && next(5000, still_loaded, 2400 + WholeRoom::kRests) == Waits,
          "after a stop even a warm DLSS waits for stable room");
}

// Accounting only. No frames, adapter or D3D device are needed.
void StressReservations() {
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Sharp), TellRoom(5000);
    Check(!KeepEyeOnScreen(), "a different profile keeps no maker on the flat screen");
    ChoosePictureForm(PictureForm::OneEye), TellRoom(1900);
    EyePrepared(g_now), TellRoom(1500), EyeUsed(g_now), HoldWholeEyes({false, false, true, true}), TellRoom(1200);
    Check(OneEyeAtSize() && KeepEyeOnScreen(), "a brief menu preserves a resident reconstruction");
    TellRoom(kRoomToStay);
    Check(KeepEyeOnScreen(), "no forced release on a noncritical sample");
    TellRoom(kRoomToStay - 1);
    Check(!KeepEyeOnScreen() && OneEyeShort() && !MayPrepareEye(), "critical pressure releases a suspended maker even on a flat screen");
    EyePrepared(0), HoldWholeEyes({}), TellRoom(0);
    Check(!KeepEyeOnScreen(), "a fully occupied card is critical too");
    TellRoom(5000);
    Check(OneEyeShort() && !MayPrepareEye() && CurrentPictureForm() == PictureForm::OneEye,
          "a flat stop does not bypass the pressure cooldown or change the profile");
    ChoosePictureForm(PictureForm::Sharp), TellRoom(5000);
    using enum WholeRoom::State;
    for (unsigned mask = 0; mask < 32; ++mask) {
        const bool dlss = (mask & 1) != 0, textures = (mask & 2) != 0, middles = (mask & 4) != 0;
        const bool turn = (mask & 8) != 0, fixed = (mask & 16) != 0;
        const WholeHeld held{dlss, textures, middles, turn, true, fixed};
        const auto map = 1700 - (dlss ? 600 : 0) + (textures ? -40 : middles ? 0 : 160);
        const auto build = turn ? 0 : fixed ? 450 : 730;
        Check(RoomFor(held) == map && RoomFor(held, PictureForm::OneEye) == map + build,
              "a fully held resource never also contributes a partial credit");
        WholeRoom short_by_one, exact;
        Check(short_by_one.See(PictureForm::OneEye, map + build - 1, held, false, 1) == Waits, "one MB short of the full picture");
        Check(exact.See(PictureForm::OneEye, map + build, held, false, 1) == On, "the full picture exactly fits");
    }
    for (const int free : {-256, 0, 599, 600, 899, 900, 901, 1200}) {
        WholeRoom room;
        const auto see = [&](int mb, std::uint64_t t) {
            return room.See(PictureForm::OneEye, mb, {true, true, false, true}, false, t);
        };
        Check(see(5000, 1) == On, "an active picture");
        Check(see(free, 100) == (free < 600 ? Waits : On), "only urgent pressure stops at once");
        Check(see(free, 3099) == (free < 600 ? Waits : On), "no premature stop in the grace interval");
        Check(see(free, 3100) == (free < 900 ? Waits : On), "the exact sustained pressure threshold");
        if (free >= 900) continue;
        const auto stopped = free < 600 ? 100u : 3100u;
        Check(see(5000, stopped + 29999) == Waits && !room.FirstWait(), "no preparation in cooldown");
        Check(see(5000, stopped + 30000) == Waits && see(5000, stopped + 32999) == Waits,
              "even a warm DLSS waits for stable recovery after pressure");
        Check(see(5000, stopped + 33000) == On, "the first legal restart");
    }
    for (int cycle = 0; cycle < 128; ++cycle) {
        HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
        ChoosePictureForm(PictureForm::OneEye), TellRoom(1730);
        Check(MayPrepareEye() && RoomToHave() == 2430, "a fresh entry cannot inherit credit");
        EyePrepared(g_now);
        for (int i = 0; i < 8; ++i) TellCardRoom(1730, false, g_now + i, g_now);
        Check(RoomToHave() == 2430, "the same card reading eight times still does not count");
        TellRoom(1413);
        Check(RoomToHave() == 2150, "fixed buffers only");
        HoldWholeEyes({true, true, false, true}), TellRoom(1950);
        Check(RoomToHave() == 1510 && LargerEyeFits(), "the map fits without spending motion twice");
        EyeUsed(g_now), TellRoom(1450);
        Check(RoomToHave() == 1200, "only normal reserve remains");
        TellRoom(599);
        Check(!MayPrepareEye() && OneEyeShort(), "a late pressure spike disables the maker");
        ChoosePictureForm(PictureForm::Whole);
        Check(RoomToHave() == 1060, "leaving Performance does not hold its reserve");
        EyePrepared(0), TellRoom(2400);
    }
    HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
}

// R45, S096. Only the larger map stopped. When the player left
// the map, the already used maker still fit at the player's chosen size.
void ReturnFromMap() {
    const auto enter = [] {
        EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
        ChoosePictureForm(PictureForm::OneEye), TellRoom(5000);
        EyePrepared(g_now), TellRoom(2000), EyeUsed(g_now);
        HoldWholeEyes({true, true, false, true}), TellRoom(1103);
        Check(LargerEyeFits() && Says("\"rebuild_mb\": 0"), "in play at the larger size with the maker counted");
        TellRoom(897), TellRoom(894, WholeRoom::kShortFor);
        Check(!LargerEyeFits() && KeepEyeOnScreen() && !MayPrepareEye(), "only the existing resources survive on the map");
    };
    // The first non-flat pair can precede the next one-second budget sample.
    enter(), TellRoom(894, 100);
    Check(!one_eye::Begin() && !MayPrepareEye() && KeepEyeOnScreen(),
          "wait for a new sample with the resident maker idle, never draw below the reserve");
    TellRoom(kWindowsPushes - 1, WholeRoom::kShortFor - 101);
    Check(KeepEyeOnScreen() && !one_eye::Asked(), "brief dips do not discard a measured reconstruction");
    TellRoom(kWindowsPushes, 1);
    Check(one_eye::Asked() && OneEyeAtSize() && !MayPrepareEye() && !LargerEyeFits() && Says("\"rebuild_mb\": 0"),
          "return at the exact reserve with no new maker and no larger DLSS");
    // After that first return, alternating by one MB must not restart the four-pair history with every reading.
    TellRoom(kWindowsPushes - 1, 1000);
    Check(!one_eye::Asked() && KeepEyeOnScreen(), "a second dip stops drawing while the measured maker waits");
    TellRoom(kWindowsPushes, 1000);
    Check(!one_eye::Asked() && KeepEyeOnScreen(), "one marginal reading cannot restart a second time");
    const auto sample = g_now;
    TellCardRoom(kWindowsPushes, false, g_now += 100, sample);
    Check(!one_eye::Asked() && KeepEyeOnScreen(), "another refresh is not another budget reading");
    TellRoom(kWindowsPushes, 900);
    Check(OneEyeAtSize() && !MayPrepareEye() && !LargerEyeFits(), "two consecutive readings confirm a narrow recovery");
    TellRoom(kWindowsPushes - 1, 1000);
    TellRoom(kRoomToKeep + kRoomAhead, 1000);
    Check(OneEyeAtSize() && !LargerEyeFits(), "ample reserve still resumes the measured maker immediately");
    for (int i = 0; i < 4; ++i) {
        TellRoom(kWindowsPushes - 1 + i % 2, 1000);
        Check(!one_eye::Asked() && !MayPrepareEye() && CurrentPictureForm() == PictureForm::OneEye,
              "repeated crossings cannot alternate the rendering path or change the profile");
    }
    Check(!KeepEyeOnScreen(), "unconfirmed crossings cannot renew the idle interval");
    enter(), TellRoom(894, WholeRoom::kShortFor);
    Check(!KeepEyeOnScreen() && !one_eye::Asked(), "sustained pressure must release the idle maker");
    EyePrepared(0), HoldWholeEyes({true, true, false, false}), TellRoom(1683);
    Check(!one_eye::Asked() && !MayPrepareEye() && Says("\"rebuild_mb\": 730"),
          "a released maker cannot spend its old credit or bypass the rest");
    enter(), TellRoom(894, 10, true);
    Check(!KeepEyeOnScreen() && !one_eye::Asked(), "other programs need the card now");
    enter(), TellRoom(kRoomToStay - 1);
    Check(!KeepEyeOnScreen() && !one_eye::Asked(), "critical pressure has no grace period");
    enter(), TellRoom(kWindowsPushes - 1);
    Check(!one_eye::Asked(), "keep the reserve even for an existing maker");
    TellRoom(1309);
    Check(one_eye::Asked() && OneEyeAtSize() && !MayPrepareEye() && !LargerEyeFits(), "an ordinary dip must not double the work after closing the map");
    TellRoom(1398), TellRoom(1683);
    Check(one_eye::Asked() && Says("\"rebuild_mb\": 0") && !LargerEyeFits(), "do not buy the same motion buffers twice");
    TellRoom(5000, WholeRoom::kRests - 500);
    Check(!LargerEyeFits() && one_eye::Asked(), "only the larger map waits thirty seconds");
    TellRoom(5000, 500), TellRoom(5000, WholeRoom::kLasts);
    Check(LargerEyeFits(), "after its own rest the higher detail returns");
    enter(), TellRoom(kRoomToStay - 1), TellRoom(5000);
    Check(!one_eye::Asked() && !MayPrepareEye(), "critical pressure invalidates the earlier permission to reuse");
    enter(), TellRoom(5000, 10, true), TellRoom(5000);
    Check(!one_eye::Asked() && !MayPrepareEye(), "crowding interrupts reuse as well");
    enter();
    EyePrepared(0), HoldWholeEyes({true, true, false, false}), TellRoom(5000);
    Check(!one_eye::Asked() && !MayPrepareEye(), "a lost maker cannot be built in the larger map's rest");
    enter();
    g_now += 3000;
    TellCardRoom(1500, false, g_now, g_now - 3000);
    Check(!one_eye::Asked(), "a stale sample does not cover the reserve");
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
}

void SeparateRoom() {
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
    ChoosePictureForm(PictureForm::OneEye);
    const auto old_full = g_now;
    g_now += 2001;
    TellCardRoom(5000, false, g_now, old_full);
    Check(!LargerEyeFits() && !one_eye::Asked() && !MayPrepareEye(), "a stale high reading cannot admit the entire map");
    TellRoom(5000);
    g_now += WholeRoom::kLasts;
    TellCardRoom(5000, false, g_now, g_now - WholeRoom::kLasts);
    Check(!LargerEyeFits(), "a re-read of the same sample does not complete a sustained recovery");
    TellRoom(5000), TellRoom(5000, WholeRoom::kLasts);
    Check(LargerEyeFits(), "fresh sustained room can still admit the larger map");
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);

    HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
    ChoosePictureForm(PictureForm::OneEye), TellRoom(kWindowsPushes + kOfOneEye);
    Check(OneEyeShort() && RoomToHave() == kRoomToBegin + kOfOneEye, "the full picture still waits for the larger map");
    ChoosePictureForm(PictureForm::Whole);
    Check(RoomToHave() == kRoomToBegin, "leaving one eye releases its reservation before the next reading");
    TellRoom(5000);
    ChoosePictureForm(PictureForm::OneEye), TellRoom(kWindowsPushes + kOfOneEye - 1);
    Check(Says("\"prepare_eye\": false"), "a single missing MB prevents early allocation");
    TellRoom(kWindowsPushes + kOfOneEye);
    Check(Says("\"prepare_eye\": true") && Says("\"rebuild_mb\": 730") && Says("\"map_mb\": 1700"),
          "the maker can start before the map, with both parts still in the reserve");
    const auto old = g_now;
    TellCardRoom(1800, false, g_now += 2010, old);
    Check(!MayPrepareEye(), "a stale reading cannot start the maker");
    TellRoom(1800);
    Check(MayPrepareEye(), "the same reading taken now is enough");
    EyePrepared(g_now);
    TellCardRoom(1800, false, g_now + 1, g_now);
    Check(RoomToHave() == 2430, "a reading in progress before the allocation does not count the buffers");
    TellRoom(1483);
    Check(MayPrepareEye() && one_eye::Asked() && !LargerEyeFits() && RoomToHave() == 2150 && Says("\"rebuild_mb\": 450"),
          "count the fixed buffers once, still reserve motion and the full map");
    HoldWholeEyes({true, true, false, true});
    TellRoom(1900);
    Check(one_eye::Asked() && !MayPrepareEye() && RoomToHave() == 1510, "ready is not yet a reconstructed view");
    EyeUsed(g_now);
    TellCardRoom(1900, false, g_now + 1, g_now);
    Check(RoomToHave() == 1510, "motion must also appear in a later card reading");
    TellRoom(1430);
    Check(RoomToHave() == kRoomToKeep + kRoomAhead && Says("\"rebuild_mb\": 0"), "then only the usual headroom remains");
    TellRoom(5000, 10, true);
    Check(Says("\"prepare_eye\": false") && OneEyeShort(), "a crowded card cannot start either part");
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
    Check(!MayPrepareEye() && RoomToHave() == kWindowsPushes && Says("\"rebuild_mb\": 0"), "no unused reservation remains");
}

// One drawn eye takes room as well, and most of it for pictures that no other form has. Without that room the picture is that of the crisper middle.
void OneEyeAtChosenSize() {
    // Both sizes may start again after pressure, each at the threshold of the resources that it actually needs.
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
    ChoosePictureForm(PictureForm::OneEye), TellRoom(5000);
    Check(LargerEyeFits(), "larger map before pressure");
    TellRoom(450);
    EyePrepared(0), HoldWholeEyes({});
    TellRoom(1900, WholeRoom::kRests - 1);
    Check(!MayPrepareEye(), "still resting after pressure");
    TellRoom(1900, 1), TellRoom(1900, WholeRoom::kLasts - 1);
    Check(!MayPrepareEye(), "a smaller reconstruction also needs stable room after a drop");
    TellRoom(1900, 1);
    Check(MayPrepareEye() && !one_eye::Asked(), "restart the maker even when only the chosen output can fit");
    EyePrepared(g_now), TellRoom(1500);
    Check(OneEyeAtSize() && one_eye::Asked() && !LargerEyeFits(), "use its fixed buffers after a fresh reading");
    EyeUsed(g_now), HoldWholeEyes({false, false, true, true}), TellRoom(1200);
    Check(OneEyeAtSize(), "the resident reconstruction does not request another large map");
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);

    constexpr auto reserve = kWindowsPushes + kOfOneEye;
    constexpr auto motion = reserve - kPreparedEye;
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
    ChoosePictureForm(PictureForm::OneEye), TellRoom(reserve);
    Check(!one_eye::Asked() && MayPrepareEye(), "wait for the reconstruction resources");
    EyePrepared(g_now);
    TellCardRoom(reserve, false, g_now + 1, g_now);
    Check(!one_eye::Asked(), "a reading from before the maker is not a credit");
    TellRoom(motion - 1);
    Check(!one_eye::Asked(), "motion must fit as well");
    g_now += 3000;
    TellCardRoom(motion, false, g_now, g_now - 3000);
    Check(!one_eye::Asked(), "a stale reading cannot authorize one view");
    TellRoom(motion);
    Check(one_eye::Asked() && one_eye::Begin() && !OneEyeShort() && !LargerEyeFits(), "start a single view at the player's output size");
    Check(Says("\"at_chosen_size\": true") && !Says("\"on\": true"), "report the native-sized path separately from an enlarged eye");
    Check(EyePixels({1792, 2016}) == std::array<unsigned, 2>{1792, 2016}, "the chosen eye size is preserved");
    EyeUsed(g_now), HoldWholeEyes({false, false, true, true}), TellRoom(1200);
    Check(one_eye::Asked() && !LargerEyeFits(), "ordinary motion now fits, without changing profile");
    // On a missing guide, Restart invalidates the other eye. It keeps the maker and its motion textures.
    HoldWholeEyes({false, false, true, false}), TellRoom(1200);
    Check(one_eye::Asked() && OneEyeAtSize() && !MayPrepareEye() && Says("\"rebuild_mb\": 0"),
          "lost history cannot reserve resident motion a second time");
    HoldWholeEyes({false, false, true, true}), TellRoom(1200);
    for (int i = 0; i < 40; ++i) {
        TellRoom(2200, 100);
        Check(one_eye::Asked(), "the higher detail becomes available without two-view rendering");
    }
    Check(LargerEyeFits() && !Says("\"at_chosen_size\": true"), "ample room brings back the larger map");
    TellRoom(500, 10);
    Check(!one_eye::Asked() && !MayPrepareEye(), "severe pressure still shuts down all new allocation");
    TellRoom(5000, 10);
    Check(!one_eye::Asked(), "native-sized output never bypasses the pressure cooldown");
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
}

void OneEyeNeedsRoom() {
    // Before the larger map has ever run, this is already an active reconstruction.
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
    ChoosePictureForm(PictureForm::OneEye), TellRoom(1900);
    EyePrepared(g_now), TellRoom(1500);
    EyeUsed(g_now), HoldWholeEyes({false, false, true, true}), TellRoom(1200);
    Check(OneEyeAtSize() && one_eye::Asked(), "active chosen-size reconstruction");
    TellRoom(450);
    Check(!one_eye::Asked(), "an urgent drop interrupts the resident reconstruction");
    EyePrepared(0), HoldWholeEyes({}), TellRoom(1900);
    Check(!MayPrepareEye() && !one_eye::Asked(), "no new allocation one frame after a critical drop");
    EyePrepared(0), HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);

    const auto crisp = [] { return render::MiddleWays::OnPixels(0) && render::MiddleWays::OnPixels(1); };
    HoldWholeEyes({}), ChoosePictureForm(PictureForm::Today), TellRoom(5000);
    Check(RoomToHave() == kWindowsPushes, "today's form wants no more than what Windows leaves alone");
    ChoosePictureForm(PictureForm::OneEye);
    Check(!one_eye::Asked() && OneEyeShort() && crisp(), "it waits for a look at the card, and the middles are crisp meanwhile");
    TellRoom(kRoomToBegin);
    Check(!one_eye::Asked() && !LargerEyeFits() && RoomToHave() == kRoomToBegin + kOfOneEye && Says("too little") && crisp(), "what the larger eyes need alone is not enough for it");
    CheckBothSent("waiting for room");
    for (int i = 0; i < 40; ++i) TellRoom(kRoomToBegin + kOfOneEye, 100);
    Check(one_eye::Asked() && LargerEyeFits() && RoomToHave() == kRoomToKeep + kRoomAhead, "with its own there it begins by itself");
    HoldWholeEyes({true, true, false, true});
    TellRoom(kRoomToKeep), TellRoom(kRoomToKeep - 1), TellRoom(kRoomToKeep - 1, 3000);
    Check(!one_eye::Asked() && OneEyeShort() && crisp(), "a card that stays nearly full takes the picture back to the crisper middle");
    ChoosePictureForm(PictureForm::Today);
    Check(!crisp(), "which no other form keeps");
    ChoosePictureForm(PictureForm::OneEye);

    // 17:57 and 58:29 of his R39 test: from the larger eyes to one, with room for what both have and not for what only this one takes.
    HoldWholeEyes({true, true, false}), ChoosePictureForm(PictureForm::Whole), TellRoom(1111);
    Check(WholeEyesFit(), "the larger eyes are there");
    ChoosePictureForm(PictureForm::OneEye), TellRoom(1111);
    Check(!one_eye::Asked() && RoomToHave() == RoomFor({true, true, false}, PictureForm::OneEye), "another form begins as anew");
    HoldWholeEyes({}), ChoosePictureForm(PictureForm::OneEye), TellRoom({}, 10);
    HearPictureForm(nullptr);
    ChoosePictureForm(PictureForm::OneEye);
    Check(one_eye::Asked(), "where nobody looks after the room it goes on as ever");
    ChoosePictureForm(PictureForm::Today), TellRoom({});
    ChoosePictureForm(PictureForm::OneEye), TellRoom({});
    Check(one_eye::Asked() && RoomToHave() == 0, "and where nobody can read the card");
    ChoosePictureForm(PictureForm::Today), TellRoom(5000);
}

// Other programs keep the card busy: whatever takes room goes at once, comes back by itself once, and then only when he chooses it anew.
void ACrowdedCard() {
    for (const auto form : {PictureForm::Whole, PictureForm::OneEye}) {
        const auto there = [&] { return form == PictureForm::Whole ? WholeEyesFit() : one_eye::Asked(); };
        ChoosePictureForm(PictureForm::Today), TellRoom(5000), ChoosePictureForm(form), TellRoom(5000);
        Check(there(), "the form is there");
        TellRoom(5000, 10, true);
        Check(!there() && Says("too little"), "a crowded card takes it back at once, however much is free");
        for (int i = 0; i < 290; ++i) TellRoom(5000, 100);
        Check(!there(), "it rests");
        for (int i = 0; i < 60; ++i) TellRoom(5000, 100);
        Check(there(), "and comes back by itself");
        TellRoom(5000, 10, true);
        for (int i = 0; i < 1000; ++i) TellRoom(5000, 100);
        Check(!there(), "but not a second time");
        ChoosePictureForm(PictureForm::Today), TellRoom(5000), ChoosePictureForm(form), TellRoom(5000);
        Check(there(), "unless he chooses it anew");
    }
    ChoosePictureForm(PictureForm::Today), TellRoom(5000, 10, true);
    Check(!WholeEyesShort() && !OneEyeShort(), "today's picture has nothing to give back");
    TellRoom(5000);
}

// How large an eye comes out of DLSS in each form.
void HowLargeAnEyeIs(const live::Host* host) {
    constexpr std::array<unsigned, 2> kOwnPixels{1792, 2016};
    constexpr std::array<unsigned, 2> kLarger{2688, 3024};  // what DLSS is made for
    HoldWholeEyes({});
    HearPictureForm(nullptr), HearPictureForm(host);
    for (const auto form : {PictureForm::Today, PictureForm::Sharp}) {
        ChoosePictureForm(form), TellRoom(5000);
        Check(EyePixels(kOwnPixels) == kOwnPixels, "an eye is as large as the game's picture");
    }
    // The menu shows this number beside "Crisper middle for now": it is that of the picture before his eyes, not of the one that he chose.
    for (const auto form : {PictureForm::Whole, PictureForm::OneEye}) {
        ChoosePictureForm(form), TellRoom(5000);
        Check(EyePixels(kOwnPixels) == kLarger, "the larger eyes are what DLSS is made for");
        TellRoom(100);
        Check(EyePixels(kOwnPixels) == kOwnPixels, "on a full card the eye that he sees is as large as the game's picture");
        for (int i = 0; i < 400; ++i) TellRoom(5000, 100);
        Check(EyePixels(kOwnPixels) == kLarger, "and with room it is the larger one again");
    }
    ChoosePictureForm(PictureForm::Today), HoldWholeEyes({}), TellRoom(5000);
}

// One eye alone is drawn larger than he chose where the larger DLSS makes use of it and the card has room for that too.
void OneEyeAloneMayGrow() {
    HoldWholeEyes({}), TellRoom(5000);
    ChoosePictureForm(PictureForm::OneEye);
    for (int i = 0; i < 50; ++i) TellRoom(2500, 100);
    Check(LargerEyeFits() && MostEyeScale(.8f) == .8f, "not before the larger eyes have taken their part of the card");
    HoldWholeEyes({true, true, false, true});
    for (int i = 0; i < 50; ++i) TellRoom(kRoomToDrawMore - 1, 100);
    Check(MostEyeScale(.8f) == .8f, "nor with too little left beside them");
    for (int i = 0; i < 20; ++i) TellRoom(kRoomToDrawMore, 100);
    Check(MostEyeScale(.8f) == .8f, "nor for a moment of room");
    for (int i = 0; i < 20; ++i) TellRoom(kRoomToDrawMore, 100);
    Check(MostEyeScale(.8f) == 1, "it grows once the room has lasted");
    Check(kRoomToDrawMore - 222 > RoomFor({true, false}) + 100, "and the 222 MB that this takes for good leave room for the larger eyes to come again");
    TellRoom(1000);
    Check(LargerEyeFits() && MostEyeScale(.8f) == 1, "and what the game took for it is not asked for again");
    TellRoom(100);
    Check(!LargerEyeFits() && MostEyeScale(.8f) == .8f, "without the larger eyes more pixels show nothing");
    ChoosePictureForm(PictureForm::Today), HoldWholeEyes({}), TellRoom(5000);
    Check(MostEyeScale(.8f) == 1, "the other forms have no limit of their own");
}

}  // namespace

int main() {
    SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", L"1");
    SetEnvironmentVariableW(L"DS2VR_ONE_EYE", nullptr);
    Watch();

    live::Host host{};
    host.value = Value;
    HearPictureForm(&host);
    one_eye::Hear(&host);
    SetEyeLens(EyeLens{kOwn, .06f});
    one_eye::Ready(true);
    Check(kFirstForm != PictureForm::Today && CurrentPictureForm() == kFirstForm && one_eye::Asked() == (kFirstForm == PictureForm::OneEye), "a game opens with the form that was chosen for it");
    Check(render::MiddleWays::OnPixels(0) && render::MiddleWays::OnPixels(1), "and its middles stand on the image's pixels from the first pair on");
    Check(OwnFrames::MiddleAsked(), "which has its denser middles");
    for (int i = 0; i < 6; ++i) {
        const auto seen = Pair();
        Check(seen.way == one_eye::Way::Both && !seen.turn && !seen.common, "there DLSS and the lens know nothing of one eye");
    }

    OneEyeAloneMayGrow();  // first: once it may, it may until the game closes
#ifdef DS2VR_WITH_REPLAYS
    HisEvening();
#endif
    WholeEyesNeedRoom();
    HearPictureForm(nullptr), HearPictureForm(&host);  // the refusal goes
    WarmOneEye();
    SeparateRoom();
    ReturnFromMap();
    StressReservations();
    OneEyeAtChosenSize();
    OneEyeNeedsRoom();
    HearPictureForm(nullptr), HearPictureForm(&host), TellRoom(5000);
    TheWayBackComesFirst();
    HearPictureForm(nullptr), HearPictureForm(&host), TellRoom(5000);
    ARefusalKeepsTheTile();
    HearPictureForm(nullptr), HearPictureForm(&host), TellRoom(5000);  // the refusal goes
    HearPictureForm(nullptr), HearPictureForm(&host), TellRoom(5000);
    ACrowdedCard();
    HearPictureForm(nullptr), HearPictureForm(&host);  // what DLSS refused is forgotten with the hooks
    HowLargeAnEyeIs(&host);
    for (int round = 0; round < 20; ++round) {
        if (round % 2) g_asked = 2;
        else ChoosePictureForm(PictureForm::OneEye);
        Check(!one_eye::Asked(), "it waits for a look at the card's memory"), TellRoom(5000);
        int first = 0;
        one_eye::Way before = one_eye::Way::Both;
        for (int i = 1; i <= 30; ++i) {
            const auto seen = Pair();
            Check(seen.turn, "every pair of that form has a turn");
            if (seen.way == one_eye::Way::Both) {
                Check(!first, "one eye goes on once it began");
                continue;
            }
            if (!first) first = i;
            Check(!seen.common && seen.way != before, "one eye after the other, each with its own field");
            before = seen.way;
        }
        Check(first > 4 && first < 9, "one eye comes a few pairs after the change, for the first ones have to give a picture to start from");
        Check(one_eye::Alone(), "the share of its size may go up");
        // A pair is on its way while he changes: it stays what it was begun as, to its picture.
        Check(one_eye::Begin(), "the pair begins with one eye");
        if (round % 2) g_asked = 0;
        else ChoosePictureForm(PictureForm::Today);
        Check(!one_eye::Asked() && one_eye::Goes(), "and what was begun goes to its end");
        for (int i = 0; i < 10; ++i) {
            const auto seen = Pair();
            Check(seen.way == one_eye::Way::Both && !seen.turn && !seen.common && !one_eye::Alone(), "the very next pair is one of today's");
            Check(!PairLens(), "and its picture names no lens");
        }
    }

    // The sharper middle is today's picture but for where it stands: no larger DLSS, no room to wait for.
    ChoosePictureForm(PictureForm::Today), HoldWholeEyes({}), TellRoom(300);
    Check(!render::MiddleWays::OnPixels(0) && !render::MiddleWays::OnPixels(1), "today's middle lies where it always lay");
    g_asked = 4;
    Check(CurrentPictureForm() == PictureForm::Sharp && render::MiddleWays::OnPixels(0) && render::MiddleWays::OnPixels(1), "that of the sharper one on the image's pixels, in both eyes");
    TellRoom(300);
    Check(!WholeEyesFit() && !LargerEyeFits() && !WholeEyesShort() && !one_eye::Asked() && MostEyeScale(.8f) == 1, "a full card is nothing to it");
    ChoosePictureForm(PictureForm::Whole), TellRoom(5000);
    Check(WholeEyesFit(), "the larger eyes come at once: they were not asked for before");
    TellRoom(100);
    Check(!WholeEyesFit() && render::MiddleWays::OnPixels(0) && render::MiddleWays::OnPixels(1), "and without room for them the middles are as crisp as with both eyes alone");
    for (const auto form : kPictureForms)
        for (const auto free : {5000, 100, 5000}) {
            ChoosePictureForm(form), TellRoom(free);
            Check(render::MiddleWays::OnPixels(0) && render::MiddleWays::OnPixels(1), "every picture that he can choose has it, whatever the room does");
        }
    HoldWholeEyes({}), TellRoom(5000);
    ChoosePictureForm(PictureForm::Sharp), HearPictureForm(nullptr);
    Check(CurrentPictureForm() == kFirstForm && !render::MiddleWays::OnPixels(0), "the mod's end leaves it");
    HearPictureForm(&host);
    Check(render::MiddleWays::OnPixels(0), "the next version of the mod begins with it again");
    TellRoom(5000);

    ChoosePictureForm(PictureForm::OneEye);
    Check(CurrentPictureForm() == PictureForm::OneEye, "the panel's word counts though a trial's number stays");
    g_asked = 1;
    Check(CurrentPictureForm() == PictureForm::OneEye, "a number without a form changes nothing");
    g_asked = 0;
    Check(CurrentPictureForm() == PictureForm::Today, "and the next one counts again");
    ChoosePictureForm(PictureForm::OneEye);
    HearPictureForm(&host);
    Check(CurrentPictureForm() == PictureForm::OneEye, "what he chose stays when the hooks are asked for once more");
    HearPictureForm(nullptr);
    Check(CurrentPictureForm() == kFirstForm, "nothing of it stays once the mod goes");
    return 0;
}
