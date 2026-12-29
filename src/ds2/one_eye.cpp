#include "ds2/one_eye.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <utility>

#include "core/ideas.h"
#include "core/pair_share.h"
#include "core/relief.h"
#include "core/resting_arm.h"
#include "ds2/own_frames.h"
#include "ds2/picture_form.h"
#include "ds2/qpc.h"

namespace ds2::one_eye {
namespace {

constexpr unsigned kFirst = 4;        // pairs with both eyes before the first single one: the made eye needs a picture to start from
constexpr double kSingle = 2;         // one throughout. A trial may ask for the old changes (1) or both eyes (0).
constexpr double kFastTurn = 150;     // degrees a second of the camera above which both eyes are drawn
constexpr double kWalk = .5;          // metres a second of the eyes above which both are drawn: his sleeves go with him, all else passes them
constexpr unsigned kCalm = 4;         // pairs after either that keep both
constexpr unsigned kWide = 90;        // pairs with both eyes on a ride, three seconds, before each gets a field of its own again
constexpr float kInside = .05f;       // metres inside the picture from which an arm at rest counts as seen, until it is all out again
constexpr float kNear = .12f;         // metres outside the picture where an arm counts as seen: half a sleeve, and two pairs of a quick hand
constexpr double kQuick = .5;         // metres a second of a hand in view above which both eyes are drawn: 16 % of his R34 test (MEASURED)
constexpr std::uint64_t kRainEnds = 2000;  // ms after the last of it: its strength goes up and down, and that must not change the kind of the pairs
constexpr std::uint64_t kQuickEnds = 100;  // ms that a quick hand counts after it was last told
constexpr std::uint64_t kSeenTwice = 150;  // ms after which each eye was drawn with an arm that came into view: four pairs, and one of them may be late
constexpr std::uint64_t kAway = 500, kStale = 200;  // ms that the arms must be out of sight, and that what was told of them holds

// The renderer is told a size before the kind of the pair is chosen, and for the pair after that one (PreparePair in view_probe.cpp).
constexpr std::size_t kSizeLag = 2;

constexpr const char *kRides = "riding", *kRains = "rain";
constexpr const char *kTurns = "a fast turn", *kHand = "a quick hand in view", *kWalks = "a walk with the arms in view", *kSeen = "an arm in view";
constexpr const char *kUnasked = "not asked for", *kUnready = "the other eye cannot be made yet", *kFirsts = "the first pairs";
constexpr const char *kField = "the common field is on its way", *kSize = "the lone eye's size is on its way", *kFits = "both eyes keep the pace";
constexpr const char *kScene = "scene camera", *kWaiting = "waiting for room", *kRefused = "larger eye refused";
constexpr const char* kBuild = "eye reconstruction failed";
constexpr std::array<const char*, kReasons> kWhys{kUnasked, kUnready, kFirsts, kRains, kRides, kTurns, kHand, kWalks, kSeen, kField, kSize, kFits,
                                                kScene, kWaiting, kRefused, kBuild};
constexpr auto kNobody = [] {
    std::array<const char*, kSizeLag> out{};
    out.fill(kSize);
    return out;
}();

std::atomic<const std::atomic<double>*> g_single, g_step, g_own_field, g_own_light, g_own_across, g_own_hidden, g_own_edge, g_own_rain, g_own_sky, g_own_fill, g_own_quick, g_own_room, g_own_empty, g_own_near, g_own_steps, g_own_leaps, g_own_yield, g_own_each, g_own_relief, g_own_arms;
std::atomic<bool> g_ready = false, g_riding = false, g_missed = false, g_last_single = false, g_alone = false, g_enlarged = false, g_no_wide = false;
std::atomic<unsigned> g_wide = 0;  // pairs that still get the common field
std::atomic<std::uint64_t> g_singles = 0, g_other = 0;
std::array<std::atomic<std::uint64_t>, kReasons> g_boths{};  // in the order of kWhys
struct Submission {
    int views = 0;
    unsigned reason = kReasons;
};
std::atomic<Submission> g_sent{};
std::array<std::atomic<float>, 4> g_field{};  // of both eyes together: tangents, left, right, bottom, top
std::atomic<float> g_arms = 0;
std::atomic<std::uint64_t> g_rained = 0;  // when rain last fell, or 0
std::atomic<std::uint64_t> g_told = 0, g_away = 0, g_quick = 0;  // when Arms came last, since when nothing of it was seen, or 0, and when a hand was quick
std::atomic<std::uint64_t> g_seen = 0;                          // when an arm was last well in view (kInside)
std::atomic<std::uint64_t> g_known = 0;                         // since when all that is seen of him are arms that the mod knows, or 0
std::atomic<unsigned> g_shown = 0, g_limbs = 0;                 // which arms are in view, one bit for each, and which the last four pictures were told of, a byte for each
std::atomic<double> g_pair_lasts = 0;                             // seconds, or 0
std::atomic<std::uint64_t> g_yields = 0;                        // how often an arm at rest gave way
std::atomic<std::uint64_t> g_reliefs = 0;
std::atomic<float> g_busy = -1;                                 // of the last second, the part in which the card worked, or below 0
// The render thread alone.
Turn g_turn{}, g_before{};  // the last pair, and the one before it
std::array<Turn, 8> g_turns{};
unsigned g_since = 0, g_calm = 0;
core::RestingArm g_rests;
core::Relief g_relief;
const char* g_moved = "";  // which of the three began the calm
bool g_goes = false;
const char* g_pending = nullptr;  // reason if this pair needs both views, null for a different form
// Why both eyes were wanted for the pairs before, the oldest first, null where one was: what the size of this pair was told by.
std::array<const char*, kSizeLag> g_asked = kNobody;
std::array<std::atomic<std::uint64_t>, 32> g_single_draws{};

float Halton(unsigned index, unsigned base) {
    float at = 0, part = 1;
    for (; index; index /= base) part /= static_cast<float>(base), at += part * static_cast<float>(index % base);
    return at - .5f;
}

double DegreesASecond(const Turn& now, const Turn& before) {
    const auto dot = [](const std::array<float, 3>& a, const std::array<float, 3>& b) { return double{a[0]} * b[0] + double{a[1]} * b[1] + double{a[2]} * b[2]; };
    const double along = std::min(dot(now.eyes[0].axis_forward, before.eyes[0].axis_forward), dot(now.eyes[0].axis_up, before.eyes[0].axis_up));
    const double seconds = now.seconds - before.seconds;
    return seconds > 1e-4 ? std::acos(std::clamp(along, -1., 1.)) * 57.29578 / seconds : 0;
}

double MetresASecond(const Turn& now, const Turn& before) {
    const auto &a = now.eyes[0].position, &b = before.eyes[0].position;
    const double seconds = now.seconds - before.seconds;
    return seconds > 1e-4 ? std::hypot(double{a[0]} - b[0], double{a[1]} - b[1], double{a[2]} - b[2]) / seconds : 0;
}

// How far a point is outside what the eyes see, in metres.
float Outside(core::Vec3 at) {
    const float ahead = -at.z, left = g_field[0], right = g_field[1], bottom = g_field[2], top = g_field[3];
    return std::max({at.z, (left * ahead - at.x) / std::hypot(1.f, left), (at.x - right * ahead) / std::hypot(1.f, right),
                     (bottom * ahead - at.y) / std::hypot(1.f, bottom), (at.y - top * ahead) / std::hypot(1.f, top)});
}

// The same for the nearest point of these lines, or 1000.
float Nearest(std::span<const Line> lines) {
    constexpr int kParts = 6;
    float nearest = 1e3f;
    for (const auto& [from, to] : lines)
        for (int i = 0; i <= kParts; ++i) nearest = std::min(nearest, Outside(from + (to - from) * (static_cast<float>(i) / kParts)));
    return nearest;
}

bool ArmsAway() {
    const auto now = GetTickCount64(), since = g_away.load(), told = g_told.load();
    return since && now - std::min(now, told) < kStale && now - std::min(now, since) >= kAway;
}

double Told(const std::atomic<const std::atomic<double>*>& number, double otherwise) {
    const auto* told = number.load(std::memory_order_acquire);
    return told ? told->load(std::memory_order_relaxed) : otherwise;
}

bool HandIsQuick() {
    const auto now = GetTickCount64(), quick = g_quick.load();
    // The pace is that of the last 50 to 100 ms, told every 33: longer than this it is no news. Four pairs of calm come after it.
    return quick && now - std::min(now, quick) < (Told(g_own_empty, 1) != 0 ? kQuickEnds : kStale);
}

bool ArmIsSeen() {
    const auto now = GetTickCount64(), seen = g_seen.load();
    return Told(g_own_near, 0) != 0 && seen && now - std::min(now, seen) < kStale;
}

bool Relieves() { return Told(g_own_relief, 0) != 0; }

// All that the eyes see of him goes the way that the made eye is told.
bool ArmsAreKnown() {
    const auto now = GetTickCount64(), known = g_known.load(), told = g_told.load();
    const unsigned want = g_shown * 0x01010101u;
    return Told(g_own_arms, 0) != 0 && (g_limbs & want) == want && known && now - std::min(now, known) >= kSeenTwice && now - std::min(now, told) < kStale;
}

bool Rains(double wanted) {
    const auto now = GetTickCount64(), last = g_rained.load();
    const double heeds = Told(g_own_rain, 1);  // 2 also where a trial wants one eye
    return last && now - std::min(now, last) < kRainEnds && heeds != 0 && (wanted < 2 || heeds == 2);
}

// What he does now that the made eye would show torn. The first of them is told.
const char* Moves(const Turn& now) {
    // Over two pairs: they do not come evenly, and a slow look over one short gap would count as a fast one.
    if (DegreesASecond(now, g_before) > kFastTurn) return kTurns;
    const bool known = ArmsAreKnown();
    if (HandIsQuick() && !(known && Told(g_own_arms, 0) != 2)) return kHand;
    if (MetresASecond(now, g_before) > kWalk && !ArmsAway() && !known) return kWalks;
    return ArmIsSeen() && !g_rests.gives_way() ? kSeen : nullptr;
}

const char* Unfit(const Turn& now) {
    const double wanted = Told(g_single, kSingle);
    if (!Asked() || wanted == 0) return g_wide = 0, kUnasked;  // a comparison begins at once
    if (!g_ready) return kUnready;
    if (g_missed.exchange(false)) g_since = 0;
    if (g_since < kFirst) return kFirsts;
    if (Rains(wanted)) return kRains;
    // A change of kind cost more than the occasional broken edge of a sleeve. Keep the old rule for comparisons in the same opening.
    if (wanted < kSingle) {
        if (g_riding) return kRides;
        if (const auto* const why = Moves(now)) g_calm = kCalm, g_moved = why;
        if (g_calm) return --g_calm, g_moved;
    } else g_calm = 0;
    return Relieves() && !g_relief.one() ? kFits : nullptr;
}

double Step() { return Told(g_step, 1); }
bool KeepsItsField() { return Told(g_own_field, 1) == 1; }
double Across() { return Told(g_own_across, 0); }
// Whether an eye drawn alone may be wider than its tile now.
bool Widens() { return Across() > 0 && KeepsItsField() && g_enlarged && !g_no_wide && LargerEyeFits(); }
bool FieldIsThere(const Turn& now) { return KeepsItsField() || now.spans[0] == now.spans[1]; }

const char* WhyBoth(const Turn& now) {
    const char* why = Unfit(now);
    if (KeepsItsField()) return g_wide = 0, why;
    if (!why) g_wide = kWide;
    else if (const unsigned left = g_wide; left && why == kRides) g_wide = left - 1;
    return why || FieldIsThere(now) ? why : kField;
}

// For what the player does, and it ends when he does.
bool His(const char* why) { return why == kRides || why == kTurns || why == kHand || why == kWalks || why == kSeen; }

// Why this pair is drawn with both eyes, one reason for each, or null: with one. The kind comes together with its size: before, a visit to both
// eyes began with two pairs of the lone eye's size, twice its work, and its size changed in the middle. After that change, for one pair, far
// mountains stood without their light in upright columns (SEEN, his recording of 25 December, 18:14.2 and 18:18.1; which of the game's tables it is: unknown).
const char* Reason(const char* why, const Turn& now) {
    const char* const before = g_asked.front();
    std::rotate(g_asked.begin(), g_asked.begin() + 1, g_asked.end());
    g_asked.back() = why;
    if (Step() != 1 || !LoneEyeHasItsOwnSize()) return why;
    if (why && !His(why) && why != kRains && why != kFits) return why;  // it cannot wait
    if (before) return before;                          // its size is that of both, for what was the case then
    return FieldIsThere(now) ? nullptr : kField;
}

std::array<float, 4> SpansOf(const core::Frustum& field) { return {field.left, field.right, field.down, field.up}; }

render::BuildEye SeenBy(const decima::sky::Sight& sight, const std::array<float, 4>& shown) {
    return {sight.spans, shown, sight.right, sight.up, sight.forward, sight.position, sight.near_plane};
}

bool Selected() {
    static const bool can = OwnFrames::Asked();
    return can && CurrentPictureForm() == PictureForm::OneEye;
}

}  // namespace

bool Asked() { return Selected() && !OneEyeShort(); }

bool Begin(bool may) {
    const bool selected = Selected(), goes = may && selected && !OneEyeShort();
    if (std::exchange(g_goes, goes) && !goes) Rest(), g_wide = 0, g_last_single = false;
    // A scene or an unavailable larger eye skips Choose altogether. Keep the request until the pair is handed off.
    g_pending = !selected ? nullptr : !may ? kScene : goes ? kUnready :
                EyeBuildFailed() ? kBuild : WholeEyesNeed().refused ? kRefused : kWaiting;
    return goes;
}

bool Goes() { return g_goes; }

EyeLens SameField(EyeLens lens) {
    if (!Asked() || !g_wide || KeepsItsField()) return lens;
    lens.own = lens.fields;
    auto &a = lens.fields[0], &b = lens.fields[1];
    a = b = {std::min(a.left, b.left), std::max(a.right, b.right), std::min(a.down, b.down), std::max(a.up, b.up)};
    return lens;
}

void Hear(const live::Host* host) {
    g_single = host ? host->value("own.single", kSingle) : nullptr;
    g_step = host ? host->value("own.step", 1) : nullptr;
    g_own_field = host ? host->value("own.field", 1) : nullptr;
    g_own_light = host ? host->value("own.light", 1) : nullptr;
    g_own_across = host ? host->value("own.across", 0) : nullptr;
    g_own_hidden = host ? host->value("own.hidden", 1) : nullptr;
    g_own_edge = host ? host->value("own.edge", 1) : nullptr;
    g_own_rain = host ? host->value("own.rain", 1) : nullptr;
    g_own_sky = host ? host->value("own.sky", 0) : nullptr;
    g_own_fill = host ? host->value("own.fill", 0) : nullptr;
    g_own_quick = host ? host->value("own.quick", kQuick) : nullptr;
    g_own_room = host ? host->value("own.room", 1) : nullptr;
    g_own_empty = host ? host->value("own.empty", 1) : nullptr;
    g_own_near = host ? host->value("own.near", 0) : nullptr;
    g_own_steps = host ? host->value("own.steps", 1) : nullptr;
    g_own_leaps = host ? host->value("own.leaps", 1) : nullptr;
    g_own_yield = host ? host->value("own.yield", 1) : nullptr;
    g_own_each = host ? host->value("own.each", 0) : nullptr;
    g_own_relief = host ? host->value("own.relief", 0) : nullptr;
    g_own_arms = host ? host->value("own.arms", core::kArmsStart) : nullptr;
    g_rained = 0;
    if (!host) g_no_wide = false;  // (the same mod asks again with every run, and what DLSS refused stays refused)
}

void Ready(bool made) { g_ready = made; }
bool HasPictures() { return g_ready; }
bool KeepsItsLight() { return Told(g_own_light, 1) != 0; }
bool KnowsWhatHid() { return Told(g_own_hidden, 1) != 0; }
bool KeepsEdges() { return Told(g_own_edge, 1) != 0; }
bool SkyHasNoDepth() { return Told(g_own_sky, 0) != 0; }
bool FillsWithOwnDepth() { return Told(g_own_fill, 0) != 0; }
bool MeasuresInRoom() { return Told(g_own_room, 1) != 0; }
bool Leaps() { return Told(g_own_leaps, 1) != 0; }
bool MeansHands() { return Told(g_own_steps, 1) != 0; }
bool EndsAtFingers() { return Told(g_own_empty, 1) != 0; }
bool EachHandForItself() { return Told(g_own_each, 0) != 0; }
bool KnowsArms() { return Told(g_own_arms, 0) != 0; }
bool InView(std::span<const Line> lines) { return Nearest(lines) < kNear; }
float Beside(std::span<const Line> lines) { return Nearest(lines); }
void LimbsTold(const core::LimbsPosed& limbs) {
    static std::array<core::LimbsPosed, 2> before;  // the older one first: an eye drawn in turn has its last picture two back
    unsigned told = 0;
    for (unsigned side = 0; side < 2; ++side)
        if (limbs[side] && before[0][side] && core::Between(*before[0][side], *limbs[side], limbs[side]->joints[0])) told |= 1u << side;
    before[0] = std::exchange(before[1], limbs);
    for (unsigned was = g_limbs; !g_limbs.compare_exchange_weak(was, was << 8 | told);) {}  // ArmsKnown may begin anew meanwhile
}
void Missed() { g_missed = true; }
void PairLasts(double seconds, float busy) { g_pair_lasts = seconds, g_busy = busy; }
void Riding(bool on) { g_riding = on; }
void Rained(std::uint64_t now) { g_rained = now; }

void Arms(std::uint64_t now, std::span<const Line> lines, bool holds, float quick, std::size_t legs) {
    const float nearest = Nearest(lines), thing = Nearest(lines.first(lines.size() - std::min(legs, lines.size())));  // of all, and without his chest and legs
    g_arms = nearest;
    if (holds || lines.empty() || nearest < kNear) g_away = 0;
    else if (!g_away || now - std::min(now, g_told.load()) >= kStale) g_away = now;
    if (quick > Told(g_own_quick, kQuick)) g_quick = now;
    const auto seen = g_seen.load();
    if (thing < -kInside || (thing < 0 && seen && now - std::min(now, seen) < kStale)) g_seen = now;
    g_told = now;
}

void ArmsKnown(std::uint64_t now, const std::array<ArmNow, 2>& arms, bool more) {
    bool all = !more;
    unsigned shown_now = 0;
    for (std::size_t side = 0; side < arms.size(); ++side) {
        const bool shown = arms[side].outside < 0;
        all = all && (shown ? arms[side].known : arms[side].outside >= kNear);  // in between, a sleeve is seen of an arm that counts as outside
        shown_now |= static_cast<unsigned>(shown) << side;
    }
    const bool came = shown_now & ~g_shown;
    if (!all) g_known = 0;
    else if (came || !g_known) g_known = now;
    if (came) g_limbs = 0;  // pictures from before it came show nothing of it, however long ago that is
    g_shown = shown_now;
}

Way Choose(const decima::EyeViews& eyes, const std::array<core::Frustum, 2>& fields, bool follows, const std::optional<std::array<core::Frustum, 2>>& own) {
    if (!follows) g_since = 0;
    Turn now{0, Way::Both, {}, {}, {eyes.left, eyes.right}, {}, {}, QpcSeconds()};
    for (std::size_t i = 0; i < 2; ++i) now.spans[i] = SpansOf(fields[i]), now.own[i] = own ? SpansOf((*own)[i]) : now.spans[i];
    g_field[0] = std::min(now.spans[0][0], now.spans[1][0]), g_field[1] = std::max(now.spans[0][1], now.spans[1][1]);
    g_field[2] = std::min(now.spans[0][2], now.spans[1][2]), g_field[3] = std::max(now.spans[0][3], now.spans[1][3]);
    const bool yields = Told(g_own_yield, 1) != 0;
    if (!yields) g_rests = {};
    const char* why = WhyBoth(now);
    g_alone = !why;  // for the size
    const char* const both = Reason(why, now);
    if (!both) now.way = g_turn.way == Way::Left ? Way::Right : Way::Left;
    g_pending = both;
    ++g_since;
    if (yields) {
        const bool gave = g_rests.gives_way();
        g_rests.Pair(now.seconds, g_pair_lasts, ArmIsSeen(), both == kSeen);
        g_yields += !gave && g_rests.gives_way();
    }
    if (Relieves()) {
        const auto had = g_relief.changes();
        g_relief.Pair(now.seconds, g_pair_lasts, both != nullptr, !both || both == kFits, g_busy);
        g_reliefs += g_relief.changes() - had;
    } else g_relief = {};
    g_before = std::exchange(g_turn, now);
    return now.way;
}

LoneSize LoneSizeOf(float share, float least) {
    const double asked = Across();
    if (asked == 0) return {least, 1};
    if (!Widens() || asked != 1) return {std::clamp(share, least, 1.f), Widens() ? std::clamp(static_cast<float>(asked), 1.f, kWidest) : 1.f};
    // Not a hair above the least while the width still grows, for then the game would be asked for another size.
    const float height = share > least * core::PairShare::kMost * 1.001f ? std::clamp(share / core::PairShare::kMost, least, 1.f) : least;
    return {height, std::clamp(share * share / (height * height), 1.f, kWidest)};
}

std::int32_t LoneWidth(std::int32_t both, float share, float least) {
    if (g_turn.way == Way::Both || !Widens()) return 0;
    const auto tile = both / 2, width = static_cast<std::int32_t>(static_cast<float>(tile) * LoneSizeOf(share, least).tiles) / 16 * 16;
    return width > tile ? width : 0;
}

float MostShare(float most, float least) {
    if (Across() == 0 || Relieves()) return least;  // an eye that grows would eat the room that both wait for
    return Widens() && Across() == 1 ? std::min(most * core::PairShare::kMost, core::PairShare::kMost) : most;
}
void Enlarged(bool made, bool wide) {
    g_enlarged = made;
    if (wide && !made) g_no_wide = true;
}

std::array<float, 2> ShiftOf(std::array<float, 2> game) {
    static std::array<unsigned, 2> count{};
    g_turn.game = g_turn.shift = game;
    if (g_turn.way != Way::Both) {
        const unsigned index = count[g_turn.way == Way::Right]++ % 32 + 1;
        g_turn.shift = {Halton(index, 2), Halton(index, 3)};
    }
    return g_turn.shift;
}

void Number(std::uint32_t serial) {
    if (!g_goes) return;
    g_turn.serial = serial;
    g_turns[serial % g_turns.size()] = g_turn;
}

decima::EyeSourceSet Sent(decima::EyeRecords& pair) {
    const auto set = g_turn.way == Way::Both ? pair.SourceSet() : pair.LeftAlone();
    Submission sent{set.count};
    if (set.count == 1) ++g_singles;
    else if (!g_pending) ++g_other;
    else {
        sent.reason = static_cast<unsigned>(std::ranges::find(kWhys, g_pending) - kWhys.begin());
        ++g_boths[sent.reason];
    }
    g_sent.store(sent);
    return set;
}

void Drew(std::uint64_t draw) {
    if (!draw) return g_sent.store({});
    g_last_single = g_turn.way != Way::Both;
    g_single_draws[draw % g_single_draws.size()] = g_last_single ? draw : 0;
}

bool Single(std::uint64_t draw) { return draw ? g_single_draws[draw % g_single_draws.size()] == draw : g_last_single.load(); }

bool Alone() { return g_alone; }

bool OneSize() { return Step() == 2 && g_goes; }

void Rest() { g_since = g_calm = 0, g_turn = g_before = {}, g_asked = kNobody, g_alone = false, g_rests = {}; }

std::optional<Turn> TurnOf(std::uint32_t serial) {
    const auto& turn = g_turns[serial % g_turns.size()];
    return serial && turn.serial == serial ? std::optional{turn} : std::nullopt;
}

Motion MotionOf(const Turn& turn, const decima::sky::Stereo& now, const std::optional<decima::sky::Stereo>& last,
                const std::optional<decima::sky::Stereo>& older, decima::dlss::Size drawn, const decima::dlss::Constants& left,
                const decima::dlss::Constants& right) {
    Motion out;
    const auto before = last && last->serial + 1 == now.serial ? TurnOf(last->serial) : std::nullopt;
    if (!before) return out;
    out.way = decima::sky::Between(*last, now, drawn, left, right, decima::sky::kQuickLook);
    if (!out.way) return out;
    const auto lead = [&](std::size_t side, const decima::sky::Stereo& eyes, std::size_t tile, const Turn& then) {
        if (const auto sight = decima::sky::SightOf(eyes, tile, drawn)) out.leads[side] = {SeenBy(*sight, sight->spans), turn.seconds - then.seconds};
    };
    // Past the other eye, which the pair before drew alone, to the last picture of `side`. It stands in `tile` now.
    const auto past = [&](std::size_t side, std::size_t tile) {
        const auto two = older && older->serial + 2 == now.serial ? TurnOf(older->serial) : std::nullopt;
        if (!two || (two->way != (side ? Way::Right : Way::Left) && two->way != Way::Both)) return false;
        auto then = *older;
        then.serial = now.serial - 1;
        const auto far_way = decima::sky::Between(then, now, drawn, left, right, decima::sky::kOneScene);
        if (!far_way) return false;
        // Of a pair with both eyes, the tile of this one. Otherwise both hold the only one there was.
        auto& to = out.way->older.emplace();
        to.tile = tile;
        std::copy_n(far_way->rows.begin() + 12 * side, 12, to.rows.begin());
        std::copy_n(far_way->closer.begin() + 4 * side, 4, to.closer.begin());
        // For a point riding with the camera, only the separation of the eyes in the
        // previous pair remains. Dividing two frames' travel by time moves the sleeve
        // forward and back as the board accelerates, even with the head held still.
        auto beside = *last;
        const auto &here = now.eyes[tile].camera.frustum.position, &same = before->eyes[side].position, &other = before->eyes[1 - side].position;
        for (std::size_t i = 0; i < 3; ++i) beside.eyes[tile].camera.frustum.position[i] = here[i] + (other[i] - same[i]);
        const auto step = decima::sky::Between(beside, now, drawn, left, right, decima::sky::kQuickLook);
        std::copy_n((step ? step : out.way)->closer.begin() + 4 * tile, 4, to.beside.begin());
        lead(side, *older, side, *two);
        return true;
    };
    if (turn.way == Way::Both) {
        for (std::size_t side = 0; side < 2; ++side) lead(side, *last, side, *before);
        const std::size_t missed = before->way == Way::Left ? 1 : 0;
        out.forgets = before->way != Way::Both && !past(missed, missed);
        return out;
    }
    const std::size_t side = turn.way == Way::Right;
    lead(side, *last, 0, *before);
    out.forgets = !(before->way == Way::Both ? side == 0 : before->way == turn.way) && !past(side, 0);
    return out;
}

bool Tell(decima::dlss::Constants& constants, const Turn& turn) {
    constexpr std::size_t kShift = 0x140;  // in pixels
    std::array<float, 2> shift;
    std::memcpy(shift.data(), constants.bytes.data() + kShift, sizeof shift);
    for (std::size_t i = 0; i < 2; ++i) {
        // The game's own number says which way its axis runs.
        if (std::abs(std::abs(shift[i]) - std::abs(turn.game[i])) > 1.e-3f) return false;
        shift[i] = shift[i] * turn.game[i] < 0 ? -turn.shift[i] : turn.shift[i];
    }
    std::memcpy(constants.bytes.data() + kShift, shift.data(), sizeof shift);
    return true;
}

std::optional<render::BuildFrame> FrameOf(const Turn& turn, const decima::sky::Stereo& now, const Motion& motion, decima::dlss::Size drawn) {
    render::BuildFrame out;
    out.serial = turn.serial;
    out.seconds = turn.seconds;
    out.leads = motion.leads;
    out.drawn = {turn.way != Way::Right, turn.way != Way::Left};
    out.paired = turn.way == Way::Both && motion.way && !motion.forgets && !motion.way->older;
    for (std::size_t side = 0; side < 2; ++side) {
        if (out.drawn[side]) {
            const auto sight = decima::sky::SightOf(now, turn.way == Way::Both ? side : 0, drawn);
            if (!sight) return {};
            out.eyes[side] = SeenBy(*sight, turn.spans[side]);
        }
    }
    for (std::size_t side = 0; side < 2; ++side) {
        if (out.drawn[side]) continue;
        const auto& eye = turn.eyes[side];
        const auto& f = eye.axis_forward;
        const auto& u = eye.axis_up;
        out.eyes[side] = {turn.spans[side], turn.spans[side], {f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0]},
                          {u[0], u[1], u[2]}, {f[0], f[1], f[2]}, eye.position, out.eyes[1 - side].near_plane};
    }
    return out;
}

Counts Counted() {
    const auto sent = g_sent.load();
    const char* const why = sent.reason < kReasons ? kWhys[sent.reason] : "";
    Counts out{g_singles, 0, why, His(why) || why == kFits, g_arms, g_yields, g_reliefs};
    for (std::size_t i = 0; i < kReasons; ++i) out.both += (out.whys[i] = {kWhys[i], g_boths[i]}).pairs;
    out.views = sent.views, out.other = g_other;
    return out;
}

}  // namespace ds2::one_eye
