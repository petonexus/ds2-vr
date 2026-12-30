#include "xr/session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

// What OFXR 0.5.1 does with a quad in a frame that it makes up, `part` of the way from the last frame to the new one: the new
// picture, on the way between the two places when it takes both for the same quad (composition_panels.hpp, `match`, `between`).
static xr::OverlayLayer MadeUp(const xr::OverlayLayer& last, const xr::OverlayLayer& now, float part) {
    auto made = now;
    if (last.swapchain != now.swapchain || last.space != now.space) return made;
    const auto &a = last.plane.pose.orientation, &b = now.plane.pose.orientation;
    auto& q = made.plane.pose.orientation;
    q = {a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part, a.z + (b.z - a.z) * part, a.w + (b.w - a.w) * part};
    const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    q = {q.x / length, q.y / length, q.z / length, q.w / length};
    return made;
}

int main() {
    const xr::OverlayPixels drawn{42, {229, 263, 409, 86}, 1};
    auto check = [](bool ok, const char* message) {
        if (ok) return;
        std::fprintf(stderr, "overlay: %s\n", message);
        std::exit(1);
    };
    check(drawn.Reuses(drawn), "the previous image can follow the eyes without another GPU submission");
    check(!drawn.Reuses({}) && !xr::OverlayPixels{}.Reuses({}), "unreleased and dynamic content must be drawn");
    auto next = drawn;
    ++next.picture;
    check(!next.Reuses(drawn), "a new picture can contain new letters");
    next = drawn;
    next.light = 0.95f;
    check(!next.Reuses(drawn), "fades are still drawn");
    next = drawn;
    ++next.crop.left;
    check(!next.Reuses(drawn), "even a shift without resizing changes the crop");
    next = drawn;
    ++next.crop.width;
    check(!next.Reuses(drawn), "a new size must never expose stale pixels");
    using xr::OverlayAction;
    xr::Overlay overlay{};
    overlay.pixels = drawn;
    check(overlay.Next(true, {}) == OverlayAction::Draw, "a caller without an allocator check can request an image");
    bool available = false;
    unsigned checked = 0;
    overlay.can_draw = [&] { ++checked; return available; };
    check(overlay.Next(true, drawn) == OverlayAction::Reuse && !checked, "a released image needs no command list");
    check(overlay.Next(true, next) == OverlayAction::Skip && checked == 1, "a busy overlay skips acquisition when its crop changed");
    check(overlay.Next(false, drawn) == OverlayAction::Skip, "the old image cannot be reused after a resize");
    check(overlay.Next(true, drawn) == OverlayAction::Reuse, "skipping an overlay preserves its last released pixels");
    overlay.keep = true;
    overlay.pixels = next;
    check(overlay.Next(true, drawn) == OverlayAction::Reuse, "a busy backdrop shows its last image rather than black");
    check(overlay.Next(true, {}) == OverlayAction::Skip && overlay.Next(false, drawn) == OverlayAction::Skip,
          "but none that was never drawn or has another size");
    available = true;
    check(overlay.Next(true, drawn) == OverlayAction::Draw, "and it follows the new picture as soon as it can");
    available = false;
    overlay.keep = false;
    overlay.pixels = {};
    check(overlay.Next(true, drawn) == OverlayAction::Skip, "a busy dynamic panel cannot reuse its old image");
    available = true;
    check(overlay.Next(true, drawn) == OverlayAction::Draw, "a busy frame does not disable the next attempt");
    unsigned calls = 0;
    std::array<xr::Overlay, xr::MaximumOverlays + 1> stack{};
    const auto three = std::span(stack).first(3);
    const auto ready = xr::DrawOverlayStack(three, [&](std::size_t) { return ++calls <= 2; });
    check(calls == 3 && !ready[0] && ready[1] && ready[2] && !ready[3],
          "draw the interactive top layer first and keep composition indices when the queue fills");
    calls = 0;
    xr::DrawOverlayStack({}, [&](std::size_t) { ++calls; return true; });
    xr::DrawOverlayStack(stack, [&](std::size_t) { ++calls; return true; });
    check(calls == xr::MaximumOverlays, "empty and oversized stacks stay within the swapchains");
    stack[2].attached_to = 1;
    calls = 0;
    const auto busy = xr::DrawOverlayStack(three, [&](std::size_t) { return ++calls == 1; });
    check(busy[1] && !busy[2], "one command list must show the native marks before their optional caption");
    calls = 0;
    const auto missing = xr::DrawOverlayStack(three, [&](std::size_t i) { ++calls; return i != 1; });
    check(!missing[1] && !missing[2] && missing[0] && calls == 2, "skip the caption when the native overlay failed");
    const auto all_ready = xr::DrawOverlayStack(three, [](std::size_t) { return true; });
    check(all_ready[0] && all_ready[1] && all_ready[2], "a ready picture admits its label");
    for (const std::size_t invalid : {std::size_t{2}, std::size_t{3}, xr::MaximumOverlays}) {
        stack[2].attached_to = invalid;
        check(!xr::DrawOverlayStack(three, [](std::size_t) { return true; })[2], "an attachment requires an earlier valid slot");
    }
    stack[2].attached_to.reset();
    check(xr::DrawOverlayStack(three, [](std::size_t i) { return i != 1; })[2], "a panel using the same slot stands on its own again");

    // OFXR makes up the first two quads. The backdrop is the first, so a big overlay needs one more quad before it.
    std::array<xr::Overlay, xr::MaximumOverlays> list{};
    for (auto& one : list) one.plane = {{{0, 0, 0, 1}, {0, 0, -2}}, 3, 2}, one.width = 3584, one.height = 2016;
    list[1].speck = [](ID3D12Resource*) { return true; };
    const auto chain = [](std::size_t i) { return reinterpret_cast<XrSwapchain>(i + 10); };
    const auto tiny = reinterpret_cast<XrSwapchain>(std::size_t{99});
    std::array<xr::OverlayLayer, xr::MaximumOverlays> shown{};
    unsigned specks = 0;
    const auto count = [&](std::array<bool, xr::MaximumOverlays> drawn_now, bool made = true) {
        return xr::ListOverlays(list, drawn_now, chain, [&](const xr::Overlay& speck) {
            ++specks;
            check(speck.draw && speck.Image() == std::pair(16u, 16u) && speck.pixels.Reuses(speck.pixels),
                  "the speck has a small image of its own, drawn once");
            return made ? tiny : XrSwapchain{XR_NULL_HANDLE};
        }, shown);
    };
    check(count({false, true, false, false, true}) == 3 && shown[0].swapchain == tiny && shown[1].swapchain == chain(1) &&
              shown[2].swapchain == chain(4), "the speck takes the place before the interface at the ear");
    check(shown[0].plane.width <= .001f && shown[0].plane.height <= .001f && shown[1].width == 3584 && shown[1].plane.width == 3,
          "it is too small to be seen, and the interface stays as it is");
    check(count({false, true}, false) == 1 && shown[0].swapchain == chain(1), "a speck that cannot be drawn costs nothing");
    specks = 0;
    check(count({true, false, true}) == 2 && !specks && shown[0].swapchain == chain(0), "no speck without the interface at the ear");
    std::array<bool, xr::MaximumOverlays> all;
    all.fill(true);
    check(count(all) == xr::MaximumOverlays && !specks && shown[1].swapchain == chain(1),
          "with every place in use the overlays go first");
    list[1].as_sent = true;
    list[4].attached_to = 1;
    check(count({false, true, false, false, true}) == 3 && shown[1].swapchain == chain(1) &&
              shown[2].swapchain == chain(4) && shown[2].as_sent, "the caption follows the marks through generated frames and turns");
    check(count({false, false, false, false, true}) == 0, "a caption cannot be submitted alone");
    list[4].attached_to.reset();

    // His head at the ear on 22 December 2026 (S017, 8:15 to 9:07): between two pictures the look that they are drawn
    // for turns by 0.33 degrees in the middle of all cases, by 1.6 in one of ten and by 13 at most.
    const auto twin = reinterpret_cast<XrSpace>(std::size_t{7}), room = reinterpret_cast<XrSpace>(std::size_t{8});
    const auto heading = [](const xr::OverlayLayer& layer) {
        return 2 * std::atan2(layer.plane.pose.orientation.y, layer.plane.pose.orientation.w) * 180 / std::numbers::pi_v<float>;
    };
    float turned = 0, worst = 0, panel = 0;
    xr::OverlayLayer last{}, last_panel{};
    unsigned frame = 0;
    for (const float step : {0.f, .33f, .33f, 1.6f, -1.6f, 13.f, -.33f}) {
        turned += step;
        const float half = turned * std::numbers::pi_v<float> / 360;
        for (const std::size_t i : {1, 4}) list[i].plane.pose.orientation = {0, std::sin(half), 0, std::cos(half)};
        list[1].as_sent = true;
        check(xr::ListOverlays(list, {false, true, false, false, true}, chain, [&](const xr::Overlay&) { return tiny; }, shown) == 3,
              "the interface, its speck and a panel");
        xr::KeepAsSent({shown.data(), 3}, ++frame % 2 ? twin : room, {});
        for (const float part : {1 / 3.f, 2 / 3.f}) {
            if (frame == 1) break;
            worst = std::max(worst, std::abs(heading(MadeUp(last, shown[1], part)) - turned));
            panel = std::max(panel, std::abs(heading(MadeUp(last_panel, shown[2], part)) - (turned - step * (1 - part))));
        }
        last = shown[1];
        last_panel = shown[2];
    }
    check(worst < .01f, "a frame that is made up leaves the markings on what they mark");
    check(panel < .05f, "and still carries a panel along with the hand or the head it follows");

    // A turn by the stick moves the eyes' picture once more after it is drawn: .27 degrees in the middle of his turns at 43:59.
    const float half = .27f * std::numbers::pi_v<float> / 360;
    const std::array<XrPosef, 2> eyes{{{{0, 0, 0, 1}, {.97f, 1.6f, 2}}, {{0, 0, 0, 1}, {1.03f, 1.6f, 2}}}};
    const auto turn = xr::TurnBetweenEyes(eyes, {0, std::sin(half), 0, std::cos(half)});
    std::array<xr::OverlayLayer, 2> over{{{chain(1), {{{0, 0, 0, 1}, {1, 1.6f, -6}}, 4, 3}, 10, 10, true},
                                          {chain(4), {{{0, 0, 0, 1}, {1, 1.6f, -6}}, 4, 3}, 10, 10}}};
    xr::KeepAsSent(over, twin, turn);
    const auto& moved = over[0].plane.pose;
    check(std::abs(heading(over[0]) - .27f) < .001f && std::abs(moved.position.x - (1 - 8 * std::sin(2 * half))) < .001f &&
              std::abs(moved.position.y - 1.6f) < .001f, "the markings turn with it, about the eyes");
    check(over[1].plane.pose.position.x == 1 && over[1].space == XR_NULL_HANDLE, "and a panel stays in the room");
}
