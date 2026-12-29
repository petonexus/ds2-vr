#include "ds2/picture_form.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <utility>

#include "core/json.h"
#include "decima/dlss.h"
#include "render/middle_ways.h"

namespace ds2 {
namespace {

std::atomic<const std::atomic<double>*> g_value;
std::atomic<double> g_heard = 0;  // the number in `picture.form` that was followed last
std::atomic<int> g_form = -1;     // below 0: nobody chose one yet
std::atomic<WholeRoom::State> g_state = WholeRoom::State::Off;
std::atomic<bool> g_refused = false, g_dlss = false, g_textures = false, g_middles = true, g_turn = false, g_back = true;
std::atomic<bool> g_looked = false;  // somebody looks after the room, so that a form that takes some waits for the next look
std::atomic<std::int64_t> g_free = 0, g_map = 0, g_rebuild = 0;
std::atomic<bool> g_prepare = false, g_tile = false, g_need_tile = false;
std::atomic<std::uint64_t> g_request = 1, g_failed = 0;  // an earlier asynchronous result cannot reject a new request
std::atomic<std::uint64_t> g_prepared = 0, g_measured_at = 0, g_used = 0, g_kept = 0;
std::atomic<bool> g_draws_more = false;  // there was room for one eye larger than he chose. What the game took for it stays, so it is not asked again
std::uint64_t g_idle_since = 0;  // one reader of the budget, ms without room to resume a measured eye
std::uint64_t g_resumed = 0, g_clear_at = 0;  // which maker resumed during this rest, and the first good sample after another dip
std::uint64_t g_roomy = 0;               // ms: since when there is. 0: there is none
std::mutex g_lock;  // for the two below, which only the log and the record read
std::string g_why;  // of a refusal
std::uint64_t g_told = 0, g_on_ms = 0, g_begun = 0, g_ended = 0;  // when the room was told last, how long the form was on, and how often it came and was sent away
WholeRoom g_room;

WholeHeld Held() { return {g_dlss, g_textures, g_middles, g_turn, g_back}; }
std::int64_t Needs(PictureForm form) { return g_map.load() + (form == PictureForm::OneEye ? g_rebuild.load() : 0); }
// Its middles stand on the image's pixels. A form that the card has no room for has the picture of Sharp: Whole then has middles again, and in place
// of one eye both are drawn. They are as large as Today's, so DLSS takes nothing more for them. While there is room the two have no middles, and
// nobody asks. So this does not wait for the room: that may change between the two moments when a pair asks where its middle is.
bool OnPixels(PictureForm form) { return form != PictureForm::Today; }
bool TakesRoom(PictureForm form) { return form == PictureForm::Whole || form == PictureForm::OneEye; }  // for the larger DLSS

// The development launcher uses the same indices as player_picture. Trials without that choice keep their own switch.
PictureForm First() {
    static const PictureForm first = [] {
        wchar_t option[2]{};
        if (GetEnvironmentVariableW(L"DS2VR_PICTURE", option, 2) == 1 && option[0] >= L'0' && option[0] <= L'2')
            return kPictureForms[static_cast<std::size_t>(option[0] - L'0')];
        return GetEnvironmentVariableW(L"DS2VR_ONE_EYE", option, 2) == 1 && option[0] == L'1' ? PictureForm::OneEye : kFirstForm;
    }();
    return first;
}

void Follow(double told) {
    const auto is = [told](PictureForm form) { return static_cast<double>(form) == told; };
    if (is(PictureForm::Today)) return ChoosePictureForm(PictureForm::Today);  // no choice of the panel's
    const auto found = std::ranges::find_if(kPictureForms, is);
    if (found != kPictureForms.end()) ChoosePictureForm(*found);
}

}  // namespace

void HearPictureForm(const live::Host* host) {
    const auto* value = host ? host->value("picture.form", static_cast<double>(First())) : nullptr;
    if (value && value == g_value.load()) return;  // the hooks are asked for again: a form that he chose stays
    g_form = -1, render::MiddleWays::chosen = value && OnPixels(First());
    ++g_request;
    g_state = WholeRoom::State::Off, g_refused = g_looked = false;
    g_prepare = g_tile = g_need_tile = false, g_prepared = g_measured_at = g_used = g_kept = 0;
    if (value) {  // it keeps what a trial set before another version of the mod came
        g_heard = value->load();
        Follow(g_heard);
    }
    g_value = value;
}

PictureForm CurrentPictureForm() {
    if (const auto* value = g_value.load(std::memory_order_acquire)) {
        const double told = value->load(std::memory_order_relaxed);
        double heard = g_heard.load();
        if (told != heard && g_heard.compare_exchange_strong(heard, told)) Follow(told);
    }
    const int form = g_form.load();
    return form < 0 ? First() : static_cast<PictureForm>(form);
}

void ChoosePictureForm(PictureForm form) {
    // Before anyone sees the new form. One eye begins while nobody knows the room, as at the start of the game, so here it is told to wait.
    if (g_looked && TakesRoom(form) && g_form.load() != static_cast<int>(form))
        g_state = form == PictureForm::OneEye ? WholeRoom::State::Waits : WholeRoom::State::Unknown;
    if (form != PictureForm::OneEye) g_prepare = g_tile = g_need_tile = false, g_kept = 0;
    g_form = static_cast<int>(form), render::MiddleWays::chosen = OnPixels(form);
    if (form != PictureForm::OneEye) ++g_request;
}

std::string_view PictureFormKey(PictureForm form) { return form == PictureForm::OneEye ? "one_eye" : form == PictureForm::Whole ? "whole" : form == PictureForm::Sharp ? "sharp" : "today"; }

std::array<unsigned, 2> EyePixels(std::array<unsigned, 2> own) {
    if (WholeEyesFit() || LargerEyeFits()) for (auto& length : own) length = static_cast<unsigned>(decima::dlss::WholeLength(static_cast<int>(length)));
    return own;
}

WholeRoom::State WholeRoom::See(PictureForm chosen, std::optional<std::int64_t> free, WholeHeld held, bool crowded, std::uint64_t now, bool recent) {
    if (chosen != std::exchange(form_, chosen)) *this = {}, form_ = chosen;
    if (!TakesRoom(chosen)) return state_ = State::Off;
    if (std::exchange(crowded_, crowded) != crowded && crowded) ++crowds_;
    if (crowded || !held.turn || !held.back) continuing_ = false;
    if (crowded || crowds_ >= kCrowds) return since_ = tile_since_ = 0, rests_ = now + kRests, state_ = State::Waits;
    if (!free) {
        if (chosen == PictureForm::OneEye && state_ != State::On) since_ = tile_since_ = 0;
        return state_ = state_ == State::Off ? State::Unknown : state_;
    }
    const bool tile = chosen == PictureForm::OneEye && state_ != State::On;
    if (tile && !recent) return since_ = tile_since_ = 0, state_ = State::Waits;
    // A critical drop on a running reconstruction is a stop. A fixed buffer warming up has not run yet.
    // Resources can remain resident after a stop. More low samples during that pause must not move its deadline.
    if (tile && held.turn && *free < kRoomToStay && (continuing_ || MayStartTile(now))) {
        continuing_ = false;
        return since_ = tile_since_ = 0, rests_ = now + kRests, state_ = State::Waits;
    }
    if (!held.back) return since_ = tile_since_ = 0, first_ = chosen != PictureForm::OneEye || !rests_, state_ = State::Waits;
    // The optional larger map and reconstruction at the selected size have different restart thresholds.
    if (!tile || !rests_ || now < rests_ || *free < kWindowsPushes + RebuildRoom(held)) tile_since_ = 0;
    else if (!tile_since_) tile_since_ = now;
    const auto lasts = [&](bool so, std::uint64_t enough) {
        if (!so) since_ = 0;
        else if (!since_) since_ = now;
        return so && now - since_ >= enough;
    };
    if (state_ == State::On) {
        if (!lasts(*free < kRoomToKeep, *free < kRoomToStay ? 0 : kShortFor)) return state_;
        // A flat menu can push the larger DLSS output below its sustained threshold.
        // Let a measured resident eye continue once the reserve returns. No new allocation in this rest.
        continuing_ = chosen == PictureForm::OneEye && recent && held.turn && *free >= kRoomToStay;
        since_ = 0, rests_ = now + kRests;
        return state_ = State::Waits;
    }
    // At once when he has just chosen it, or a game opens with it, and later by itself.
    const bool waited = !std::exchange(first_, false) && state_ == State::Waits;
    const auto need = RoomFor(held, chosen);
    // With DLSS already resident the first switch to one eye can start once the entire allocation and the extra
    // headroom both fit. After a stop for pressure always wait for sustained room, even if the next reading is high.
    const bool warm = chosen == PictureForm::OneEye && !rests_ && held.dlss && *free >= need + kRoomAhead;
    if (now < rests_ || !lasts(*free >= need, waited && !warm ? kLasts : 0)) return state_ = State::Waits;
    continuing_ = false;
    since_ = 0;
    return state_ = State::On;
}

void TellCardRoom(std::optional<std::int64_t> free, bool crowded, std::uint64_t now, std::optional<std::uint64_t> read_at) {
    auto held = Held();
    const auto form = CurrentPictureForm();
    const auto observed = read_at.value_or(now), prepared = g_prepared.load(), used = g_used.load();
    // A reading already in flight when the buffers were made cannot have counted them. Motion is still to come
    // until a single view has actually been reconstructed and the card was read again.
    const bool seen = prepared && observed > prepared;
    if (prepared) {
        held.prepared = seen && g_measured_at.load() == prepared;
        // A missed guide invalidates history, not the resident buffers. Drop and resize both clear
        // these timestamps before releasing the maker. Only a sample after its first use earns credit.
        held.turn = used >= prepared && observed > used;
    }
    const bool recent = observed && observed <= now && now - observed <= 2000;
    const bool failed = form == PictureForm::OneEye && EyeBuildFailed();
    const auto state = g_room.See(failed ? PictureForm::Sharp : form, free, held, crowded, now, recent);
    g_free = free.value_or(0), g_map = free ? RoomFor(held) : 0, g_rebuild = free ? RebuildRoom(held) : 0;
    // The game's own tile can feed reconstruction even without the optional 1.5x DLSS image. Never borrow
    // the memory reserved for motion, count an allocation before it was observed or bypass a pressure cooldown.
    const bool tile = g_room.MayStartTile(now);
    const bool reuse = g_room.MayReuseTile() && seen && held.turn;
    const bool eligible = !failed && form == PictureForm::OneEye && (reuse || tile || state == WholeRoom::State::On) &&
                          held.back && !crowded && recent && free;
    const bool fits = eligible && (seen || held.turn) && *free >= kWindowsPushes + RebuildRoom(held);
    // Resume at once on leaving the map. If the reserve is lost again, require two distinct
    // good readings near the limit. Otherwise each crossing starts four stereo pairs anew.
    const bool confirm = reuse && fits && g_resumed == prepared && g_idle_since && *free < kRoomToKeep + kRoomAhead;
    if (!confirm) g_clear_at = 0;
    else if (!g_clear_at) g_clear_at = observed;
    const bool admitted = fits && (!confirm || observed > g_clear_at);
    if (!reuse) g_resumed = 0;
    else if (admitted) g_resumed = prepared;
    // A pair can arrive before the next budget sample on leaving a menu. Keep only the
    // measured maker idle for that gap. This does not admit a draw or a new allocation.
    const bool resident = eligible && seen && held.turn && *free >= kRoomToStay;
    if (!resident || admitted || (state == WholeRoom::State::On && !g_refused)) g_idle_since = 0;
    else if (!g_idle_since) g_idle_since = now;
    g_kept = resident && (!g_idle_since || now - g_idle_since < WholeRoom::kShortFor) ? prepared : 0;
    g_tile = admitted;
    // A refused larger output must not hide the smaller maker's need from the texture cache.
    const bool need_tile = eligible && !held.turn && (tile || g_refused);
    g_need_tile = need_tile;
    g_prepare = need_tile && *free >= (prepared ? kRoomToKeep + kRoomAhead : kWindowsPushes + kOfOneEye);
    g_looked = true;
    const auto was = g_state.exchange(state);
    if (!LargerEyeFits() || !held.dlss || g_free < kRoomToDrawMore) g_roomy = 0;
    else if (!g_roomy) g_roomy = now;
    else if (now - g_roomy >= WholeRoom::kLasts) g_draws_more = true;
    const std::lock_guard lock(g_lock);
    using enum WholeRoom::State;
    if (was == On && g_told && !g_refused) g_on_ms += now - g_told;
    g_told = now;
    if (state == On && was != On && !g_refused) ++g_begun;
    if (state == Waits && was == On && held.back && !g_refused) ++g_ended;
}

std::uint64_t EyeBuildRequest() { return g_request.load(); }
void RefuseEyeBuild(std::uint64_t request) {
    if (CurrentPictureForm() == PictureForm::OneEye && request == EyeBuildRequest()) g_failed = request;
}
bool EyeBuildFailed() { return g_failed.load() == EyeBuildRequest(); }

bool MayPrepareEye() { return g_prepare && CurrentPictureForm() == PictureForm::OneEye && !EyeBuildFailed(); }
void EyePrepared(std::uint64_t now, bool measured) {
    if (!now && g_prepared) g_tile = g_prepare = false;  // retire credit before the next budget reading
    g_turn = false, g_used = g_kept = 0;
    g_measured_at = measured ? now : 0;
    g_prepared = now;
}
void EyeUsed(std::uint64_t now) { g_used = now; }

void HoldWholeEyes(WholeHeld held) { g_dlss = held.dlss, g_textures = held.textures, g_middles = held.middles, g_turn = held.turn, g_back = held.back; }
void HoldWayBack(bool made) { g_back = made; }

void RefuseWholeEyes(std::string_view why) {
    const std::lock_guard lock(g_lock);
    g_why = why;
    g_refused = true;
}

bool CardTight() { return g_map && g_free < kTight; }  // a known budget can have exactly zero free

bool WholeEyesFit() { return CurrentPictureForm() == PictureForm::Whole && g_state == WholeRoom::State::On && !g_refused; }
bool LargerEyeFits() { return CurrentPictureForm() == PictureForm::OneEye && g_state == WholeRoom::State::On && !g_refused && !EyeBuildFailed(); }
float MostEyeScale(float least) { return CurrentPictureForm() != PictureForm::OneEye || (g_draws_more && LargerEyeFits()) ? 1 : least; }
bool WholeEyesShort() { return CurrentPictureForm() == PictureForm::Whole && (g_state == WholeRoom::State::Waits || g_refused); }
bool OneEyeAtSize() { return CurrentPictureForm() == PictureForm::OneEye && g_tile && (g_state == WholeRoom::State::Waits || g_refused) && !EyeBuildFailed(); }
bool OneEyeShort() { return CurrentPictureForm() == PictureForm::OneEye && (EyeBuildFailed() || (!g_tile && (g_state == WholeRoom::State::Waits || g_refused))); }
bool KeepEyeOnScreen() {
    const auto kept = g_kept.load();
    return CurrentPictureForm() == PictureForm::OneEye && !EyeBuildFailed() && (!OneEyeShort() || (kept && kept == g_prepared));
}
WholeNeeds WholeEyesNeed() {
    const auto form = CurrentPictureForm();
    const bool failed = form == PictureForm::OneEye && EyeBuildFailed();
    return {g_free, failed ? 0 : Needs(form), g_refused, failed};
}
std::int64_t RoomToHave() {
    const auto form = CurrentPictureForm();
    if (!g_map) return 0;
    if (form == PictureForm::OneEye && EyeBuildFailed()) return kWindowsPushes;
    if (form == PictureForm::OneEye && g_refused && (g_need_tile || g_tile))
        return (std::max)(kWindowsPushes + g_rebuild.load(), kRoomToKeep + kRoomAhead);
    if (!TakesRoom(form) || g_refused) return kWindowsPushes;
    if (g_state != WholeRoom::State::On) return Needs(form);
    if (form == PictureForm::OneEye && g_prepared && g_rebuild) return (std::max)(Needs(form), kRoomToKeep + kRoomAhead);
    return kRoomToKeep + kRoomAhead;
}

std::string WholeEyesReport() {
    const auto form = CurrentPictureForm();
    const bool asked = TakesRoom(form);
    const std::lock_guard lock(g_lock);
    const auto state = g_state.load();
    const bool failed = form == PictureForm::OneEye && EyeBuildFailed();
    const std::string why = failed ? "eye reconstruction failed" :
                            !asked ? "" : g_refused ? g_why : state == WholeRoom::State::On ? "" :
                            state == WholeRoom::State::Waits ? g_back ? "too little of the card is free" : "the crisper middle comes first" : "nobody knows how much of the card is free";
    return core::Json().Add("asked", asked).Add("on", WholeEyesFit() || LargerEyeFits()).Add("refused", asked && (failed || state == WholeRoom::State::Waits || g_refused))
        .Add("why", why).Add("build_failed", failed).Add("free_mb", g_free.load()).Add("needs_mb", failed ? 0 : Needs(form))
        .Add("map_mb", failed ? 0 : g_map.load()).Add("rebuild_mb", !failed && form == PictureForm::OneEye ? g_rebuild.load() : 0)
        .Add("prepare_eye", MayPrepareEye()).Add("at_chosen_size", OneEyeAtSize()).Add("held_by_dlss", g_dlss.load()).Add("held_by_us", g_textures.load())
        .Add("on_ms", g_on_ms).Add("begun", g_begun).Add("ended_full", g_ended).Text();
}

PictureNow PictureWatch::Of(std::uint64_t now, PictureForm form, bool alone, bool his) {
    constexpr std::uint64_t kSettles = 700, kBoth = 400;  // ms: DLSS starts anew at a change; a word that comes and goes with each pair cannot be read
    if (form != form_ || !since_) form_ = form, since_ = now, whole_ = 0;
    if (!whole_ && (form != PictureForm::OneEye || alone || his)) whole_ = now;
    if (form != PictureForm::OneEye || alone) {
        if (!both_since_ || now - both_since_ >= kBoth) both_since_ = 0;
    } else {
        both_since_ = now;
    }
    PictureNow out;
    out.changing = !whole_ || now - whole_ < kSettles;
    out.both = !out.changing && both_since_;
    return out;
}

}  // namespace ds2
