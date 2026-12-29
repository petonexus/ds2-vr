#include "ds2/cargo_hold.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <utility>

#include "core/json.h"
#include "decima/arm_pose.h"
#include "decima/cargo_hang.h"
#include "ds2/find.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

constexpr std::uint64_t kArriveMs = 5000;  // the game's pick-up animation, at most
constexpr float kInHand = .25f;            // from the wrist to what the game hangs a piece from
constexpr std::uint64_t kSettleMs = 1000, kWindowMs = 750;

// A piece that a hand took, from the close of the hand until the hand is empty again.
struct Hold {
    std::uint64_t id, asked;
    std::uintptr_t entity;
    std::optional<core::Pose> taken;  // by an edge: in the wrist, from now on
    std::optional<core::Pose> local;  // the matrix that puts it there, last time
    core::Vec3 low, high;             // of its box, before the handle folded out
    std::optional<core::Vec3> also;   // on the piece, in its own axes: where the other palm closed on it
    float both = 0;                   // how far that hand has a say by now, from 0 to 1
    std::optional<core::Pose> shared;  // in the wrist, between both hands
    std::optional<core::Pose> handle;  // in its own axes, as long as the piece goes over from `taken` to hang by it
    float onto = 0;                    // how far it has come, from 0 to 1
    const std::optional<core::Pose>& placed() const { return shared ? shared : taken; }
    std::uint64_t came = 0;           // into the hand
    int missed = 0;                   // readings in a row in which the game reports an empty hand
};

// For a trial: how far a held piece strayed lately from its place in the wrist, which is the one it had when it had settled.
class Stray {
public:
    void See(std::uint64_t now, std::uint64_t came, const core::Pose& in_wrist);
    std::optional<float> most() const { return rest_ ? std::optional(std::max(before_, lately_)) : std::nullopt; }

private:
    std::optional<core::Pose> rest_;
    std::uint64_t window_ = 0;
    float before_ = 0, lately_ = 0;
};
struct Hand {
    std::optional<Hold> hold;
    int joint = -1;                   // of the wrist, in the player's model
    std::optional<core::Pose> wrist;  // there, now
    std::optional<core::PalmNow> palm;  // of the glove that is drawn, now
    std::optional<core::HandCurl> round;  // how far its fingers close round its piece, or round that of the other hand
    std::optional<core::Vec3> handle_at;     // of the nearest loose piece, when it was seen
    std::optional<core::CargoBox> box;
    std::uint64_t by_handle = 0, by_edge = 0, refused = 0, hung = 0;
    float gap = 0;
    // For a trial, and empty as long as nothing measured it.
    std::optional<core::Pose> seen;   // in the player's model, when the game placed it last
    std::optional<float> let_go;      // metres that it went as the hand let go
    Stray placed, posed;              // as the game placed it, and after the arm was posed again
    std::optional<bool> swings;       // whether the game lets it trail behind the hand
};

bool g_tried = false;  // commands and mod stop are serialized by the host
std::atomic<bool> g_ready = false, g_watching = false;
std::optional<decima::HangTables> g_tables;
std::mutex g_lock;
std::uintptr_t g_player = 0;
std::uint64_t g_felt = 0;
std::array<Hand, 2> g_hands;

core::Pose PoseOf(const core::CargoBox& box) { return {core::FromAxes(box.right, box.forward, box.up), box.at}; }

std::optional<core::Vec3> HandleIn(const decima::LoosePiece& piece, const core::CargoBox& box) {
    const auto own = decima::ReadPieceHandle(piece.piece, piece.id, *g_tables);
    return own ? std::optional(core::Placed(PoseOf(box), *own).position) : std::nullopt;
}

void WatchLocked() { g_watching = g_hands[0].hold || g_hands[1].hold; }

float Apart(const core::Pose& a, const core::Pose& b) {
    float most = 0;
    for (const core::Vec3 p : {core::Vec3{}, core::Vec3{.3f, 0, 0}, core::Vec3{0, .3f, 0}, core::Vec3{0, 0, .3f}})
        most = std::max(most, core::Length(core::Placed(a, {{}, p}).position - core::Placed(b, {{}, p}).position));
    return most;
}

