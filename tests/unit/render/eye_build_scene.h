// The same eyes, scene geometry and input textures for reconstruction and projected light.
#pragma once

#include "render/eye_build.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "region_bench.h"
#include "render/eye_stops.h"

namespace {

using bench::Check;
using bench::Must;
using bench::Pixel;
constexpr UINT kWide = 256, kHigh = 192, kDrawnWide = 208, kDrawnHigh = 156;  // of an eye, as shown and as drawn
constexpr float kNear = .1f, kWall = 5, kClose = 1;                            // metres
constexpr float kUp = static_cast<float>(kHigh) / kWide;
constexpr std::array<float, 4> kSpans{-1, 1, -kUp, kUp};
constexpr double kStep = 1. / 30;  // seconds between frames
constexpr Pixel kRed = bench::Bytes(230, 20, 20, 255), kGreen = bench::Bytes(20, 230, 20, 255);
constexpr float kArm = .25f;  // metres
constexpr float kLedge = 1.6f, kFigure = 4, kBoard = 2;
constexpr double kSkyAway = 1e30;  // metres: its depth is nothing
double g_display = 0, g_lean = 0;
bool g_panel = false;
bool g_leanPanel = false;
double Bend(UINT y) { return .32 * std::min(0., static_cast<double>(y) - 48.); }
constexpr double kPanel = 1.8, kLight = .45; // inverse depth .56 at the panel, as in the bench trace
double PanelAt(int frame) { return 5. * (frame - 7); }  // pixels, in either eye
enum class Scene { Square, Sleeve, Sleeves, Parting, Ride, Passenger, Slab, Ledge, Cuff, Strand, Figure, Skyline, Sky, Slot, Arm } g_scene = Scene::Square;
bool g_carried = true, g_covered = false;
double g_drift = 0;
constexpr int kParts = 6;     // the frame in which the two sleeves part, and the slot opens

// The head goes a centimetre to the right in each frame, five along the ledge and the board, and on a ride as far as the board does.
bool g_twigs = false;
constexpr double kTree = 8;
double Gust(int frame) { return std::max(0, frame - 7) * 6. * kTree / 128; }
double Twig(int frame, double x, double y) {
    if (frame >= 10) return 100;
    double edge = 100;
    for (int i = 0; i < 4; ++i)
        edge = std::min(edge, std::abs((x - Gust(frame) + .28 * y) * 128 / kTree + 54 - 36 * i) - (.75 + .5 * i));
    return edge;
}
enum class Weave45 { Off, Flush, Rim, Reveal, Cover };
Weave45 g_weave45 = Weave45::Off;
bool g_markBelt = false, g_oldBelt = false;
constexpr double kCloth45 = .15;
double EyeAt(int frame, int side) {
    if (g_weave45 != Weave45::Off) return side ? .032 : -.032;
    if (g_display) return g_lean * (frame - 7) + (side ? .032 : -.032);
    if (g_twigs) return side ? .140625 : -.140625; // 4.5 pixels of disparity, as in a larger picture
    if (g_scene == Scene::Passenger) return .03 * frame + .04 * std::max(0, frame - 5) + (side ? .032 : -.032);
    // Move one eye separation per frame. The right eye's previous picture then shows the same edge as the left one now.
    if (g_scene == Scene::Skyline) return .2 * (frame - 4) + (side ? .1 : -.1);
    if (g_leanPanel) return .005 * (frame - 7) + (side ? .032 : -.032);
    // At the fifth pair the board is four centimetres further along than a uniform ride.
    if (g_scene == Scene::Ride && frame == 5) return .2 * frame + .04 + (side ? .032 : -.032);
    return (g_scene == Scene::Ride ? .2 : g_scene == Scene::Ledge || g_scene == Scene::Slot ? .05 : g_scene == Scene::Strand ? .001 : .01) * frame + (g_scene == Scene::Figure || g_scene == Scene::Slot ? .5 : .032) * (side ? 1 : -1);
}
double SleeveTop(int frame) { return -.1 + .0125 * frame; }                         // it goes up, and with the head
bool Rising() { return g_scene == Scene::Sleeve || g_scene == Scene::Sleeves; }
double g_reach = 0;                                                                 // how far the cuff goes ahead of the head in a frame
double ArmAt(int frame) {
    if (g_drift) return EyeAt(frame, 0) + (frame - 6) * g_drift;
    if (g_scene == Scene::Passenger && !g_carried) return EyeAt(5, 0);
    return EyeAt(frame, 0) + (g_scene == Scene::Cuff ? g_reach * frame : 0);
}
double SquareAt(int frame) { return -.1 + .03 * frame; }                           // its middle, which goes three

// His right arm upright before the head: forearm and hand, in bands of 2 cm across. It rests until frame 3, then the forearm turns, the hand turns more,
// and all of it goes up.
double g_aside = 0;  // how far to the left of the strip that only the right eye sees
core::LimbPose ArmPose(int frame) {
    const int since = std::max(frame - 3, 0);
    const auto turned = [&](double degrees) { const auto half = static_cast<float>(degrees * since * .0087266); return core::Quat{0, 0, std::sin(half), std::cos(half)}; };
    const core::Quat fore = turned(4), hand = turned(9);
    const core::Vec3 elbow{static_cast<float>(EyeAt(frame, 0) + .032 + .25 - g_aside), -.2f + .01f * since, -kArm}, wrist = elbow + core::Rotate(fore, {0, .23f, 0}),
        knuckles = wrist + core::Rotate(hand, {0, .09f, 0});
    const auto at = [](core::Vec3 v) { return core::WorldPlace{v.x, v.y, v.z}; };
    return {{at(elbow - core::Vec3{0, .25f, 0}), at(elbow), at(wrist), at(knuckles)}, {core::Quat{}, fore, hand}};
}
core::Vec3 Carried(core::Vec3 place, int from, int to) { return core::WithLimb(*core::Between(ArmPose(from), ArmPose(to), {}), place); }

struct Point {
    bool square, arm;
    double x, y, away;  // in the world
    bool light = false;  // on the way there, without a depth of its own
    bool band = false;
};
constexpr int kFlash = 10;  // the frame from which there is a second strand
#include "eye_build_turn.inl"
Point Seen(int frame, int side, double u, double v) {
    if (g_turnSign) return TurnSurface(TurnEye(frame, side), u, v);
    if (g_display) return {false, false, EyeAt(frame, side) + u * g_display, v * g_display, g_display};
    if (g_weave45 != Weave45::Off) {
        // The left eye sees the belt to column 43. Its entire visible strip is outside the right eye.
        // The controls open and close the same edge in the shared part of both fields.
        const double edge = g_weave45 == Weave45::Reveal ? (frame < 5 ? 96. : 160.) :
                            g_weave45 == Weave45::Cover ? (frame < 5 ? 160. : 96.) : 44.;
        const double z = g_weave45 == Weave45::Flush ? kCloth45 : .11;
        const bool blue = EyeAt(frame, side) + u * z >= -.032 + (edge / 128 - 1) * z;
        const double depth = blue ? z : kCloth45;
        return {false, false, EyeAt(frame, side) + u * depth, v * depth, depth, blue};
    }
    if (g_twigs) {
        const double x = EyeAt(frame, side) + u * kTree, y = v * kTree;
        if (Twig(frame, x, y) < 0) return {false, false, x, y, kTree};
        return {false, false, EyeAt(frame, side) + u * kSkyAway, v * kSkyAway, kSkyAway};
    }
    if (g_scene == Scene::Ledge && EyeAt(frame, side) + u * kLedge > .5 && v < 0) return {false, false, EyeAt(frame, side) + u * kLedge, v * kLedge, kLedge};
    if (g_scene == Scene::Figure || g_scene == Scene::Skyline) {  // eye separation scaled to see past the figure by six pixels in this small picture
        const double x = EyeAt(frame, side) + u * kFigure, y = v * kFigure;
        if (std::abs(x - .1) < .5 && y < .6) return {false, false, x, y, kFigure};
        if (g_scene == Scene::Skyline) return {false, false, EyeAt(frame, side) + u * kSkyAway, v * kSkyAway, kSkyAway};
        return {false, false, EyeAt(frame, side) + u * kWall, v * kWall, kWall};
    }
    if (g_scene == Scene::Slot) {  // eyes a metre apart again: of the wall behind the slot each of them sees another part, and above the board both see it
        const double x = EyeAt(frame, side) + u * kBoard, y = v * kBoard, aside = std::abs(x - .05 * kParts);
        if (aside < 1 && y < .5 && !(frame >= kParts && aside < .2 && y > -.2)) return {false, false, x, y, kBoard};
        return {false, false, EyeAt(frame, side) + u * kWall, v * kWall, kWall};
    }
    if (g_scene == Scene::Sky && v > 0) return {false, false, EyeAt(frame, side) + u * kSkyAway, v * kSkyAway, kSkyAway};
    if (g_scene == Scene::Strand) {
        if (g_panel) return {false, false, EyeAt(frame, side) + u * kPanel, v * kPanel, kPanel};
        const double x = EyeAt(frame, side) + u * kClose;
        return {false, false, EyeAt(frame, side) + u * kWall, v * kWall, kWall, std::abs(x) < .012 || (frame >= kFlash && std::abs(x - .5) < .012)};
    }
    if (g_scene == Scene::Arm) {
        const double x = EyeAt(frame, side) + u * kArm, y = v * kArm;
        const auto rest = Carried({static_cast<float>(x), static_cast<float>(y), -kArm}, frame, 0);
        if (std::abs(rest.x - (EyeAt(0, 0) + .032 + .25 - g_aside)) < .025 && rest.y < .12) return {false, true, x, y, kArm, false, std::fmod(rest.y + 1, .04) < .02};
        return {false, false, EyeAt(frame, side) + u * kWall, v * kWall, kWall};
    }
    if (g_scene == Scene::Cuff) {
        // Its front, whose right edge lies askew, and the side that goes back from that edge almost along the left eye's look.
        const double eye = EyeAt(frame, side) - ArmAt(frame) - .032, x = eye + u * kArm - .3 * v * kArm;
        const double away = x > -.1 && x < 0 ? kArm : (-eye - .09 * kArm) / (u - .3 * v - .09);
        if (away >= kArm && away < kArm + .1 && v * away < .05) return {false, true, EyeAt(frame, side) + u * away, v * away, away};
        return {false, false, EyeAt(frame, side) + u * kWall, v * kWall, kWall};
    }
    if (g_scene != Scene::Square && g_scene != Scene::Slab) {
        const double x = EyeAt(frame, side) + u * kArm, y = v * kArm, middle = EyeAt(frame, 0) + .032;
        // Far enough to the right that only the right eye sees it.
        if (g_scene == Scene::Passenger) {
            if (g_covered) {
                // A strap at 11 cm covers the sleeve at 25 cm in the left eye only.
                // Its disparity shifts it by .326 in the right eye, clear of the sleeve.
                const double slot = EyeAt(frame, side) + .11 * u;
                if (std::abs(slot - EyeAt(frame, 0) - .11 * .064 / kArm) < .11 * .14)
                    return {false, true, slot, v * .11, .11};
                const double seam = x - ArmAt(frame) - .064;
                if (std::abs(seam) < .025 && std::abs(y) < .1)
                    return {false, true, x, y, kArm, false, (seam < 0) == (v < 0)};
                return {false, false, EyeAt(frame, side) + u * kWall, v * kWall, kWall};
            }
            if (g_drift) {
                constexpr double z = .15;
                const double at = EyeAt(frame, side) + u * z;
                const double d = at - ArmAt(frame) - .064 - .82 * z;
                if (std::abs(d) < .024 && std::abs(v) < .44) return {false, true, at, v * z, z, false, (d < 0) == (v < 0)};
                return {false, false, EyeAt(frame, side) + u * kWall, v * kWall, kWall};
            }
            if (std::abs(x - ArmAt(frame) - .064 - .85 * kArm) < .02 && std::abs(y) < .1)
                return {false, true, x, y, kArm, false, y > 0};
            return {false, false, EyeAt(frame, side) + u * kWall, v * kWall, kWall};
        }
        const bool sleeve = std::abs(x - EyeAt(frame, 1) - .85 * kArm) < .02 && y < SleeveTop(frame);
        // At the same pixel in the other eye a second sleeve is visible. It has its own colour.
        if (g_scene == Scene::Sleeves && std::abs(x - EyeAt(frame, 0) - .85 * kArm) < .02 && y < SleeveTop(frame)) return {false, true, x, y, kArm, false, true};
        const bool two = std::abs(x - middle) < .11 && (frame < kParts || std::abs(x - middle) > .02);
        const bool knee = std::abs(x - middle) < .11 && y < 0;
        if (Rising() ? sleeve : g_scene == Scene::Ride ? knee : two) return {false, true, x, y, kArm};
        return {false, false, EyeAt(frame, side) + u * kWall, v * kWall, kWall};
    }
    const double x = EyeAt(frame, side) + u * kClose, y = v * kClose;
    const double along = (x - SquareAt(frame)) * .94 + y * .342, aside = y * .94 - (x - SquareAt(frame)) * .342;  // tilted by 20 degrees
    if (g_scene == Scene::Slab ? std::abs(along) < .4 && std::abs(aside) < .1 : std::abs(x - SquareAt(frame)) < .15 && std::abs(y) < .15) return {true, false, x, y, kClose};
    return {false, false, EyeAt(frame, side) + u * kWall, v * kWall, kWall};
}
Pixel Color(const Point& at) {
    if (g_weave45 != Weave45::Off) {
        if (at.light) return bench::Bytes(100, 170, 222, 255);
        const double x = ((at.x + .032) / kCloth45 + 1) * 128;
        const auto r = static_cast<unsigned>(std::lround(65. + 34. * std::sin(1.2 * x + 40. * at.y)));
        return bench::Bytes(r, 38, 24, 255);
    }
    if (at.light) return kGreen;
    if (at.away == kLedge || at.away == kFigure || at.away == kBoard) return kRed;
    if (at.away == kSkyAway) return bench::Bytes(40, 120, 200, 255);
    if (at.square || at.arm) return at.arm && !at.band ? kGreen : kRed;
    if (g_scene == Scene::Parting) return bench::Bytes(40, 120, 120, 255);  // what nobody saw is painted as what is beside it
    const auto wave = [](double x) { return static_cast<unsigned>(120 + 60 * std::sin(1.5 * x)); };
    return bench::Bytes(40, wave(at.x), wave(at.y + 1), 255);
}
double Across(double x, UINT width) { return -1 + 2 * (x + .5) / width; }
double Down(UINT y, UINT height) { return kUp * (1 - 2 * (y + .5) / height); }
bool g_pulse = false;
double FromStroke(int frame, int side, UINT x) { return std::abs(EyeAt(frame, side) / kClose + Across(x, kWide)) * (.5 * kWide); }
// A pixel of a picture that the game drew. The outline of the figure is as soft as DLSS leaves one.
#include "eye_build_ink.inl"
Pixel Shown(int frame, int side, UINT x, UINT y) {
    if (g_turnSign) return TurnInk(frame, side, Across(x, kWide * TurnColumns()), Down(y, kHigh), y);
    if (g_display) return LetterInk(frame, side, x, y);
    if (g_markBelt && !side && (frame == 4 || (g_oldBelt && frame == 2)) && x >= 39 && x <= 40)
        return bench::Bytes(250, 38, 24, 255);
    if (g_twigs) {
        const double edge = Twig(frame, EyeAt(frame, side) + Across(x, kWide) * kTree, Down(y, kHigh) * kTree);
        const auto cover = static_cast<unsigned>(std::lround(200 * std::clamp(.5 - edge, 0., 1.)));
        // In the red channel a cloud band is fixed to the sky. The blue channel still measures the branch alone.
        const auto cloud = static_cast<unsigned>(std::lround((45 + 42 * std::cos(.37 * x + .04 * y)) * (1 - cover / 200.)));
        return bench::Bytes(230 - cover - cloud, 235 - 3 * cover / 4, 240 - cover, 255);
    }
    if (g_pulse) {  // A cyan stroke in the air, composited over a dark wall. Only the wall has depth and motion.
        const auto grey = static_cast<unsigned>(24 + 8 * std::sin(5 * (EyeAt(frame, side) + Across(x, kWide) * kWall)));
        const unsigned glow = frame >= kFlash ? 0u : frame >= 6 ? 175u : 125u;
        if (x >= 64 && x < 96) return bench::Bytes(grey, grey + 4 * glow / 5, grey + glow, 255);  // both eyes see the wall brighten
        if (x >= 160) {  // A different light changes from cyan to amber at the very same time.
            const auto colour = static_cast<unsigned>(glow * std::clamp(2. - FromStroke(frame, side, x - 56), 0., 1.));
            return frame >= 6 ? bench::Bytes(grey + colour, grey + colour / 2, grey, 255) : bench::Bytes(grey, grey + 4 * colour / 5, grey + colour, 255);
        }
        const auto light = static_cast<unsigned>(glow * std::clamp(2. - FromStroke(frame, side, x), 0., 1.));
        return bench::Bytes(grey, grey + 4 * light / 5, grey + light, 255);
    }
    if (g_panel) {
        // Both bands have the panel's depth and motion. Above, a light hangs still in front of it. Below, the same
        // colour is on the panel itself, with a new lamp at frame 8. The old picture must never hold that one back.
        const bool on = y >= kHigh / 2;
        const double pos = (EyeAt(frame, side) / (on ? kPanel : kLight) + Across(x, kWide)) * (.5 * kWide);
        const double edge = std::abs(pos - (on ? PanelAt(frame) : g_leanPanel ? Bend(y) : 0));
        const double power = frame >= kFlash ? 0. : frame % 4 < 2 ? 165. : 199.;
        const auto glow = static_cast<unsigned>(std::lround(power * std::clamp(2.75 - edge, 0., 1.)));
        if (g_leanPanel && on && frame == 8 && std::abs(pos - 36) < .5) return bench::Bytes(214, 239, 239, 255);
        if (!g_leanPanel && on && frame == 8 && std::abs(pos - 36) < 3) return bench::Bytes(240, 172, 48, 255);
        return bench::Bytes(40 + glow * 7 / 8, 40 + glow, 40 + glow, 255);
    }
    if (g_scene != Scene::Figure && g_scene != Scene::Skyline) return Color(Seen(frame, side, Across(x, kWide), Down(y, kHigh)));
    std::array<unsigned, 3> sum{};
    for (int i = -2; i <= 2; ++i) {
        const auto one = Color(Seen(frame, side, Across(x + .5 * i, kWide), Down(y, kHigh)));
        for (unsigned c = 0; c < 3; ++c) sum[c] += bench::Channel(one, c);
    }
    return bench::Bytes(sum[0] / 5, sum[1] / 5, sum[2] / 5, 255);
}
// Where this point was in the picture of `frame`, in parts of it.
double PlaceBefore(const Point& at, int now, int frame, int side) {
    if (g_covered && at.away == .11) return ((at.x - EyeAt(now, side)) / at.away + 1) / 2;
    if (g_twigs && at.away == kTree) return ((at.x - Gust(now) + Gust(frame) - EyeAt(frame, side)) / kTree + 1) / 2;
    if (g_scene == Scene::Arm && at.arm) return ((Carried({static_cast<float>(at.x), static_cast<float>(at.y), -kArm}, now, frame).x - EyeAt(frame, side)) / at.away + 1) / 2;
    if (g_display) return ((at.x - EyeAt(frame, side)) / g_display + 1) / 2 - (PanelAt(now) - PanelAt(frame)) / kWide;
    if (g_panel) return ((at.x - EyeAt(frame, side)) / kPanel + 1) / 2 - (PanelAt(now) - PanelAt(frame)) / kWide;
    const double x = at.x - (at.square ? SquareAt(now) - SquareAt(frame) : at.arm ? ArmAt(now) - ArmAt(frame) : 0);
    return ((x - EyeAt(frame, side)) / at.away + 1) / 2;
}

render::BuildEye Eye(int frame, int side) {
    if (g_turnSign) return TurnEye(frame, side);
    return {kSpans, kSpans, {1, 0, 0}, {0, 1, 0}, {0, 0, -1}, {EyeAt(frame, side), 0, 0}, kNear};
}

struct Drawn {
    bench::ComPtr<ID3D12Resource> picture;
    render::PairMotion motion;
    render::BuildFrame frame;
};

// `left` and `right`: which eyes the game drew. A single one stands in the left half, and its motion leads to the frame `back` before. One that is
// drawn `wide` has a picture of its own for its depth and its motion.
Drawn Draw(bench::Gpu& gpu, int frame, bool left, bool right, int back, UINT wide = kDrawnWide) {
    const UINT scale = TurnColumns(), pixels = kWide * scale;
    const UINT row = wide == kDrawnWide ? kDrawnWide * 2 * scale : wide * scale;
    wide *= scale;
    std::vector<Pixel> picture(pixels * 2 * kHigh), depth(row * kDrawnHigh), motion(depth.size());
    Drawn out;
    out.frame.eyes = {Eye(frame, 0), Eye(frame, 1)};
    out.frame.drawn = {left, right};
    out.frame.serial = static_cast<std::uint32_t>(10 + frame);
    out.frame.seconds = frame * kStep;
    for (int side = 0; side < 2; ++side) {
        if (!out.frame.drawn[side]) continue;
        const UINT tile = left && right ? static_cast<UINT>(side) : 0;
        if (back) out.frame.leads[side] = {Eye(frame - back, side), back * kStep};
        for (UINT y = 0; y < kHigh; ++y)
            for (UINT x = 0; x < pixels; ++x) picture[(y * 2 + tile) * pixels + x] = Shown(frame, side, x, y);
        for (UINT y = 0; y < kDrawnHigh; ++y) {
            for (UINT x = 0; x < wide; ++x) {
                const auto at = Seen(frame, side, Across(x, wide), Down(y, kDrawnHigh));
                const auto i = y * row + tile * kDrawnWide * scale + x;
                const auto over = at.away == kSkyAway ? 0.f : static_cast<float>(kNear / at.away);
                std::memcpy(&depth[i], &over, 4);
                double way = back ? PlaceBefore(at, frame, frame - back, side) - (x + .5) / wide : 0;
                const double risen = !back || !at.arm ? 0 : Rising() ? SleeveTop(frame) - SleeveTop(frame - back)
                    : g_scene == Scene::Arm ? at.y - Carried({static_cast<float>(at.x), static_cast<float>(at.y), -kArm}, frame, frame - back).y : 0;
                double up = risen / kArm / (2 * kUp);
                if (g_turnSign && back) {
                    const auto previous = TurnBefore(at, frame, frame - back, side);
                    way = previous[0] - (x + .5) / wide;
                    up = previous[1] - (y + .5) / kDrawnHigh;
                }
                motion[i] = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(way) / (tile ? -1.f : -.5f)) |
                            static_cast<Pixel>(DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(up) / .5f)) << 16;
            }
        }
    }
    constexpr auto shared = D3D12_RESOURCE_STATE_COMMON;
    out.picture = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, pixels * 2, picture, D3D12_RESOURCE_STATE_COPY_SOURCE);
    out.motion = {gpu.Picture(DXGI_FORMAT_R32_FLOAT, row, depth, shared), gpu.Picture(DXGI_FORMAT_R16G16_FLOAT, row, motion, shared),
                  wide, kDrawnHigh};
    return out;
}

