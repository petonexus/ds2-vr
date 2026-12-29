// The hand that a picture shows against the hand that he sees it with, a tenth of a second after the game was told of it.
#include "core/hand_lead.h"

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_reach.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <iterator>
#include <vector>

namespace {

int failures = 0;
void Check(bool ok, const char* why) {
    if (!ok) ++failures, std::fprintf(stderr, "hand lead: %s\n", why);
}

constexpr double kPulse = 1 / 90., kStart = 5;
constexpr float kAge = .103f;  // as in his session of the evening of 23 December

using Course = std::function<core::Vec3(float)>;  // where the hand is at this second

struct Seen { float mean = 0, widest = 0, farthest = 0; };  // the gap to the hand itself, and how far along x the picture went

Seen Look(const Course& hand, float to, bool leads, float from = 0) {
    core::HandLead lead;
    Seen out;
    int count = 0;
    for (int i = 0; i * kPulse < to; ++i) {
        const auto now = static_cast<float>(i * kPulse);
        lead.Follow(kStart + i * kPulse, 1, hand(now), leads ? kAge : 0, true);
        const auto drawn = hand(now) + lead.ahead();
        out.farthest = std::max(out.farthest, drawn.x);
        if (now < from) continue;
        const float off = core::Length(drawn - hand(now + kAge));
        out.mean += off, out.widest = std::max(out.widest, off), ++count;
    }
    out.mean /= static_cast<float>(std::max(count, 1));
    return out;
}

core::HandLead Moving(float speed, int refreshes, float age = kAge, bool free = true) {
    core::HandLead lead;
    for (int i = 0; i < refreshes; ++i) lead.Follow(kStart + i * kPulse, 1, core::Vec3{speed * static_cast<float>(i * kPulse), 1, 0}, age, free);
    return lead;
}

void AReachIsSoonerAndStopsWhereTheHandStops() {
    for (const float time : {.3f, .58f}) {  // eased in and out, as an arm goes: a quick reach, and one of his usual ones
        constexpr float kWay = .3f;
        const Course hand = [&](float t) { return core::Vec3{kWay * (1 - std::cos(3.14159f * std::clamp(t / time, 0.f, 1.f))) / 2, 1, 0}; };
        const auto today = Look(hand, 1, false), sooner = Look(hand, 1, true);
        std::printf("a reach of %.2f s: %.1f mm behind, with the lead %.1f, past its place %.2f\n", time, today.mean * 1e3f, sooner.mean * 1e3f, (sooner.farthest - kWay) * 1e3f);
        Check(sooner.mean < today.mean * .9f, "a reach is seen sooner");
        Check(sooner.farthest <= kWay + .001f, "and does not go past the place where the hand stops");
    }
}

#ifdef DS2VR_WITH_REPLAYS
void HisOwnReach() {
    const auto count = static_cast<int>(std::size(recorded::kReach));
    const Course hand = [&](float t) {
        const auto& at = recorded::kReach[std::min(static_cast<int>(std::lround(t * 90)), count - 1)];
        return core::Vec3{at.x * -1e-4f, at.y * 1e-4f, at.z * 1e-4f};
    };
    const float end = static_cast<float>(count * kPulse);
    const auto today = Look(hand, end, false), sooner = Look(hand, end, true);
    std::printf("his reach: %.1f mm behind and %.1f at most, with the lead %.1f and %.1f\n", today.mean * 1e3f, today.widest * 1e3f, sooner.mean * 1e3f, sooner.widest * 1e3f);
    Check(sooner.mean < today.mean * .9f && sooner.widest < today.widest, "his own reach is seen sooner");
    Check(sooner.farthest <= today.farthest + .001f, "and goes no farther than his hand did");
}
#endif

void ItIsSmallAndComesSlowly() {
    Check(core::Length(Moving(.15f, 40).ahead()) < .001f, "a hand that moves calmly is left alone");
    Check(std::abs(core::Length(Moving(3, 60).ahead()) - .03f) < 1e-4f, "a fast one goes 3 cm ahead at most");
    core::HandLead lead;
    core::Vec3 before;
    float grew = 0, fell = 0;
    for (int i = 0; i < 80; ++i) {
        lead.Follow(kStart + i * kPulse, 1, core::Vec3{2 * static_cast<float>(i * kPulse), 1, 0}, kAge, i < 40);
        grew = std::max(grew, core::Length(lead.ahead()) - core::Length(before));
        fell = std::max(fell, core::Length(before) - core::Length(lead.ahead()));
        before = lead.ahead();
    }
    Check(grew > 0 && grew < .0023f && fell < .0101f, "it never jumps, neither when it comes nor when it goes");
    Check(core::Length(lead.ahead()) == 0, "a hand that begins to aim or to hold is back at its own place");
}

// Tracking puts a hand that moves evenly 1 mm to either side of its way. What is drawn may not go to and fro with that.
void ItDoesNotTremble() {
    for (const float speed : {.5f, .8f, 1.2f}) {
        core::HandLead lead;
        float least = 1, most = 0;
        for (int i = 0; i < 180; ++i) {
            const float off = .001f * static_cast<float>((i * 7919) % 13 - 6) / 6;
            lead.Follow(kStart + i * kPulse, 1, core::Vec3{speed * static_cast<float>(i * kPulse) + off, 1, 0}, kAge, true);
            if (i < 45) continue;
            least = std::min(least, core::Length(lead.ahead())), most = std::max(most, core::Length(lead.ahead()));
        }
        std::printf("an even way at %.1f m/s: %.1f to %.1f mm ahead\n", speed, least * 1e3f, most * 1e3f);
        Check(least > .005f && most - least < .004f, "a hand that moves evenly is as far ahead all the way");
    }
}

void NothingIsMadeUp() {
    Check(core::Length(Moving(1, 20, 0).ahead()) == 0, "where nobody measures the age, the hand stays");
    Check(core::Length(Moving(1, 20, kAge, false).ahead()) == 0, "so does one that aims or holds");
    Check(core::Length(Moving(1, 4).ahead()) == 0, "a hand just found has no speed yet");
    const auto then = [](double seconds, std::uint64_t epoch, std::optional<core::Vec3> hand) {
        auto lead = Moving(1, 20);
        Check(core::Length(lead.ahead()) > .02f, "it was ahead");
        lead.Follow(seconds, epoch, hand, kAge, true);
        return core::Length(lead.ahead());
    };
    constexpr double kNext = kStart + 20 * kPulse;
    Check(then(kNext, 1, {}) == 0, "a lost hand does not fly on");
    Check(then(kNext, 2, core::Vec3{.4f, 1, 0}) == 0, "a room with a new middle is no movement");
    Check(then(kStart + 1, 1, core::Vec3{.4f, 1, 0}) == 0, "nor is a pause of the game");
    Check(then(kNext, 1, core::Vec3{.6f, 1, 0}) == 0, "nor a hand that tracking finds elsewhere");
}

}  // namespace

int main() {
    AReachIsSoonerAndStopsWhereTheHandStops();
#ifdef DS2VR_WITH_REPLAYS
    HisOwnReach();
#endif
    ItIsSmallAndComesSlowly();
    ItDoesNotTremble();
    NothingIsMadeUp();
    return failures != 0;
}