std::optional<core::Pose> InPlayer(std::uintptr_t entity) {
    const auto body = decima::ReadEntityFrame(reinterpret_cast<const void*>(g_player));
    const auto piece = decima::ReadEntityFrame(reinterpret_cast<const void*>(entity));
    if (!body || !piece) return {};
    return core::Pose{core::FromAxes(body->Direction(piece->right), body->Direction(piece->forward), body->Direction(piece->up)),
                      body->Point(piece->position)};
}

void Stray::See(std::uint64_t now, std::uint64_t came, const core::Pose& in_wrist) {
    if (!rest_ && now - came >= kSettleMs) rest_ = in_wrist, window_ = now;
    if (!rest_) return;
    if (now - window_ >= kWindowMs) before_ = std::exchange(lately_, 0.f), window_ = now;
    lately_ = std::max(lately_, Apart(in_wrist, *rest_));
}

// From the wrist of this hand to what the game hangs the piece from. Nothing where that is far from it: the hook is then the back's
// or the other hand's, and the piece is on its way there.
std::optional<core::Pose> HookOf(const Hand& hand, const decima::Hung& hung) {
    const auto model = decima::PlayerModel(g_player);
    const auto wrist = decima::ReadModelJoint(model, hand.joint), joint = decima::ReadModelJoint(model, hung.joint);
    if (!wrist || !joint) return {};
    const auto hook = core::Placed(core::Inverse(*wrist), core::Placed(*joint, hung.hook));
    return core::Length(hook.position) <= kInHand ? std::optional(hook) : std::nullopt;
}

core::Pose Blend(const core::Pose& from, const core::Pose& to, float part) {
    return {core::Between(from.orientation, to.orientation, part), from.position + (to.position - from.position) * part};
}

// Before the game places something: when it is a piece that a hand took by an edge, the game shall place it there, once.
std::optional<decima::GamesHang> HangByTheEdge(void* mover) {
    // Without the headset, or in the game's own scene, the animation's hand holds the piece, by its handle.
    if (!SteeredLately(GetTickCount64()) || AnotherCamera()) return {};
    const auto entity = decima::MovedEntity(mover);
    const std::lock_guard lock(g_lock);
    for (auto& hand : g_hands) {
        if (!entity || !hand.hold || !hand.hold->placed() || hand.hold->entity != entity) continue;
        const auto hung = decima::ReadHung(mover, entity, *g_tables);
        const auto hook = hung ? HookOf(hand, *hung) : std::nullopt;
        if (!hook) continue;
        const auto& hold = *hand.hold;
        const auto there = hold.handle ? Blend(*hold.placed(), core::Placed(*hook, core::Inverse(*hold.handle)), hold.onto) : *hold.placed();
        hand.hold->local = core::StackedAsTaken(*hook, there);
        ++hand.hung;
        return decima::HangAt(mover, *hand.hold->local);
    }
    return {};
}

void SeePlaced(void* mover) {
    const auto entity = decima::MovedEntity(mover);
    const std::lock_guard lock(g_lock);
    for (auto& hand : g_hands) {
        if (!entity || !hand.hold || hand.hold->entity != entity || (hand.hold->placed() && !hand.hold->local)) continue;
        const auto hung = decima::ReadHung(mover, entity, *g_tables);
        const auto wrist = decima::ReadModelJoint(decima::PlayerModel(g_player), hand.joint);
        if (!hung || !wrist || !HookOf(hand, *hung)) continue;
        const auto now = GetTickCount64();
        if (!hand.hold->came) hand.hold->came = now;
        hand.swings = hung->swings;
        if ((hand.seen = InPlayer(entity))) hand.placed.See(now, hand.hold->came, core::Placed(core::Inverse(*wrist), *hand.seen));
        return;
    }
}

core::CargoBox BoxAt(const core::Pose& pose, const Hold& hold) {
    const auto axis = [&](core::Vec3 v) { return core::Rotate(pose.orientation, v); };
    return {pose.position, axis({1, 0, 0}), axis({0, 1, 0}), axis({0, 0, 1}), hold.low, hold.high};
}

