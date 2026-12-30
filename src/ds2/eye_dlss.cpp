#include "ds2/eye_dlss.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <optional>
#include <string>
#include <utility>

#include "decima/dlss.h"
#include "decima/fsr_input.h"
#include "ds2/drawn_body.h"
#include "ds2/find.h"
#include "ds2/dlss_frames.h"
#include "ds2/eye_fsr.h"
#include "ds2/drawn_body.h"
#include "ds2/feet_height.h"
#include "ds2/one_eye.h"
#include "ds2/one_eye_dlss.h"
#include "ds2/pair_guides.h"
#include "ds2/picture_form.h"
#include "ds2/qpc.h"
#include "ds2/reflex_rest.h"
#include "render/card_steps.h"
#include "render/eye_output.h"
#include "render/eye_stops.h"
#include "render/middle_pictures.h"
#include "render/middle_ways.h"
#include "render/sky_motion.h"
#include "decima/sky_motion.h"
#include "decima/haze.h"
#include "decima/memory.h"

namespace ds2 {
namespace {

using namespace decima::dlss;

const live::Host* g_host = nullptr;
JitterRecord* g_jitter = nullptr;
bool g_tried = false, g_hooked = false;  // only the command and the stop path touch these

// The render thread, or nobody: the consumer calls for the constants, and the picture ends on the same thread.
std::optional<OptionChange> g_before;  // only for the current pair run
Size g_drawn{};                   // of the picture on its way, when it goes to DLSS in two halves
bool g_restart = true, g_told = false;
struct ActiveEye {
    Tile tile;
    bool copied_hint = false, refused = false;
};
thread_local ActiveEye g_eye{};
bool g_copied = false, g_shared = false, g_no_hint = false;
bool g_observed = false;
std::atomic<bool> g_native_fsr = false;

DlssFrames g_frames;
std::optional<decima::sky::Stereo> g_sky, g_prior, g_older;
bool g_turn_cut = false, g_turn_told = false;  // the game cut to another view while the other eye was drawn
bool g_active_sky = false, g_sky_follows = false, g_sky_warning = false, g_trails = false, g_trail_warning = false;
struct SkyFrame {
    ID3D12Resource* vectors;
    Size drawn;
    std::uint32_t serial;
    bool tells;  // the next frame how things moved by themselves, as render::EyeWarp::told has it
};
std::optional<SkyFrame> g_sky_frame;  // the last one through the sky pass

// The middle of each eye through a DLSS of its own. The constants go out before the pictures come, so both use this one place.
std::optional<std::array<std::array<float, 2>, 2>> g_ahead;  // where straight ahead falls, right eye first; fixed, or the history smears
Size g_shown{};  // the full size of both eyes, as the last picture had it: the constants do not tell
MiddleHistory g_middles;
TurnHistory g_turns;  // with one eye drawn in turn (ds2/one_eye_dlss.h)

// In the form that makes the whole of each eye larger (ds2/picture_form.h): our textures go once nobody used them for ten seconds of pairs, or
// soon when the card is short of room.
// What DLSS holds for its viewports stays until the game closes. Streamline frees nothing while the game presents past it.
constexpr std::uint64_t kIdle = 300, kSoon = 32;
constexpr float kReach = 1.2f;  // metres from his eyes: his hands and what they hold
struct Larger {
    Size made;
    std::uint64_t unused;  // pairs since the last one with it
};
std::optional<Larger> g_larger;  // its textures, which the game's picture holds
Size g_larger_made{};            // the size for which DLSS holds its part, until the game closes: it outlives the hooks
std::optional<MiddleSize> g_way_back;  // and the last middles that it made: to those a full card goes back
unsigned g_no_middles = 0;       // pairs in a row for which DLSS refused them
unsigned g_unkept = 0;           // pairs in a row whose larger eyes could not be kept
std::atomic<std::uint64_t> g_larger_anew = 0;  // with one eye drawn in turn: how often a larger one did not go on from the one before
unsigned g_unmade = 0;           // and that should have had larger ones and got none: their own DLSS begins anew each time
std::array<bool, 2> g_turn_rests{};  // the same with one eye in turn, for each eye until its own DLSS makes it again
bool g_rests = false;            // the constants before were of a pair whose eyes come from the larger ones: their own DLSS has not seen it

// What of that form a pair of this full size would find on the card. `pair`: this was one. The flat game before a session says nothing of the way back.
void TellHeld(Size drawn, Size shown, bool pair) {
    const auto wants = WholeSizeOf(shown, shown);
    const auto size = pair ? MiddleSizeOf(drawn, shown) : g_way_back;
    const bool back = size ? g_way_back == size : pair;  // none for a pair: it is drawn too small for middles
    const bool never = pair && (GamePairGuides().middle_refused() || g_no_middles > 90);
    HoldWholeEyes({wants && g_larger_made == wants->made, wants && g_larger && g_larger->made == wants->made, GamePairGuides().holds_middles(),
                   one_eye::HasPictures(), back || never});
}

void LetGoLarger(ID3D12Resource* picture) {
    if (!g_larger || ++g_larger->unused <= (CardTight() ? kSoon : kIdle)) return;
    render::LetGo(picture, static_cast<UINT>(g_larger->made.width), static_cast<UINT>(g_larger->made.height));
    const auto eye = TileOf(g_shown, g_shown, Eye::Left).shown;
    render::LetGo(picture, static_cast<UINT>(eye.width), static_cast<UINT>(eye.height));  // what a part of an eye was read from
    g_larger.reset();
}

void NoWholeEyes(const std::string& why) {
    RefuseWholeEyes(why);
    g_host->log(("DLSS: no larger eye this session: " + why).c_str());
}

Tile MiddleTile(Size drawn, Eye eye, const MiddleSize& size) {
    Size image{};
    if (render::MiddleWays::OnPixels(eye == Eye::Left ? 0 : 1)) {
        const auto shown = TileOf(g_shown, g_shown, eye).shown;
        const auto dense = [](std::int32_t length) { return static_cast<std::int32_t>(std::lround(static_cast<float>(length) * render::DenseEyes::kDensity)); };
        image = {dense(shown.width), dense(shown.height)};
    }
    return PartOf(TileOf(drawn, drawn, eye), (*g_ahead)[static_cast<std::size_t>(eye)], size, image);
}

std::optional<MiddleSize> MiddleWanted(Size drawn) {
    auto& guides = GamePairGuides();
    if (!g_ahead || !guides.middle_wanted()) return {};
    if (const auto whole = WholeEyesFit() ? WholeSizeOf(drawn, g_shown) : std::nullopt) return whole;
    const auto size = MiddleSizeOf(drawn, g_shown);
    if (!size) guides.RestMiddle("not below 55 %");
    return size;
}

void SeeAhead(const decima::sky::Transfer& way) {
    if (g_ahead) return;
    const auto of = [](const decima::sky::Transfer::View& view) {
        const auto [left, right, bottom, top] = view.now;
        return std::array{-left / (right - left), top / (top - bottom)};
    };
    const std::array ahead{of(way.views[1]), of(way.views[0])};  // the transfer has the left eye first
    for (const auto& eye : ahead)
        for (const float at : eye)
            if (!(at > .2f && at < .8f)) return;
    g_ahead = ahead;
}

// An eye that the game drew alone and wider than its tile (one_eye::LoneWidth). Its own DLSS makes no more than a tile, and DLSS makes nothing smaller.
bool WiderThanTile(Size drawn, Size shown) { return shown.width && drawn.width > shown.width; }
// The same, or only wider than a tile of its own height. Whether DLSS takes a width and a height that grow by different factors is not known.
bool Stretched(Size drawn, Size shown) { return WiderThanTile(drawn, shown) || 100ll * drawn.width * shown.height > 102ll * shown.width * drawn.height; }

// With one eye drawn in turn: the part of each eye that the headset is shown, as large as in the form with whole eyes and in the viewports of that.
std::optional<TurnLarger> TurnWanted(Size drawn, const one_eye::Turn& turn) {
    auto& guides = GamePairGuides();
    const bool wide = WiderThanTile(drawn, g_shown);  // it has no other way through DLSS, whatever has changed since it was drawn
    if (!wide && !guides.middle_wanted()) return {};
    if (!wide && (!g_shown.width || !LargerEyeFits())) return guides.RestMiddle("no room for a larger eye"), std::nullopt;
    const auto size = WholeSizeOf(g_shown, g_shown);
    if (!size) return {};
    TurnLarger out{*size};
    const auto eye = TileOf(drawn, drawn, Eye::Left).drawn;
    if (wide) return out.parts = {Tile{0, 0, eye, size->made}, Tile{0, 0, eye, size->made}}, out.all = true, out;
    for (std::size_t side = 0; side < 2; ++side) {
        const auto part = OwnPart(TileOf(drawn, drawn, side && turn.way == one_eye::Way::Both ? Eye::Right : Eye::Left).drawn, turn.spans[side], turn.own[side], size->made);
        if (!part) return guides.RestMiddle("too little of the eye is drawn for a larger one"), std::nullopt;
        out.parts[side] = *part;
    }
    const auto whole = [&](std::size_t side) { return out.parts[side].drawn == eye; };
    out.all = turn.way == one_eye::Way::Both ? whole(0) && whole(1) : whole(turn.way == one_eye::Way::Right);
    return out;
}

// With the option of one eye: DLSS remembers each eye by itself. What an eye that was drawn alone gets leads over the other eye's
// frame to its own last picture.
struct Told {
    void* app;
    void* frame;
    DlssFrames::Registration registered;
    bool known;  // the draw has a number, by which what is kept of it is found
};
void InTurn(live::Original<SetConstants>& original, HookTimer& timer, const Told& to, const Constants& whole, const one_eye::Turn& turn,
            const decima::sky::Stereo& now, const std::optional<decima::sky::Stereo>& last, const std::optional<decima::sky::Stereo>& older,
            Size drawn, bool restart) {
    const auto motion = one_eye::MotionOf(turn, now, last, older, drawn, Of(whole, Eye::Left, drawn, false), Of(whole, Eye::Right, drawn, false));
    const bool forgets = motion.forgets || restart || std::exchange(g_turn_cut, false);
    const bool both = turn.way == one_eye::Way::Both;
    const std::size_t alone = turn.way == one_eye::Way::Right;
    auto larger = (motion.way && to.known) || WiderThanTile(drawn, g_shown) ? TurnWanted(drawn, turn) : std::nullopt;
    const auto of = [&](Eye tile, bool anew) {
        auto mine = Of(whole, tile, drawn, anew);
        const bool known = both || one_eye::Tell(mine, turn);
        if (!known && !std::exchange(g_turn_told, true)) g_host->log("DLSS: the shift of the eyes in turn is not where it was expected");
        return mine;
    };
    const auto send = [&](Eye tile, Eye remembers, bool anew) {
        const auto mine = of(tile, anew);
        timer.Aside([&] { original(to.app, mine.bytes.data(), to.frame, static_cast<std::uint32_t>(remembers)); });
        return Restarted(to.app);
    };
    // The eye's own DLSS, which rests while the eyes come out of the larger ones. Should it be needed after all, it begins anew.
    const bool rests = g_rests = larger && larger->all;
    const auto send_own = [&](Eye tile, Eye remembers, bool anew) {
        return send(tile, remembers, std::exchange(g_turn_rests[static_cast<std::size_t>(remembers)], rests) || rests || anew);
    };
    std::array<std::array<float, 4>, 2> shares{};
    const auto send_larger = [&](std::size_t side, bool anew) {
        const auto tile = side && both ? Eye::Right : Eye::Left;
        const TurnHistory::Part part{larger->size, shares[side]};
        bool begins = !g_turns.Follows(side, part) || anew;
        if (const auto before = begins && !anew ? g_turns.Before(side, part) : std::nullopt) {
            // An eye drawn at another size gives another part (OwnPart). DLSS goes on over that too, once the motion leads to where it was.
            const auto* rows = motion.way->rows.data() + (side && both ? 12 : 0);
            larger->moves[side] = MoveOf(shares[side], *before, larger->parts[side].drawn, {rows[3], rows[7]});
            begins = false;
        }
        if (begins) ++g_larger_anew;
        const auto mine = OfMiddle(of(tile, false), TileOf(drawn, drawn, tile).drawn, larger->parts[side].drawn, begins);
        timer.Aside([&] { original(to.app, mine.bytes.data(), to.frame, MiddleViewport(side ? Eye::Right : Eye::Left, larger->size.number)); });
        return Restarted(to.app);
    };
    for (std::size_t side = 0; side < 2; ++side) {
        if (larger) shares[side] = ShareOf(larger->parts[side], TileOf(drawn, drawn, side && both ? Eye::Right : Eye::Left).drawn);
        if (both || side == alone) g_turns.Next(side);
    }
    if (rests && !both) {
        const bool cut = send_larger(alone, forgets);
        send_own(Eye::Left, alone ? Eye::Right : Eye::Left, true);
        send(Eye::Left, alone ? Eye::Left : Eye::Right, true);  // as below
        g_turn_cut = cut && !forgets;
    } else if (rests) {
        // As in the form with whole eyes: the larger ones hear the game's own wish, for the restart of an eye's own DLSS reads like one. And one of
        // them is the last that the game keeps.
        const bool cut = send_larger(0, forgets);
        for (const auto eye : {Eye::Left, Eye::Right}) send_own(eye, eye, true);
        send_larger(1, cut || forgets);
    } else if (both) {
        const bool cut = send_own(Eye::Left, Eye::Left, forgets);
        for (std::size_t side = 0; larger && side < 2; ++side) send_larger(side, cut || forgets);
        send_own(Eye::Right, Eye::Right, cut || forgets);
    } else {
        // The eye itself first, which hears of the game's own wish to start anew: that is granted once. And last what the game is to keep, for the
        // viewport of the eye that was not drawn: nothing is made in that one now.
        const bool cut = send_own(Eye::Left, alone ? Eye::Right : Eye::Left, forgets);
        if (larger) send_larger(alone, cut || forgets), send(Eye::Left, alone ? Eye::Left : Eye::Right, cut || forgets);
        g_turn_cut = cut && !forgets;
    }
    auto frame = one_eye::FrameOf(turn, now, motion, drawn);
    if (frame) frame->parts = shares;
    if (frame && one_eye::KnowsArms()) frame->limbs = LimbsOf(turn.serial), one_eye::LimbsTold(frame->limbs);
    g_frames.SetTurn(to.registered, motion.way, std::move(frame), larger);
}

void OnConstants(live::Original<SetConstants>& original, void* app, const void* constants, void* frame, std::uint32_t viewport) {
    HookTimer timer(Timed::DlssConstants);
    if (g_native_fsr) fsr::Rest(*g_host, false);
    g_middles.Next();
    auto* source = DlssSourceScope::Current();
    const auto camera = source ? source->TakeCamera() : std::nullopt;
    if (!frame) {
        if (g_native_fsr && source && source->draw().id) fsr::RefusePlayer("VR stopped. Missing AMD FSR frame.");
        g_prior.reset();
        return timer.Aside([&] { original(app, constants, frame, viewport); });
    }
    const auto drawn = source ? source->drawn() : Size{};
    const auto whole = drawn.width ? ReadConstants(constants) : std::nullopt;
    if (!whole) {
        if (g_native_fsr && source && source->draw().id) fsr::RefusePlayer("VR stopped. Missing AMD FSR camera constants.");
        g_frames.Forget(frame);
        g_prior.reset();
        return timer.Aside([&] { original(app, constants, frame, viewport); });
    }
    const auto draw = source ? source->draw() : NativeDraw{};
    const auto registered = g_frames.Remember(frame, {drawn, {}, draw, draw.id ? QpcTicks() : 0});
    const bool rested = std::exchange(g_rests, false);
    const bool restart = std::exchange(g_restart, false);
    if (g_native_fsr) {
        // The application stores this record even when Streamline is absent. Give it the single, unscaled copy.
        if (camera) fsr::Remember(draw.id, *camera, *whole, restart);
        return timer.Aside([&] { original(app, constants, frame, viewport); });
    }
    auto previous = std::exchange(g_prior, camera);
    const auto older = std::exchange(g_older, previous);
    if (const auto turn = camera ? one_eye::TurnOf(camera->serial) : std::nullopt) {
        if (rested) g_turn_rests = {true, true};
        return InTurn(original, timer, {app, frame, registered, draw.id != 0}, *whole, *turn, *camera, previous, older, drawn, restart);
    }
    // The form with one eye has just ended: what the pair before shows is one eye in both tiles.
    const auto last_turn = previous ? one_eye::TurnOf(previous->serial) : std::nullopt;
    const bool begins = restart || (last_turn && last_turn->way != one_eye::Way::Both);
    const auto send = [&](const Constants& mine, std::uint32_t to) { timer.Aside([&] { original(app, mine.bytes.data(), frame, to); }); };
    const auto between = [&](const Constants& left, const Constants& right) {
        return decima::sky::Between(*previous, *camera, drawn, left, right, GamePairGuides().wanted() ? decima::sky::kQuickLook : decima::sky::kOneScene);
    };
    const bool goes_on = !begins && camera && previous;
    const auto wanted = goes_on && draw.id ? MiddleWanted(drawn) : std::nullopt;
    if (wanted && WholeEye(*wanted)) {
        const auto left = Of(*whole, Eye::Left, drawn, false), right = Of(*whole, Eye::Right, drawn, false);
        if (const auto sky = between(left, right)) {
            // The eyes come from the larger ones, and their own DLSS rests. Should it be needed after all, it begins anew.
            const bool again = !g_middles.Follows(*wanted);
            g_rests = true;
            send(Of(left, Eye::Left, drawn, again), MiddleViewport(Eye::Left, wanted->number));
            const bool anew = Restarted(app);  // the game's own wish comes with the first constants: it cut to another view
            for (const auto eye : {Eye::Left, Eye::Right}) send(Of(*whole, eye, drawn, true), static_cast<std::uint32_t>(eye));
            g_frames.SetSky(registered, sky, wanted);
            return send(Of(*whole, Eye::Right, drawn, anew), MiddleViewport(Eye::Right, wanted->number));  // the last that the game keeps
        }
    }
    const auto left = Of(*whole, Eye::Left, drawn, begins || rested);
    send(left, static_cast<std::uint32_t>(Eye::Left));
    const bool anew = Restarted(app);
    const auto right = Of(*whole, Eye::Right, drawn, anew);
    if (goes_on) {
        const auto sky = between(left, right);
        const auto middle = sky && wanted && !WholeEye(*wanted) ? wanted : std::nullopt;
        if (middle) {  // before the right eye's constants, which stay the last that the game keeps
            const bool again = !g_middles.Follows(*middle) || anew;
            for (const auto eye : {Eye::Left, Eye::Right})
                send(OfMiddle(eye == Eye::Left ? left : right, TileOf(drawn, drawn, eye).drawn, MiddleTile(drawn, eye, *middle).drawn, again),
                     MiddleViewport(eye, middle->number));
        }
        g_frames.SetSky(registered, sky, middle);
    }
    send(right, static_cast<std::uint32_t>(Eye::Right));
}

void OnEvaluate(live::Original<Evaluate>& original, void* upscaler, const void* arguments, void* frame, std::uint32_t viewport) {
    HookTimer timer(Timed::DlssEvaluate);  // DLSS itself, run twice, is the game's work: left out
    const auto input = g_frames.Take(frame);
    g_middles.Miss();
    for (std::size_t side = 0; side < 2; ++side) if (!input.turn || input.turn->drawn[side]) g_turns.Miss(side);
    if (g_unmade = input.middle && WholeEye(*input.middle) ? g_unmade + 1 : 0; g_unmade > 8) g_unmade = 0, NoWholeEyes("DLSS came without what they need");
    NativeEvaluation trace{input.draw, input.constants_at};
    const auto record = [&](NativeLink link) {
        if (!trace.draw.id) return;
        const auto error = GetLastError();
        trace.link = link;
        trace.recorded = QpcTicks();
        RecordNativeEvaluation(trace);
        SetLastError(error);
    };
    const auto drawn = input.drawn;
    const auto whole = drawn.width ? ReadArguments(arguments) : std::nullopt;
    if (!whole) {
        timer.Aside([&] { original(upscaler, arguments, frame, viewport); });
        record(NativeLink::Shared);
        return;
    }

    g_shown = whole->shown();
    const auto left = TileOf(drawn, whole->shown(), Eye::Left), right = TileOf(drawn, whole->shown(), Eye::Right);
    const auto place = [](std::int32_t from, Size size) {
        return render::EyePlace{static_cast<UINT>(from), static_cast<UINT>(size.width), static_cast<UINT>(size.height)};
    };
    // The other tile of an eye drawn alone is empty, and an eye wider than its own reaches into it. What is made of a tile is then as large as ever.
    const bool wide = WiderThanTile(drawn, whole->shown());
    const auto to = place(right.shown_left, right.shown), eyes = place(right.drawn_left, right.drawn), from = wide ? to : eyes;
    auto* list = static_cast<ID3D12GraphicsCommandList*>(whole->commands());
    auto* picture = static_cast<ID3D12Resource*>(whole->output().resource);
    auto* vectors = static_cast<ID3D12Resource*>(whole->motion().resource);
    const auto output_state = static_cast<D3D12_RESOURCE_STATES>(whole->output().state);
    const auto motion_state = static_cast<D3D12_RESOURCE_STATES>(whole->motion().state);
    std::string why;
    auto* output = list && picture && vectors ? render::EyeOutput(picture, to, why) : nullptr;
    auto* motion = output ? render::EyeInput(vectors, from, why) : nullptr;
    if (!motion) {
        if (!std::exchange(g_told, true)) {
            if (why.empty()) why = "DLSS came without its pictures";
            g_host->log(("both eyes share one DLSS: " + why).c_str());
        }
        timer.Aside([&] { original(upscaler, Together(*whole, drawn).bytes.data(), frame, viewport); });
        record(NativeLink::Shared);
        return;
    }

    auto& steps = render::GameSteps();
    steps.Begin(list, input.draw.at);
    const auto send = [&](const Arguments& mine, const Tile& tile, std::uint32_t to_viewport) {
        g_eye = {tile, mine.hint().resource != whole->hint().resource};
        timer.Aside([&] { original(upscaler, mine.bytes.data(), frame, to_viewport); });
        return !std::exchange(g_eye, {}).refused;
    };
    const auto made_now = [&](Eye eye) {
        if (!trace.draw.id) return;
        const auto error = GetLastError();
        (eye == Eye::Left ? trace.left : trace.right) = QpcTicks();
        SetLastError(error);
    };
    bool primary_refused = false;
    const auto run = [&](const Arguments& mine, const Tile& tile, Eye eye) {
        if (!send(mine, tile, static_cast<std::uint32_t>(eye))) primary_refused = true;
        made_now(eye);
    };
    // The R8 hint has different marks in each tile. With a private right-eye copy, both possible interpretations of
    // Streamline's type-29 origin read the same marks. Keep the original tag for other targets or a failed allocation.
    auto* mask = static_cast<ID3D12Resource*>(whole->hint().resource);
    const auto state = static_cast<D3D12_RESOURCE_STATES>(whole->hint().state);
    const auto size = whole->shown();
    auto* hint = !g_no_hint && mask != vectors && mask != picture
                   ? render::EyeHint(mask, from, static_cast<UINT>(size.width), static_cast<UINT>(size.height), state, why)
                   : nullptr;
    if (hint) {
        if (!std::exchange(g_copied, true)) g_host->log("DLSS: the right eye reads a private R8 hint");
    } else {
        if (!std::exchange(g_shared, true)) g_host->log("DLSS: the right eye reads the shared hint by its tag");
        if (why == "no picture for the eye") g_no_hint = true;
    }
    ID3D12Resource* sky = nullptr;
    const auto passed = std::exchange(g_sky_frame, std::nullopt);
    if (const auto& warp = input.sky; warp && warp->drawn == drawn) {
        const auto depth = whole->depth();
        const bool follows = passed && passed->vectors == vectors && passed->drawn == drawn && passed->serial + 1 == warp->serial;
        auto& guides = GamePairGuides();
        const bool alone = input.turn && input.turn->drawn[0] != input.turn->drawn[1];
        const auto* const kept = guides.wanted() ? guides.Place(vectors, eyes, input.draw.id, alone) : nullptr;
        render::EyeWarp ways{warp->rows, decima::sky::Closer(*warp), warp->serial};
        if (const auto older = decima::sky::Older(*warp)) ways.older = {older->tile, older->rows, older->closer, older->beside, alone};
        ways.told = follows && passed->tells;
        ways.single = alone;
        if (one_eye::MeansHands()) ways.reach = warp->views[0].near_plane / kReach;
        sky = render::SkyMotion(list, eyes, {motion, vectors, motion_state}, static_cast<ID3D12Resource*>(depth.resource),
                                static_cast<D3D12_RESOURCE_STATES>(depth.state), ways, follows, why, kept);
        steps.Mark("vectors");
        if (sky) {
            g_sky_frame = {vectors, drawn, warp->serial, alone && ways.older && !ways.older->tile};
            if (kept) guides.Keep(*warp, input.draw.id, input.turn, FeetHeight::Of(GetTickCount64()));
            if (!std::exchange(g_active_sky, true)) g_host->log("DLSS: clear depth uses both cameras' sky motion");
            if (follows && !std::exchange(g_sky_follows, true)) g_host->log("DLSS: what moves over the sky keeps its own motion");
        } else if (!std::exchange(g_sky_warning, true)) {
            g_host->log(("DLSS: original sky motion retained: " + why + " (states " + std::to_string(depth.state) + "/" +
                         std::to_string(whole->motion().state) + ")").c_str());
        }
    }
    const bool single = input.turn && input.turn->drawn[0] != input.turn->drawn[1];
    const auto first = single && input.turn->drawn[1] ? Eye::Right : Eye::Left;  // whose history the left tile goes to
    // The whole of each eye at more pixels than the game's picture has of it, one after the other in one texture. The picture gets a smaller
    // copy, so that the eyes need no DLSS of their own, and what the copy lost is kept with the pair. False: they need it after all.
    const auto enlarge = [&] {
        const auto& made = input.middle->made;
        const auto wide = static_cast<UINT>(made.width), high = static_cast<UINT>(made.height);
        auto* const dense = render::LargerEye(picture, 0, wide, high, why);
        if (!dense) return false;
        g_larger = Larger{made, 0};
        if (hint) render::TakeFromPlace(list, from, {hint, mask, state});
        const auto told = "made: the whole eye, " + std::to_string(wide) + " x " + std::to_string(high);
        bool kept = true;
        for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {  // left eye first
            const auto& in_eye = side ? right : left;
            const auto eye = side ? Eye::Right : Eye::Left;
            const auto tile = PartOf(in_eye, {}, *input.middle);
            if (!send(Alone(*whole, tile, {dense, D3D12_RESOURCE_STATE_UNORDERED_ACCESS}, {side ? motion : sky, render::kEyeInputState},
                            side && hint ? Picture{hint, render::kEyeInputState} : Picture{}), tile, MiddleViewport(eye, input.middle->number))) {
                why = "DLSS refused it";  // for want of memory, as a rule
                return false;
            }
            made_now(eye);
            steps.Mark("larger dlss");
            const render::MiddlePlace all{static_cast<UINT>(tile.drawn_left), static_cast<UINT>(tile.drawn_top), static_cast<UINT>(tile.drawn.width), static_cast<UINT>(tile.drawn.height)};
            std::array<render::MiddleOutput, 2> outputs{};
            outputs[side] = {dense, all, all, static_cast<UINT>(in_eye.shown_left), static_cast<UINT>(in_eye.shown.width), static_cast<UINT>(in_eye.shown.height)};
            if (!render::PutSmaller(list, picture, output_state, outputs[side], why)) return false;
            steps.Mark("larger copy");
            kept = kept && GamePairGuides().KeepStops(list, vectors, picture, output_state, outputs, input.draw.id, told, why, side == 1);
            steps.Mark("larger stops");
        }
        g_middles.Made(*input.middle);
        g_larger_made = made;
        g_unmade = 0;
        g_unkept = kept ? 0 : g_unkept + 1;
        if (g_unkept > 8) g_unkept = 0, NoWholeEyes(why);
        return true;
    };
    bool enlarged = false;
    const auto enlarge_turn = [&] {
        const auto& size = input.larger->size;
        if (WholeSizeOf(whole->shown(), whole->shown()) != size) return false;  // the full size changed with this very pair
        g_larger = Larger{size.made, 0};
        const TurnFed fed{list, *whole, picture, vectors, hint ? mask : nullptr, state, {left, right}, {sky ? Picture{sky, render::kEyeInputState} : whole->motion(), Picture{motion, render::kEyeInputState}}, output_state};
        const bool made = EnlargeTurn(fed, *input.larger, input.turn->drawn, input.draw.id, send, why);
        const bool stretched = Stretched(drawn, whole->shown());
        one_eye::Enlarged(made, stretched);
        if (!made && stretched) return g_host->log(("DLSS: no eye wider than its tile: " + why).c_str()), false;
        if (!made) return NoWholeEyes(why), false;
        g_larger_made = size.made;
        for (std::size_t side = 0; side < 2; ++side) if (input.turn->drawn[side]) g_turns.Made(side, {size, input.turn->parts[side]});
        return true;
    };
    if ((sky || wide) && input.turn && input.larger && input.larger->all) {
        enlarged = enlarge_turn();
        if (enlarged) made_now(first);
        if (enlarged && !single) made_now(Eye::Right);
        steps.Mark("larger eyes");
    }
    if (sky && input.middle && WholeEye(*input.middle) && input.middle == WholeSizeOf(drawn, whole->shown())) {
        enlarged = enlarge();
        if (!enlarged) NoWholeEyes(why), steps.Mark("larger eyes");  // (else it has marked its own)
    }
    if (!enlarged && wide) {
        const auto colour = whole->colour();
        const auto pixels = [](std::int32_t length) { return static_cast<UINT>(length); };
        one_eye::Enlarged(false);
        if (!render::PutPlain(list, picture, output_state, static_cast<ID3D12Resource*>(colour.resource), static_cast<D3D12_RESOURCE_STATES>(colour.state),
                              pixels(left.drawn.width), pixels(left.drawn.height), pixels(left.shown.width), pixels(left.shown.height), why)) one_eye::Missed();
    } else if (!enlarged) {
        if (sky) {
            run(Alone(*whole, left, whole->output(), {sky, render::kEyeInputState}), left, first);
            if (hint) render::TakeFromPlace(list, from, {hint, mask, state});
        } else {
            run(Alone(*whole, left), left, first);
            render::TakeFromPlace(list, from, {motion, vectors, motion_state}, {hint, mask, state});
        }
        if (!single) {
            run(Alone(*whole, right, {output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS}, {motion, render::kEyeInputState},
                      {hint, render::kEyeInputState}), right, Eye::Right);
            render::PutInPlace(list, output, picture, to, output_state);
        }
        steps.Mark("both eyes");
    }
    if (!enlarged && sky && input.middle && input.middle == MiddleSizeOf(drawn, whole->shown())) {  // (else the full size changed with this very pair)
        const auto& full = input.middle->made;
        std::array<render::MiddleOutput, 2> outputs{};  // left eye first
        for (const auto eye : {Eye::Left, Eye::Right}) {
            const auto tile = MiddleTile(drawn, eye, *input.middle);
            const auto& in_eye = eye == Eye::Left ? left : right;
            // Room for a pair drawn in full, so that another share needs no other textures while the pairs run.
            const auto most = MiddleTile(whole->shown(), eye, *input.middle).drawn;
            const auto own = render::MiddleOfEye(picture, vectors, hint ? mask : nullptr, static_cast<unsigned>(eye),
                                                 static_cast<UINT>(most.width), static_cast<UINT>(most.height),
                                                 static_cast<UINT>(full.width), static_cast<UINT>(full.height), why);
            if (!own) {
                GamePairGuides().WantMiddle(false, why);
                break;
            }
            render::MiddlePlace part{static_cast<UINT>(tile.drawn_left - in_eye.drawn_left), static_cast<UINT>(tile.drawn_top),
                                     static_cast<UINT>(tile.drawn.width), static_cast<UINT>(tile.drawn.height)};
            render::TakeMiddle(list, eye == Eye::Left ? sky : motion, render::kEyeInputState, part, own->motion);
            part.left = static_cast<UINT>(tile.drawn_left);
            if (hint) render::TakeMiddle(list, mask, state, part, own->hint);
            if (!send(Alone(*whole, tile, {own->output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS}, {own->motion, render::kEyeInputState},
                            {own->hint, render::kEyeInputState}), tile, MiddleViewport(eye, input.middle->number))) {
                ++g_no_middles;
                GamePairGuides().RestMiddle("DLSS refused it");
                break;  // else what another pair left there would be laid on this one. The next pair tries again
            }
            const auto rect = [](std::int32_t from_left, std::int32_t top, Size size) {
                return render::MiddlePlace{static_cast<UINT>(from_left), static_cast<UINT>(top), static_cast<UINT>(size.width), static_cast<UINT>(size.height)};
            };
            outputs[eye == Eye::Left ? 0 : 1] = {own->output, rect(tile.drawn_left, tile.drawn_top, tile.drawn), rect(in_eye.drawn_left, 0, in_eye.drawn),
                                                static_cast<UINT>(in_eye.shown_left), static_cast<UINT>(in_eye.shown.width), static_cast<UINT>(in_eye.shown.height)};
        }
        // Before the trails of snow are cleaned away: both have the same ones, so the difference has none.
        if (outputs[0].dense && outputs[1].dense) {
            g_middles.Made(*input.middle);
            g_way_back = input.middle, g_no_middles = 0;
            GamePairGuides().KeepMiddle(list, vectors, picture, output_state, outputs, input.draw.id, why);
        }
        if (!GamePairGuides().middle_wanted()) g_host->log(("DLSS: the middle of each eye stays as it was: " + why).c_str());
    } else if (input.sky && !input.turn) {  // (with one eye in turn both see one wide field)
        SeeAhead(*input.sky);
    } else if (sky && input.turn && input.larger && !input.larger->all) {
        enlarge_turn();
    }
    if (!enlarged) steps.Mark("middles");
    if (sky) {
        const auto drew = whole->colour();
        const bool clean = render::CleanTrails(list, vectors, {static_cast<ID3D12Resource*>(drew.resource), static_cast<D3D12_RESOURCE_STATES>(drew.state)},
                                               {picture, output_state}, eyes, to, input.sky->serial, why, single);
        if (!std::exchange(clean ? g_trails : g_trail_warning, true))
            g_host->log(clean ? "DLSS: snow leaves no trail" : ("DLSS: snow keeps its trail: " + why).c_str());
    }
    steps.Mark("trails");
    steps.End();
    LetGoLarger(picture);
    TellHeld(drawn, whole->shown(), input.draw.id != 0);
    GamePairGuides().Hurry(CardTight());
    if (single) {
        // A single physical tile is always first, including when it belongs to the right eye.
        // A partial enlargement later in this pass is a second, cropped input, not the primary one.
        if ((!enlarged && (wide || primary_refused)) || (enlarged && (!input.larger || !input.larger->all)))
            return record(NativeLink::NoInput);
        const bool on_right = first == Eye::Right;
        const auto& tile = enlarged ? input.larger->parts[on_right ? 1 : 0] : left;
        (on_right ? trace.input_right : trace.input_left) = tile.drawn.width;
        (on_right ? trace.output_right : trace.output_left) = tile.shown.width;
        trace.input_height = tile.drawn.height;
        trace.output_height = tile.shown.height;
        return record(NativeLink::OneEye);
    }
    trace.input_left = left.drawn.width;
    trace.input_right = right.drawn.width;
    trace.input_height = left.drawn.height;
    trace.output_left = left.shown.width;
    trace.output_right = right.shown.width;
    trace.output_height = left.shown.height;
    record(NativeLink::TwoEyes);
}

std::int32_t OnTags(live::Original<SetTags>& original, const void* frame, const void* viewport, void* tags, std::uint32_t count,
                    void* commands) {
    HookTimer timer(Timed::DlssTags);
    if (g_eye.tile.drawn_left || g_eye.tile.drawn_top) MoveTags(tags, count, g_eye.tile, g_eye.copied_hint);
    return timer.Aside([&] { return original(frame, viewport, tags, count, commands); });
}

std::int32_t OnFeature(live::Original<EvaluateFeature>& original, std::uint32_t feature, const void* frame, const void** inputs, std::uint32_t count,
                       void* commands) {
    const auto result = original(feature, frame, inputs, count, commands);
    g_eye.refused |= result != 0;
    return result;
}

void OnNative(live::Original<Evaluate>& original, void* upscaler, const void* arguments, void* frame, std::uint32_t viewport) {
    if (!g_native_fsr || viewport) return original(upscaler, arguments, frame, viewport);
    const auto input = g_frames.Take(frame);
    const auto whole = g_before && input.draw.id ? ReadArguments(arguments) : std::nullopt;
    if (!whole) {
        if (g_before && input.draw.id) fsr::RefusePlayer("VR stopped. Missing AMD FSR images.");
        return original(upscaler, arguments, frame, viewport);
    }
    if (!std::exchange(g_observed, true)) fsr::Observe(*g_host, upscaler, *whole, input.drawn);
    NativeEvaluation trace{input.draw, input.constants_at};
    if (fsr::Try(*g_host, upscaler, *whole, input.drawn, trace)) {
        trace.link = NativeLink::TwoEyes;
    } else {
        // The original common dispatch selects the game's FSR AA, with its own untouched context.
        if (FsrOnly(GetModuleHandleW(nullptr))) original(upscaler, Together(*whole, input.drawn).bytes.data(), frame, viewport);
        else original(upscaler, arguments, frame, viewport);
        trace.link = NativeLink::Shared;
    }
    trace.recorded = QpcTicks();
    RecordNativeEvaluation(trace);
}

const char* Hook(const live::Host& host) {
    if (fsr::Player() || (host.ask && decima::fsr::NativeTrial())) {
        void* const common = Find(host, decima::fsr::kUpscale);
        void* const constants = Find(host, kSignatures[1]);
        g_jitter = reinterpret_cast<JitterRecord*>(Find(host, kSignatures[2]));
        if (!common || !constants || !g_jitter || !live::Hook<OnNative>::Set(host, common) ||
            !live::Hook<OnConstants>::Set(host, constants)) return "the common upscaler could not be observed";
        if (!fsr::Player()) fsr::Audit(host);
        g_native_fsr = g_hooked = true;
        host.log("FSR native: common upscaler, one set of constants, no DLSS tags");
        return nullptr;
    }
    std::array<void*, std::size(kSignatures)> places;
    for (std::size_t i = 0; i < places.size(); ++i) {
        places[i] = Find(host, kSignatures[i]);
        if (!places[i]) return "the game's DLSS is unavailable in this build";
    }
    const auto streamline = GetModuleHandleW(L"sl.interposer.dll");
    void* tags = streamline ? reinterpret_cast<void*>(GetProcAddress(streamline, "slSetTagForFrame")) : nullptr;
    if (!tags) return "the game runs without Streamline";
    g_jitter = reinterpret_cast<JitterRecord*>(places[2]);
    g_hooked = live::Hook<OnEvaluate>::Set(host, places[0]) && live::Hook<OnConstants>::Set(host, places[1]) &&
               live::Hook<OnTags>::Set(host, tags);
    // Not needed for what the game itself does: only Streamline tells that DLSS made nothing.
    void* const feature = reinterpret_cast<void*>(GetProcAddress(streamline, "slEvaluateFeature"));
    if (g_hooked && !(feature && live::Hook<OnFeature>::Set(host, feature))) host.log("DLSS: Streamline does not say whether it worked");
    return g_hooked ? nullptr : "a hook of the game's DLSS was refused";
}

}  // namespace

void HookEyeDlss(const live::Host& host) {
    if (!fsr::Player() && !decima::fsr::NativeTrial()) HookReflex(host);  // of the same Streamline
    HearPictureForm(&host);
    one_eye::Hear(&host);
    if (g_tried) return;
    g_tried = true;
    g_host = &host;
    HoldWayBack(g_way_back.has_value());
    if (const char* why = Hook(host)) {
        if (fsr::Player()) {
            fsr::RefusePlayer("VR stopped. The game's AMD FSR functions could not be observed.");
            host.log(why);
        } else host.log((std::string("both eyes at full size without DLSS: ") + why).c_str());
    }
}

std::uint64_t LargerAnew() { return g_larger_anew; }

void ForgetEyeDlss() {
    one_eye::Hear(nullptr);
    HearPictureForm(nullptr);
    RestEyeDlss();
    ForgetReflex();
    g_frames = {};
    g_active_sky = g_sky_follows = g_sky_warning = g_trails = g_trail_warning = false;
    g_sky_frame.reset();
    GamePairGuides().Forget();
    render::GameSteps().Forget();
    g_eye = {};
    g_copied = g_shared = g_no_hint = false;
    g_observed = false;
    if (g_native_fsr) fsr::Forget(*g_host);
    g_native_fsr = false;
    g_middles = {};
    g_turns = {};
    g_larger.reset();  // the game's picture goes on holding them
    g_unkept = g_no_middles = 0;
    g_unmade = 0;
    g_rests = false, g_turn_rests = {};
    render::ForgetStops();
    g_shown = {};
    g_ahead.reset();
    g_tried = g_hooked = g_told = false;
}

bool CanReplacePico() {
    return g_hooked && !g_native_fsr && decima::dlss::CanReplacePico(GetModuleHandleW(nullptr));
}

bool ReplacePico() {
    if (g_before || !CanReplacePico()) return false;
    const auto game = GetModuleHandleW(nullptr);
    g_before = SwapOptions(game, kDlss, kPico);
    if (g_before) LimitForPico(true);
    return g_before && Asked(game);
}

void AskForDlss() {
    if (!g_hooked || g_before) return;
    const auto game = GetModuleHandleW(nullptr);
    if (!g_native_fsr) {
        g_before = SwapOptions(game, kDlss);
        return;
    }
    const bool player = fsr::Player();
    if (player && (fsr::PlayerFailure() || !RadeonReady(game))) {
        fsr::RefusePlayer("VR stopped. The game's AMD FSR capabilities changed.");
        return;
    }
    if (!player) g_host->log(("FSR before: " + FsrState(game)).c_str());
    g_before = SwapOptions(game, decima::fsr::kFsr);
    if (!player) g_host->log(("FSR after: swapped=" + std::to_string(g_before.has_value()) + " " + FsrState(game)).c_str());
    if (!g_before || !FsrOnly(game)) {
        fsr::RefusePlayer("VR stopped. The game's AMD FSR profile could not be confirmed.");
        g_host->log("FSR refused: unverified native profile");
        RestEyeDlss();
    } else if (!player) g_host->log("FSR native: AA=5 method=0 Streamline=off DLSS_context=null");
}

void RestEyeDlss() {
    if (g_before && g_before->before == kPico) LimitForPico(false);
    one_eye::Rest();
    if (g_native_fsr) fsr::Rest(*g_host, true);
    if (g_before && !RestoreOptions(GetModuleHandleW(nullptr), g_before)) {
        if (g_native_fsr) fsr::RefusePlayer("VR stopped. Desktop graphics options could not be restored.");
        g_host->log(g_native_fsr ? "FSR refused: failed to restore graphics options" :
                                  "VR: graphics options changed or restoration was refused. No delayed write.");
    }
    g_drawn = {};
    g_restart = true;
    g_sky.reset();
    g_prior.reset(), g_older.reset();
}

void RestartEyeDlss() {
    g_restart = true;
    g_prior.reset(), g_older.reset();
}

void SendViewToDlss(const void* source) {
    one_eye::Rest();
    const auto views = g_before ? decima::ReadSourceViews(source) : std::nullopt;
    g_drawn = views && views->view ? Size{views->view->viewport[2], views->view->viewport[3]} : Size{};
    g_restart = true;
    g_sky.reset();
    g_prior.reset(), g_older.reset();
}

bool SendEyesToDlss(const void* renderer, decima::EyeRecords& pair) {
    if (g_native_fsr && fsr::PlayerFailure()) return false;
    const auto pixels = g_before ? ReadJitter(renderer) : std::nullopt;
    if (!pixels || !JitterEyes(pair, one_eye::Goes() ? one_eye::ShiftOf(*pixels) : *pixels, *g_jitter)) {
        if (g_native_fsr) fsr::RefusePlayer("VR stopped. The AMD FSR camera shift was unavailable.");
        return false;
    }
    g_drawn = DrawnSize(pair);
    g_sky.reset();
    std::uint32_t serial = 0;
    if (const auto* at = decima::haze::FrameCounter(GetModuleHandleW(nullptr));
        at && decima::ReadMemory(reinterpret_cast<std::uintptr_t>(at),serial))
        g_sky = decima::sky::Read(pair, serial);
    if (one_eye::Goes()) one_eye::Number(g_sky ? serial : 0), NumberLimbs(serial);
    return true;
}

DlssSourceScope UsePreparedEyeDlss(NativeDraw draw) {
    return {std::exchange(g_drawn, Size{}), g_sky, draw};
}

}  // namespace ds2
