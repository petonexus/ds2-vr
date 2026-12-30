#include "core/hand_grab.h"

#include <cmath>

namespace core {
namespace {

constexpr float kCloses = 0.7f, kOpens = 0.4f;
constexpr std::uint64_t kReachingMs = 300;  // how long a close may wait for the game's next try
constexpr std::uint64_t kArrivesMs = 3000;  // how long the game may take to bring the piece into the hand
constexpr std::uint64_t kGapMs = 250;       // samples farther apart than this are not one hand going on
constexpr std::uint64_t kReturnsMs = 300;   // closed for this long after a gap, a hand has been closed all the while
constexpr float kBehind = 0.05f, kBelow = 0.25f;  // metres from the shoulder

bool Squeezed(bool was, float value) { return was ? value > kOpens : value > kCloses; }
bool Open(float grip, float trigger, float most = kOpens) { return grip >= 0 && grip <= most && trigger >= 0 && trigger <= most; }

}  // namespace

void HandGrab::Feel(std::uint64_t now, float grip, float trigger, bool tracked, float grip_input, float trigger_input) {
    const bool missing = !tracked || !(grip >= 0 && grip <= 1 && trigger >= 0 && trigger <= 1 &&
                                       grip_input >= 0 && grip_input <= 1 && trigger_input >= 0 && trigger_input <= 1);
    const bool gap = felt_at_ && (now < *felt_at_ || now - *felt_at_ > kGapMs);
    if (missing || gap) {
        const bool held = held_before_ || (kept_ && (grip_ || trigger_) && !releasing_);
        const auto piece = held_before_ ? before_ : owned_;
        *this = HandGrab{};
        wait_open_ = true;
        if ((held_before_ = held)) before_ = piece;
    }
    if (missing) return;
    if (wait_open_ && !felt_at_) {
        // A tracked opening starts a new sequence, with no reach or release on that sample.
        if (!(grip_input > kOpens || trigger_input > kOpens)) held_before_ = false;
        if (Open(grip, trigger) && Open(grip_input, trigger_input)) felt_at_ = now;
        if (!held_before_) return;
        if (!back_at_ || now < *back_last_ || now - *back_last_ > kGapMs) back_at_ = now;
        back_last_ = now;
        if (now - *back_at_ < kReturnsMs) return;
        wait_open_ = held_before_ = false;
        kept_ = true;
        physical_ = grip_ = grip_input > kOpens;
        trigger_ = trigger_input > kOpens;  // the game's own button for the hand holds a piece as well
        owned_ = before_;
        felt_at_ = now;
        return;
    }
    wait_open_ = false;
    felt_at_ = now;
    const bool was = physical_;
    physical_ = Squeezed(physical_, grip_input);
    grip_ = physical_;
    trigger_ = Squeezed(trigger_, trigger_input);
    if (releasing_ && (grip_ || trigger_) && (grip_input > kCloses || trigger_input > kCloses)) {
        releasing_ = false;
        owned_.reset();  // only a new physical squeeze can take over a replacement
    }
    if (physical_ && !was && !InFlight(now)) reached_at_ = now;
    if (!physical_) {
        reached_at_.reset();
        selected_.reset();
    }
}

bool HandGrab::InFlight(std::uint64_t now) const {
    return asked_at_ && now >= *asked_at_ && now - *asked_at_ <= kArrivesMs;
}

bool HandGrab::Reaching(std::uint64_t now) const {
    return reached_at_ && now >= *reached_at_ && now - *reached_at_ <= kReachingMs;
}

bool HandGrab::Select(std::uint64_t now, std::uint64_t id) {
    if (!Reaching(now) || (selected_ && *selected_ != id)) return false;
    selected_ = id;
    return true;
}

bool HandGrab::Controls(std::uint64_t id) {
    if (!kept_ || wait_open_) return false;
    if (!owned_ && !releasing_ && (grip_ || trigger_) && (!selected_ || *selected_ == id)) owned_ = id;
    return owned_ == id;
}

void HandGrab::Asked(std::uint64_t now, std::optional<std::uint64_t> id) {
    if (!felt_at_ || wait_open_) return;  // tracking can disappear while the game's pick-up is in flight
    reached_at_.reset();
    asked_at_ = now;
    owned_ = id ? id : selected_;
    releasing_ = false;
    kept_ = true;
}

bool HandGrab::LetsGo(std::uint64_t now, bool holding, float grip_input, float trigger_input, bool throw_open) {
    const bool closed = grip_ || trigger_;
    if (holding) {
        asked_at_.reset();
        if (closed) kept_ = true;
        // A direct backpack transfer can arrive before the visual curl catches up with a real squeeze.
        // Fingers that opened may hover over the edge. Only a new squeeze takes the opening back.
        const bool release = kept_ && (!closed || throw_open) && Open(grip_input, trigger_input, releasing_ ? kCloses : kOpens);
        if (release) releasing_ = true;
        return release;
    }
    if (!InFlight(now)) {
        asked_at_.reset();
        kept_ = releasing_ = false;
        owned_.reset();
    }
    return false;
}

bool BehindTheShoulder(Vec3 hand, Vec3 shoulder, Vec3 forward, Vec3 up, float margin) {
    const auto from = hand - shoulder;
    return Dot(from, forward) < -kBehind - margin && Dot(from, up) > -kBelow + margin;
}

bool AtBackpackShoulder(Vec3 hand, Vec3 shoulder, Vec3 forward, Vec3 up) {
    const auto from = hand - shoulder;
    const auto behind = -Dot(from, forward), above = Dot(from, up);
    const auto across = std::abs(Dot(from, Cross(forward, up)));
    return behind >= .10f && behind <= .38f && above >= -.16f && above <= .23f && across <= .17f;
}

bool CargoWithinReach(Vec3 palm, Vec3 piece) {
    const auto d = palm - piece;
    const float gap = Length(d);
    if (gap <= 0.30f) return true;
    // Only above a case whose origin is at foot level. Prefer the nearer piece when several overlap.
    return gap <= kFloorReach && d.z > 0 && std::abs(piece.z) <= 0.16f && d.x * d.x + d.y * d.y <= 0.18f * 0.18f;
}

float CargoGap(Vec3 point, const CargoBox& box) {
    const auto from = point - box.at;
    // A corrupt coordinate stays one, so it is never near.
    const auto outside = [](float at, float low, float high) { return at < low ? low - at : at > high ? at - high : at * 0; };
    return Length({outside(Dot(from, box.right), box.low.x, box.high.x), outside(Dot(from, box.forward), box.low.y, box.high.y),
                   outside(Dot(from, box.up), box.low.z, box.high.z)});
}

std::optional<std::pair<bool, float>> RankCargoContact(Vec3 palm, Vec3 piece, std::optional<Vec3> glove,
                                                       const std::optional<CargoBox>& box) {
    // Where the box is known, the case that the hand touches comes before any that is only within reach of its middle.
    std::optional<float> touched, reached;
    const auto nearer = [](std::optional<float>& best, float rank) { if (!best || rank < *best) best = rank; };
    for (const bool by_glove : {false, true}) {
        if (by_glove && !glove) break;
        const auto hand = by_glove ? *glove : palm;
        const bool near = CargoWithinReach(hand, piece);
        const float centre = Length(piece - hand);
        if (!box) {
            if (near) return std::pair{by_glove, centre};
            continue;
        }
        // The centre only settles between boxes that the hand touches alike.
        const float gap = CargoGap(hand, *box), rank = gap + .01f * centre;
        if (gap <= kGloveTouch) nearer(touched, rank);
        else if (near) nearer(reached, rank);
    }
    if (touched) return std::pair{false, *touched};
    return reached ? std::optional(std::pair{true, *reached}) : std::nullopt;
}

}  // namespace core