// Where the piece of this hand is while the other one holds it too. False when that hand is not on it any more.
bool ShareLocked(Hand& hand, const Hand& other, float elapsed) {
    constexpr float kComesMs = 90;
    auto& hold = *hand.hold;
    if (!hand.wrist || !hand.palm || !other.palm) return true;  // for a moment without tracking everything stays
    if (!hold.also) {
        // Held by its handle until now, it hangs as the game has it. From here on the two hands turn it.
        if (!hold.taken) {
            const auto now = InPlayer(hold.entity);
            if (!now) return true;
            hold.taken = core::Placed(core::Inverse(*hand.wrist), *now);
        }
        const auto box = BoxAt(core::Placed(*hand.wrist, *hold.taken), hold);
        hold.also = core::Placed(core::Inverse(PoseOf(box)), {{}, core::NearestOn(other.palm->at, box)}).position;
        hold.both = 0;
        hold.handle.reset();
    }
    const auto alone = core::Placed(*hand.wrist, *hold.taken);
    hold.also = core::SlidesTo(BoxAt(alone, hold), hand.palm->at, *hold.also, other.palm->at);
    const auto between = core::BetweenHands(alone, hand.palm->at, *hold.also, other.palm->at);
    if (!between) return false;
    hold.both = core::Eased(hold.both, 1.f, elapsed, kComesMs);
    hold.shared = core::Placed(core::Inverse(*hand.wrist), Blend(alone, *between, hold.both));
    return true;
}

// The hand that stays keeps the piece as both had it.
void AloneLocked(Hold& hold) {
    if (hold.shared) hold.taken = std::exchange(hold.shared, std::nullopt);
    hold.also.reset();
    hold.both = 0;
}

// The piece goes over to its handle in a moment, and from then on hangs as the game has it.
void OntoTheHandle(Hold& hold, float elapsed) {
    constexpr float kComesMs = 60;
    if (!hold.handle || !hold.local) return;
    hold.onto = core::Eased(hold.onto, 1.f, elapsed, kComesMs);
    if (hold.onto < .98f) return;
    hold.handle.reset();
    hold.taken.reset();
    hold.local.reset();
}

void RoundLocked(std::size_t side) {
    auto& hand = g_hands[side];
    auto& other = g_hands[1 - side];
    hand.round.reset();
    if (!hand.palm) return;
    if (hand.hold && hand.hold->came) {
        if (!hand.hold->placed()) hand.round = core::kAroundHandle;
        else if (hand.wrist) hand.round = core::CurlOnto(*hand.palm, BoxAt(core::Placed(*hand.wrist, *hand.hold->placed()), *hand.hold));
    } else if (other.hold && other.hold->also && other.hold->placed() && other.wrist) {
        hand.round = core::CurlOnto(*hand.palm, BoxAt(core::Placed(*other.wrist, *other.hold->placed()), *other.hold));
    }
}

void OnHangPiece(live::Original<decima::HangPiece>& original, void* mover, bool settle) {
    if (!g_watching.load(std::memory_order_relaxed)) return original(mover, settle);
    // The game is asked once, with the piece's place already right: a piece that swings learns its way from every call.
    const auto before = HangByTheEdge(mover);
    original(mover, settle);
    if (before) {
        decima::HangAsBefore(mover, *before);
    } else if (const auto late = HangByTheEdge(mover)) {
        // The first call in a slot. Only in it the game looks up which joint the hook is on.
        original(mover, false);
        decima::HangAsBefore(mover, *late);
    }
    SeePlaced(mover);
}

}  // namespace

void StartCargoHold(const live::Host& host) {
    if (std::exchange(g_tried, true)) return;
    auto* hang = Find(host, decima::kHangPiece);
    g_tables = decima::ResolveHangTables(hang);
    if (!g_tables || !live::Hook<OnHangPiece>::Set(host, hang)) {
        host.log("cargo hold: the mover of a piece is not as this build has it, so a hand holds every piece by its handle");
        return;
    }
    g_ready = true;
}

void StopCargoHold() {
    g_ready = g_watching = g_tried = false;
    const std::lock_guard lock(g_lock);
    g_player = 0;
    g_hands = {};
}

