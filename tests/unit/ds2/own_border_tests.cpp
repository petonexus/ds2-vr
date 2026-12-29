// How much of the border round the picture is drawn, and whether a quick head ever sees past it (xr/border_need.h).
#include "ds2/smooth_projection.h"
#include "ds2/turn_margin.h"
#include "xr/border_need.h"
#include "xr/head_lead.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <vector>

#include "look_samples.h"

namespace {

constexpr float kRad = .01745329252f;
constexpr XrTime kRefresh = 11'111'111;
constexpr int kEvery = 3, kFirst = 5;  // refreshes from one pair to the next, and until it is seen
constexpr std::uint32_t kWidth = 1792, kHeight = 2016, kAside = kWidth / 4, kAbove = kHeight / 16;
constexpr xr::BorderPart kAll{kAside, kAbove, kAside, kAbove};
const ds2::EyeLens kLens{{core::FrustumFromAngles(-54 * kRad, 40 * kRad, -55 * kRad, 44 * kRad),
                          core::FrustumFromAngles(-40 * kRad, 54 * kRad, -55 * kRad, 44 * kRad)}, .063f};

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: own border: %s\n", why);
    std::exit(1);
}

std::array<XrView, 2> Views(core::Quat q, const ds2::EyeLens& lens) {
    std::array<XrView, 2> out{{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}};
    for (const int eye : {0, 1}) {
        const auto& f = lens.fields[eye];
        out[eye].pose = {{q.x, q.y, q.z, q.w}, {eye ? .0315f : -.0315f, 0, 0}};
        out[eye].fov = {std::atan(f.left), std::atan(f.right), std::atan(f.up), std::atan(f.down)};
    }
    return out;
}

// Pixels of the border in one eye.
double Pixels(const xr::BorderPart& p) { return double(kWidth + p.left + p.right) * (kHeight + p.top + p.bottom) - double(kWidth) * kHeight; }

struct Drawn {
    double share = 0, some = 0;         // of the whole border, on average, and of the refreshes that have any
    std::array<int, 3> black{};         // refreshes with something black to see, though the border had it: at once, one and two later
    std::array<std::uint32_t, 3> most{};  // and how many pixels wide
    int all = 0;
};

Drawn Watch(std::span<const core::Quat> heads) {
    struct Pair { core::Quat drew; ds2::EyeLens lens; };
    xr::HeadLead lead;
    ds2::TurnMargin margin;
    std::vector<Pair> pairs;
    Drawn out;
    for (std::size_t i = 0; i < heads.size(); ++i) {
        const auto& q = heads[i];
        const auto views = Views(q, kLens);
        const auto now = static_cast<XrTime>(i + 1) * kRefresh;
        lead.Follow(views, now, 1, true);
        pairs.push_back({xr::ToCore(lead.Eyes(views, (kFirst + 1) / 90.f)[0]).orientation, margin.For(true).Of(kLens, q, q, 0, now, true, kFirst * kRefresh, true, 0)});
        const int which = (static_cast<int>(i) - kFirst) / kEvery * kEvery;
        if (i < 45 || which < 0) continue;
        const auto shown = Views(pairs[which].drew, pairs[which].lens);
        const auto drawn = xr::NeededBorder(shown, views, lead.Eyes(views, .034f), lead.speed(), kWidth, kHeight, kAside, kAbove);
        ++out.all;
        out.share += (Pixels(drawn[0]) + Pixels(drawn[1])) / (2 * Pixels(kAll)), out.some += drawn[0].any() || drawn[1].any();
        for (std::size_t late = 0; late < 3 && i + late < heads.size(); ++late) {
            std::uint32_t lacks = 0;
            for (std::size_t eye = 0; eye < 2; ++eye) {
                xr::BorderPart seen{};
                xr::Widen(seen, shown[eye], Views(heads[i + late], kLens)[eye], kWidth, kHeight, kAll);
                const auto less = [&](std::uint32_t wants, std::uint32_t has) {
                    if (wants > has) lacks = std::max(lacks, wants - has);
                };
                less(seen.left, drawn[eye].left), less(seen.right, drawn[eye].right), less(seen.top, drawn[eye].top), less(seen.bottom, drawn[eye].bottom);
            }
            out.black[late] += lacks > 0, out.most[late] = std::max(out.most[late], lacks);
        }
    }
    out.share /= out.all, out.some /= out.all;
    return out;
}

Drawn Tell(const char* what, std::span<const core::Quat> heads) {
    const auto d = Watch(heads);
    std::printf("%s: %.1f %% of the border drawn on average, some of it in %.0f %% of %d refreshes. Black beside it: %d at once, %d one refresh later (%u pixels at most), %d two later (%u)\n",
                what, d.share * 100, d.some * 100, d.all, d.black[0], d.black[1], d.most[1], d.black[2], d.most[2]);
    return d;
}

struct Pause { int black = 0, all = 0, redrawn = 0; std::uint32_t most = 0; };