// What a larger DLSS saw of an eye, in stops: waves on the wall, and the square darker than its picture. A part of each eye, as `place` has it.
constexpr UINT kFineWide = 384, kFineHigh = 288;
struct Parts {
    const char* name;
    std::array<std::array<float, 4>, 2> place;  // left, top, width, height
    // The tangents of the middle of a pixel.
    std::array<double, 2> At(int side, UINT x, UINT y) const {
        const auto& at = place[side];
        return {-1 + 2 * (at[0] + (x + .5) / kFineWide * at[2]), kUp * (1 - 2 * (at[1] + (y + .5) / kFineHigh * at[3]))};
    }
    bool Holds(int side, double u, double margin) const {
        const double x = (u + 1) / 2;
        return (place[side][0] <= 0 || x > place[side][0] + margin) && (place[side][0] + place[side][2] >= 1 || x < place[side][0] + place[side][2] - margin);
    }
};
float Fine(const Point& at) {
    if (g_scene == Scene::Strand) return .3f * static_cast<float>(std::sin(70 * at.x));
    return at.square ? -.6f : .4f + .3f * static_cast<float>(std::sin(5 * at.x));
}

D3D12_PLACED_SUBRESOURCE_FOOTPRINT Layout(bench::Gpu& gpu, ID3D12Resource* texture, UINT64& total) {
    const auto desc = texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    gpu.device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &total);
    return layout;
}
bench::ComPtr<ID3D12Resource> Room(bench::Gpu& gpu) {
    std::vector<bench::ComPtr<ID3D12Resource>> replaced;
    bench::ComPtr<ID3D12Resource> made;
    Must(render::StopsOf(gpu.device.Get(), kFineWide, kFineHigh, made, replaced), "room for the detail of an eye");
    return made;
}
bench::ComPtr<ID3D12Resource> FineOf(bench::Gpu& gpu, const Parts& parts, int frame, int side) {
    const auto made = Room(gpu);
    UINT64 total = 0;
    const auto layout = Layout(gpu, made.Get(), total);
    const auto upload = gpu.Buffer(D3D12_HEAP_TYPE_UPLOAD, total, D3D12_RESOURCE_STATE_GENERIC_READ);
    std::int8_t* bytes = nullptr;
    Must(SUCCEEDED(upload->Map(0, nullptr, reinterpret_cast<void**>(&bytes))), "the detail is written");
    for (UINT y = 0; y < kFineHigh; ++y)
        for (UINT x = 0; x < kFineWide; ++x) {
            const auto at = parts.At(side, x, y);
            const double edge = std::abs((EyeAt(frame, side) / kLight + at[0]) * (.5 * kWide));
            float detail = g_panel ? (edge < 2.5 ? .35f : -.35f) : Fine(Seen(frame, side, at[0], at[1]));
            if (g_turnSign && (g_turnWindow == TurnWindow::Quarter || g_turnWindow == TurnWindow::Edge)) {
                const auto eye = TurnEye(frame, side);
                const auto lens = WideLens();
                const double ray = std::abs(WindowRay(eye, TurnSurface(eye, at[0], at[1]), lens));
                const double radius = WindowRadius(y * kHigh / kFineHigh);
                const float wall = g_turnWindow == TurnWindow::Edge ? -.2f : 0.f;
                detail = ray < radius ? .35f : std::abs(ray - lens.gap) < radius ? -.35f : wall;
            }
            bytes[layout.Offset + y * layout.Footprint.RowPitch + x] = static_cast<std::int8_t>(std::lround(detail / render::kMostStops * 127));
        }
    upload->Unmap(0, nullptr);
    D3D12_TEXTURE_COPY_LOCATION to{made.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, from{upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    from.PlacedFootprint = layout;
    gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    gpu.Finish();
    return made;
}

}  // namespace