std::array<bool, 2> FeelCargoHold(std::uint64_t now, const Wrists& wrists) {
    std::array<bool, 2> parted{};
    if (!g_ready) return parted;
    const std::lock_guard lock(g_lock);
    if (g_player != wrists.player) g_hands = {};
    g_player = wrists.player;
    const float elapsed = static_cast<float>(now - std::min(now, std::exchange(g_felt, now)));
    for (std::size_t side = 0; side < g_hands.size(); ++side) {
        auto& hand = g_hands[side];
        hand.joint = wrists.joints[side];
        hand.wrist = decima::ReadModelJoint(decima::PlayerModel(wrists.player), hand.joint);
        hand.palm = wrists.palms[side];
    }
    for (std::size_t side = 0; side < g_hands.size(); ++side) {
        auto& hand = g_hands[side];
        if (!hand.hold) continue;
        if (hand.hold->came) {
            if (wrists.also[1 - side] != hand.hold->id) AloneLocked(*hand.hold);
            else if (!ShareLocked(hand, g_hands[1 - side], elapsed)) AloneLocked(*hand.hold), parted[1 - side] = true;
            OntoTheHandle(*hand.hold, elapsed);
        }
        const auto piece = hand.hold->came ? InPlayer(hand.hold->entity) : std::nullopt;
        const auto held = wrists.pieces[side];  // the game can swap the piece for another without an empty hand between them
        if (wrists.holding[side] && (held == decima::kNoPiece || held == hand.hold->id)) {
            if (std::exchange(hand.hold->missed, 0)) hand.let_go.reset();
            if (piece && hand.wrist) hand.posed.See(GetTickCount64(), hand.hold->came, core::Placed(core::Inverse(*hand.wrist), *piece));
        } else if (hand.hold->came || (now > hand.hold->asked && now - hand.hold->asked > kArriveMs)) {
            // One empty reading alone can be wrong, and would throw the piece from the edge onto its handle.
            if (hand.hold->missed++) hand.hold.reset();
            else if (piece && hand.seen) hand.let_go = Apart(*piece, *hand.seen);
        }
    }
    for (std::size_t side = 0; side < g_hands.size(); ++side) RoundLocked(side);
    WatchLocked();
    return parted;
}

std::array<std::optional<core::HandCurl>, 2> CargoCurls() {
    const std::lock_guard lock(g_lock);
    return {g_hands[0].round, g_hands[1].round};
}

std::optional<core::CargoBox> CargoBoxIn(const decima::LoosePiece& piece, const decima::BodyFrame& body) {
    const auto box = decima::ReadPieceBox(piece.piece, piece.id);
    if (!box) return {};
    return core::CargoBox{body.Point(box->world.position), body.Direction(box->world.right), body.Direction(box->world.forward),
                          body.Direction(box->world.up), box->low, box->high};
}

void SeeCargo(std::size_t side, const decima::LoosePiece* piece, const std::optional<core::CargoBox>& box) {
    if (!g_ready) return;
    const auto handle = piece && box ? HandleIn(*piece, *box) : std::nullopt;
    const std::lock_guard lock(g_lock);
    g_hands[side].handle_at = handle;
    g_hands[side].box = piece ? box : std::nullopt;
}

std::optional<CargoTake> TakeCargoBy(std::size_t side, const decima::LoosePiece& piece, core::Vec3 palm,
                                     std::optional<core::Vec3> glove, const std::optional<core::CargoBox>& box) {
    CargoTake take{{}, piece.piece, {}, box};
    if (!g_ready || !box) return take;
    const auto handle = HandleIn(piece, *box);
    const auto grip = core::ChooseCargoGrip(palm, glove, *box, handle);
    const std::lock_guard lock(g_lock);
    auto& hand = g_hands[side];
    if (grip) {
        hand.gap = grip->gap;
        if (grip->by == core::CargoGrip::By::Edge) {
            if (!hand.wrist || !hand.palm) return take;  // nothing says where to keep the piece
            auto held = PoseOf(*box);
            held.position = held.position + hand.palm->at - grip->at;
            take.in_wrist = core::Placed(core::Inverse(*hand.wrist), held);
        }
        take.by = grip->by;
        return take;
    }
    const auto touches = [&](core::Vec3 at) { return core::CargoGap(at, *box) <= core::kGloveTouch; };
    // A hand that only reaches the piece takes it by the handle, as from standing over it. Without a known handle a face holds too.
    if (!handle || !(touches(palm) || (glove && touches(*glove)))) return take;
    ++hand.refused;
    return {};
}

bool HoldsToo(std::uintptr_t piece, std::uint64_t id, core::Vec3 palm, std::optional<core::Vec3> glove, const core::CargoBox& box) {
    return g_ready && core::ChooseCargoGrip(palm, glove, box, HandleIn({piece, id, {}}, box)).has_value();
}

