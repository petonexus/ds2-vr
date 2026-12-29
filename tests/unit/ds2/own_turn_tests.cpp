// The side that stays black with the frames of the mod's own (DS2VR_OWN_FRAMES). The game draws a pair every third refresh of 90 Hz, and
// the headset shows it, or a picture made from it, 60 to 90 ms after the time that its head was asked for. By then the head has turned on.
#include "ds2/smooth_projection.h"
#include "ds2/turn_margin.h"
#include "xr/head_lead.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <vector>

#include "look_samples.h"

namespace {

constexpr float kRad = .01745329252f;
constexpr XrTime kRefresh = 11'111'111;
constexpr int kEvery = 3;  // refreshes from one pair to the next
const ds2::EyeLens kLens{{core::FrustumFromAngles(-54 * kRad, 40 * kRad, -55 * kRad, 44 * kRad),
                          core::FrustumFromAngles(-40 * kRad, 54 * kRad, -55 * kRad, 44 * kRad)}, .063f};

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: own turn: %s\n", why);
    std::exit(1);
}

// Degrees that the widest open side of either eye lacks when `sees` looks at a picture drawn with `drew`.
float Open(const ds2::EyeLens& drawn, core::Quat drew, core::Quat sees) {
    const auto turn = core::Multiply(core::Conjugate(drew), sees);
    float widest = 0;
    for (int eye = 0; eye < 2; ++eye) {
        const auto &whole = kLens.fields[eye], &has = drawn.fields[eye];
        const auto lacks = [&](float x, float y) {
            const auto ray = core::Rotate(turn, {x, y, -1});
            const float at = x != 0 ? ray.x / -ray.z : ray.y / -ray.z, least = x != 0 ? has.left : has.down, most = x != 0 ? has.right : has.up;
            return std::max(std::atan(least) - std::atan(at), std::atan(at) - std::atan(most)) / kRad;
        };
        widest = std::max({widest, lacks(whole.left, 0), lacks(whole.right, 0), lacks(0, whole.up), lacks(0, whole.down)});
    }
    return widest;
}

struct Seen {
    float worst = 0, mean = 0, wider = 0;  // degrees open, and how much wider the drawn field is on average
};

// `ahead`: seconds that the camera looks ahead, with the margins that build on it. 0: neither, as it was.
Seen Watch(std::span<const core::Quat> heads, float ahead, int first) {
    struct Pair { core::Quat drew; ds2::EyeLens lens; };
    xr::HeadLead lead;
    ds2::TurnMargin margin;
    std::vector<Pair> pairs;
    Seen out;
    int seen = 0;
    for (std::size_t i = 0; i < heads.size(); ++i) {
        const auto& q = heads[i];
        std::array<XrView, 2> views{{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}};
        for (const int eye : {0, 1}) views[eye].pose = {{q.x, q.y, q.z, q.w}, {eye ? .0315f : -.0315f, 0, 0}};
        const auto now = static_cast<XrTime>(i + 1) * kRefresh;
        lead.Follow(views, now, 1, true);
        const auto drew = ahead > 0 ? xr::ToCore(lead.Eyes(views, ahead)[0]).orientation : q;
        pairs.push_back({drew, margin.For(ahead > 0).Of(kLens, q, q, 0, now, true, first * kRefresh, ahead > 0, 0)});
        const auto &f = pairs.back().lens.fields[0], &whole = kLens.fields[0];
        out.wider += (f.right - f.left) / (whole.right - whole.left) - 1;
        // The newest pair whose first refresh has come, half a second in.
        const int shown = (static_cast<int>(i) - first) / kEvery * kEvery;
        if (i < 45 || shown < 0) continue;
        const float open = std::max(0.f, Open(pairs[shown].lens, pairs[shown].drew, q));
        out.worst = std::max(out.worst, open), out.mean += open, ++seen;
    }
    out.mean /= seen, out.wider /= heads.size();
    return out;
}

std::vector<core::Quat> Steady(float speed) {
    std::vector<core::Quat> out;
    for (int i = 0; i < 180; ++i) out.push_back(ds2::TurnYaw(speed * i / 90));
    return out;
}

}  // namespace

int main() {
    const auto look = QuickGlance();
    for (const int first : {5, 6}) {  // a pair is on for three refreshes: 56 to 78 ms, and 67 to 89
        const float middle = (first + 1) / 90.f;
        const auto was = Watch(look, 0, first), is = Watch(look, middle, first), off = Watch(look, middle - .011f, first);
        std::printf("a quick look, from %d refreshes: %.1f degrees open at worst, %.2f on average; before %.1f and %.2f; the lead 11 ms short %.1f and %.2f\n",
                    first, is.worst, is.mean, was.worst, was.mean, off.worst, off.mean);
        Check(is.mean < was.mean * .4f && is.worst < was.worst * .7f, "a quick look leaves less than half as much black at the edge");
        Check(off.mean < was.mean * .5f, "also when a refresh is missing in the measured age");
        for (const float speed : {35.f, -60.f, 100.f, -180.f}) {
            const auto steady = Watch(Steady(speed), middle, first), before = Watch(Steady(speed), 0, first);
            std::printf("  %.0f degrees/s: %.2f open at worst, before %.2f\n", speed, steady.worst, before.worst);
            Check(steady.worst < .05f, "a steady turn leaves nothing open");
        }
        const auto calm = Watch(Steady(4), middle, first);
        Check(calm.wider < .001f && calm.worst < .5f, "a calm head gets the whole sharpness, no wider field");
    }
    // "set own.margin" is for the mod's own frames alone: OFXR keeps its field whatever it says.
    std::atomic<double> most = 10;
    ds2::TurnMargin::own = &most;
    const auto width = [](const ds2::EyeLens& l) { return l.fields[0].right - l.fields[0].left; };
    const auto widest = [&](bool own, double degrees) {
        most = degrees;
        ds2::TurnMargin margin;
        float out = 0;
        for (std::size_t i = 0; i < look.size(); ++i) out = std::max(out, width(margin.For(own).Of(kLens, look[i], look[i], 0, static_cast<XrTime>(i + 1) * kRefresh, true, 5 * kRefresh, true, 0)) / width(kLens));
        return out;
    };
    std::printf("the field at its widest in a quick look: %.3f as OFXR has it, own frames with 10 degrees %.3f, 6 %.3f, 0 %.3f, none %.3f\n", widest(false, -1), widest(true, 10), widest(true, 6), widest(true, 0), widest(true, -1));
    Check(widest(false, -1) == widest(true, 10) && widest(false, 6) == widest(true, 10), "the switch changes nothing for OFXR, and 10 degrees are what it has");
    Check(widest(true, 6) < widest(true, 10) && widest(true, 0) < widest(true, 6) && widest(true, 0) > 1.1f && widest(true, -1) == 1, "less room in fast turns, and none at all below zero");
    return 0;
}