// The game's next pair comes `late` refreshes after its time, from any moment on: the picture before it stays on alone. How often is there
// something black beside it that the border could have covered? `once`: the image is never drawn a second time.
Pause Late(std::span<const core::Quat> heads, int late, bool once) {
    Pause out;
    for (std::size_t from = 45; from + kEvery + late < heads.size(); ++from) {
        xr::HeadLead lead;
        ds2::TurnMargin margin;
        xr::ShownBorder border;
        std::array<XrView, 2> shown{};
        std::array<xr::BorderPart, 2> drawn{};
        for (std::size_t i = from - 40; i < from + 1 + late; ++i) {
            const auto views = Views(heads[i], kLens);
            const auto now = static_cast<XrTime>(i + 1) * kRefresh;
            lead.Follow(views, now, 1, true);
            const auto lens = margin.For(true).Of(kLens, heads[i], heads[i], 0, now, true, kFirst * kRefresh, true, 0);
            if (i + kFirst == from) shown = Views(xr::ToCore(lead.Eyes(views, (kFirst + 1) / 90.f)[0]).orientation, lens);
            if (i < from) continue;
            const auto need = xr::NeededBorder(shown, views, lead.Eyes(views, .034f), lead.speed(), kWidth, kHeight, kAside, kAbove);
            if (i == from || (border.runs_out() && !once)) drawn = border.Draw(need, kAll), out.redrawn += i > from;
            else border.Stay(need);
            std::uint32_t lacks = 0;
            for (std::size_t eye = 0; eye < 2; ++eye) {
                xr::BorderPart seen{};
                xr::Widen(seen, shown[eye], views[eye], kWidth, kHeight, kAll);
                const auto& has = drawn[eye];
                for (const auto [wants, got] : {std::pair{seen.left, has.left}, {seen.right, has.right}, {seen.top, has.top}, {seen.bottom, has.bottom}})
                    if (wants > got) lacks = std::max(lacks, wants - got);
            }
            ++out.all, out.black += lacks > 0, out.most = std::max(out.most, lacks);
        }
    }
    return out;
}

std::vector<core::Quat> Steady(float speed) {
    std::vector<core::Quat> out;
    for (int i = 0; i < 180; ++i) out.push_back(ds2::TurnYaw(speed * i / 90));
    return out;
}

}  // namespace

int main() {
    const auto still = Tell("a still head", Steady(0));
    Check(still.some == 0, "a head that is still costs nothing");
    std::vector<core::Quat> there;
    const auto look = QuickGlance();
    const auto quick = Tell("a quick look", look);
    Check(!quick.black[0], "what a quick head sees past the picture is drawn");
    // When an image stays on for a refresh more, just as a turn begins: 1 of 135, and 29 of 1792 pixels wide.
    Check(quick.black[1] * 100 <= quick.all && quick.most[1] <= 40, "and nearly always when the next image is late");
    Check(quick.share < .25, "and no more than a quarter of the border for it");
    for (int i = 0; i < 180; ++i) there.push_back(ds2::TurnYaw(i < 90 ? 1.333f * i : 1.333f * (180 - i)));
    const auto back = Tell("120 degrees/s and back at once", there);
    Check(!back.black[0], "a turn back is covered at once");
    for (const float speed : {4.f, 60.f, 180.f}) {
        char what[40];
        std::snprintf(what, sizeof what, "%.0f degrees/s", speed);
        const auto steady = Tell(what, Steady(speed));
        Check(!steady.black[0] && !steady.black[1] && !steady.black[2], "a steady turn has nothing black beside it");
    }
    // The game late by six refreshes: in a quick look, in steady turns, and with a head that begins to turn while it waits.
    std::vector<core::Quat> begins;
    for (int i = 0; i < 90; ++i) begins.push_back(ds2::TurnYaw(i < 52 ? 0 : std::min((i - 52) * (i - 52) * .0617f, 1.333f * (i - 52))));  // 1000 degrees/s2
    int lacked = 0;
    for (const auto& [what, heads] : {std::pair{"a quick look", look}, {"60 degrees/s", Steady(60)}, {"120 degrees/s", Steady(120)}, {"a turn that begins", begins}}) {
        const auto before = Late(heads, 6, true), late = Late(heads, 6, false);
        std::printf("a pair six refreshes late, %s: black in %d of %d refreshes, %u pixels at most, the image drawn again %d times. Drawn once: %d, %u pixels\n",
                    what, late.black, late.all, late.most, late.redrawn, before.black, before.most);
        lacked += before.black;
        Check(late.black * 100 <= late.all * 3 && late.most <= 8, "it is drawn again before the head comes to the end of its border");
    }
    Check(lacked > 200, "an image that is drawn once is too narrow for that");
    std::vector<core::Quat> rests(180);
    Check(Late(rests, 6, false).redrawn == 0, "and never for a head that is still");
    const auto ahead = Views({}, kLens), behind = Views(ds2::TurnYaw(170), kLens);
    std::array<XrPosef, 2> poses{behind[0].pose, behind[1].pose};
    Check(xr::NeededBorder(ahead, behind, poses, 0, kWidth, kHeight, kAside, kAbove)[0] == kAll, "a head that looks away altogether gets all of it");
    Check(!xr::NeededBorder(ahead, behind, poses, 0, kWidth, kHeight, 0, 0)[0].any(), "no border, no parts of one");
    return 0;
}