CargoTake TakeOver(std::size_t from, std::uintptr_t piece, std::uint64_t id) {
    CargoTake take{{}, piece, {}, {}};
    const std::lock_guard lock(g_lock);
    const auto& hand = g_hands[from];
    const auto& other = g_hands[1 - from];
    if (!hand.hold || hand.hold->id != id || !hand.hold->placed() || !hand.wrist || !other.wrist) return take;
    const auto now = core::Placed(*hand.wrist, *hand.hold->placed());
    take.by = core::CargoGrip::By::Edge;
    take.in_wrist = core::Placed(core::Inverse(*other.wrist), now);
    take.box = BoxAt(now, *hand.hold);
    const auto own = decima::ReadPieceHandle(piece, id, *g_tables);
    if (!own || !other.palm) return take;
    const auto grip = core::ChooseCargoGrip(other.palm->at, {}, *take.box, core::Placed(now, *own).position);
    if (grip && grip->by == core::CargoGrip::By::Handle) take.by = grip->by, take.handle = own;
    return take;
}

bool HoldsBesideAFace(const CargoTake& take, core::Vec3 palm, std::optional<core::Vec3> glove, const std::optional<core::CargoBox>& box) {
    if (!take.by || !box) return false;
    if (*take.by == core::CargoGrip::By::Handle) return true;
    // The nearest point of a case that stands beside is always its edge, however far into the other's face the hand is.
    return std::min(core::CargoGap(palm, *box), glove ? core::CargoGap(*glove, *box) : INFINITY) <= core::kBesideAFace;
}

void KeepCargoAsTaken(std::size_t side, std::uint64_t id, const CargoTake& take) {
    if (!g_ready) return;
    const auto entity = decima::PieceEntity(take.piece, id);
    const std::lock_guard lock(g_lock);
    auto& hand = g_hands[side];
    hand.hold.reset();
    hand.seen.reset();
    hand.let_go.reset();
    hand.placed = hand.posed = {};
    hand.swings.reset();
    // The other hand may have asked for this very piece and never got it.
    if (auto& other = g_hands[1 - side]; other.hold && other.hold->entity == entity) other.hold.reset();
    if (entity) {
        hand.hold = Hold{.id = id, .asked = GetTickCount64(), .entity = entity, .taken = take.in_wrist};
        hand.hold->handle = take.handle;
        if (take.box) hand.hold->low = take.box->low, hand.hold->high = take.box->high;
    }
    if (take.in_wrist && entity && !take.handle) ++hand.by_edge;
    else if (take.by) ++hand.by_handle;
    WatchLocked();
}

std::string CargoHoldReport() {
    const auto point = [](core::Vec3 v) { return core::Json().Add("x", v.x).Add("y", v.y).Add("z", v.z).Text(); };
    const auto axes = [&](const core::Pose& pose) {
        const auto axis = [&](core::Vec3 v) { return point(core::Rotate(pose.orientation, v)); };
        return core::Json().Raw("at", point(pose.position)).Raw("right", axis({1, 0, 0})).Raw("forward", axis({0, 1, 0})).Raw("up", axis({0, 0, 1})).Text();
    };
    const auto metres = [](std::optional<float> value) { return value ? std::to_string(*value) : std::string("null"); };
    const auto one = [&](const Hand& hand) {
        core::Json json;
        json.Add("by_handle", hand.by_handle).Add("by_edge", hand.by_edge).Add("refused", hand.refused).Add("hung", hand.hung)
            .Raw("swings", !hand.swings ? "null" : *hand.swings ? "true" : "false").Add("gap", hand.gap).Add("edge_held", hand.hold && hand.hold->local.has_value())
            .Raw("let_go", metres(hand.let_go)).Raw("strays_placed", metres(hand.placed.most())).Raw("strays_posed", metres(hand.posed.most()))
            .Raw("piece", hand.hold && hand.seen ? axes(*hand.seen) : "null")
            .Raw("handle_at", hand.handle_at ? point(*hand.handle_at) : "null");
        if (!hand.box) return json.Raw("box", "null").Text();
        const auto& box = *hand.box;
        return json.Raw("box", core::Json().Raw("at", point(box.at)).Raw("right", point(box.right)).Raw("forward", point(box.forward))
                                   .Raw("up", point(box.up)).Raw("low", point(box.low)).Raw("high", point(box.high)).Text()).Text();
    };
    const std::lock_guard lock(g_lock);
    return core::Json().Add("ready", g_ready.load()).Raw("left", one(g_hands[0])).Raw("right", one(g_hands[1])).Text();
}

}  // namespace ds2
