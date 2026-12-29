// The band of the interface that holds the game's interaction prompts, the box of a prompt in it, and where a prompt stands
// in the view.
#include "core/prompt.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <utility>
#include <vector>

#include "core/subtitles.h"
#include "core/wrist.h"

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "prompt: %s\n", what);
    std::exit(1);
}

bool Apart(const core::PixelRect& a, const core::PixelRect& b) {
    return a.left + a.width <= b.left || b.left + b.width <= a.left || a.top + a.height <= b.top || b.top + b.height <= a.top;
}

void Band() {
    // Run S077 (039 and 042): the prompt the game drew while a terminal was held, in 4096 by 2304, runs from 1576
    // to 2707 across and from 1765 to 1839 down.
    const auto rect = core::PromptRect(4096, 2304);
    Check(rect.left <= 1576 && rect.left + rect.width >= 2707 && rect.top <= 1765 && rect.top + rect.height >= 1839,
          "it holds the prompt the game drew for a hold");
    for (const auto [width, height] : {std::pair{4096u, 2304u}, {3440u, 1440u}, {1920u, 1080u}, {2560u, 1600u}}) {
        const auto band = core::PromptRect(width, height);
        Check(band.width > width / 10 && band.height > height / 20 && band.left + band.width <= width &&
                  band.top + band.height <= height, "the band is inside the picture and big enough to read");
        Check(Apart(band, core::SubtitleRect(width, height)), "and takes nothing of the subtitles'");
        const auto wrist = core::WristRectsOf(width, height);
        Check(Apart(band, wrist.status) && Apart(band, wrist.notices), "nor of the cargo or the notices");
    }
    Check(core::PromptRect(32, 32) == core::PixelRect{}, "a picture too small holds none");
}

constexpr float kDegree = std::numbers::pi_v<float> / 180, kAway = core::SubtitlePlace::kDistance;
constexpr core::PixelRect kOne{229, 263, 478, 86};  // run S025 (004): one action, in 4096 by 2304

float Degrees(float metres) { return 2 * std::atan(metres / 2 / kAway) / kDegree; }
float Letters(const core::PixelRect& box) {  // in the view; the game writes every action in the same 41 pixels
    return Degrees(core::PromptView::Of(box, 2304).height * 41 / box.height);
}

void Size() {
    // The subtitles' line of speech, 43 pixels of the 259 of their band in 3440 by 1440 (run S005, 012).
    const auto band = core::SubtitleRect(3440, 1440);
    const float speech = Degrees(core::SubtitlePlace::kWidth * band.height / band.width * 43 / 259);
    Check(Letters(kOne) > speech * 1.45f && Letters(kOne) < speech * 1.6f, "an action is read at a glance: larger than speech");
    // Session S026, audio 12:07 to 12:44: five actions at once beside the board, which he could not read. One box
    // holds them all, whether the game stacks them or puts them in a row.
    for (unsigned lines = 2; lines <= 5; ++lines) {
        const core::PixelRect stack{229, 0, 700, 368 * lines / 5}, row{0, 263, std::min(1966u, 478 * lines), 86};
        Check(Letters(stack) > speech, "more actions do not take the letters below the subtitles'");
        Check(Letters(row) > speech, "nor side by side");
        const auto size = core::PromptView::Of(stack, 2304);
        Check(std::abs(size.width / size.height - float(stack.width) / stack.height) < .001f, "and they are not stretched");
    }
    Check(std::abs(Letters({0, 0, 300, 60}) - Letters(kOne)) < .001f, "a short press has no ring round its button and the same letters");
    const auto small = core::PromptView::Of({115, 132, 239, 43}, 1152), full = core::PromptView::Of(kOne, 2304);
    Check(std::abs(small.width - full.width) < .003f && std::abs(small.height - full.height) < .003f,
          "the size in the view does not follow the resolution of the interface");
    const auto widest = core::PromptView::Of(core::PromptRect(4096, 2304), 2304);
    Check(widest.width <= core::PromptView::kWidest && widest.height <= core::PromptView::kTallest + .0001f,
          "stray dots at the ends of the band never spread a prompt over the view");
    Check(!core::PromptView::Of({}, 2304).width && !core::PromptView::Of(kOne, 0).width && !core::PromptView::Of(kOne, NAN).width,
          "no box or no picture: nothing is drawn");
}

// The subtitles' panel takes from `top` to `bottom`, in degrees below the eyes.
void Place() {
    const auto band = core::SubtitleRect(4096, 2304);
    const float half = Degrees(core::SubtitlePlace::kWidth * band.height / band.width) / 2;
    const float top = core::SubtitlePlace::kBelow - half;
    for (const float height : {.03f, core::PromptView::Of(kOne, 2304).height, .2f, core::PromptView::kTallest}) {
        const float lower_edge = core::PromptView::Below(core::SubtitlePlace::kBelow, height) + Degrees(height) / 2;
        Check(lower_edge < top && lower_edge > top - .5f, "a prompt of any height ends just over the subtitles");
    }
    Check(core::PromptView::Below(core::SubtitlePlace::kBelow, core::PromptView::Of(kOne, 2304).height) > 10,
          "so one action stands lower than the 8 degrees that he called the centre");
    Check(core::PromptView::Below(4, .1f) == 0 && core::PromptView::Below(0, .28f) == 0, "and never above the eyes");
}

void OnArrival() {
    core::PromptView view;
    const auto follow = [&](core::Quat q, std::uint64_t tick, bool offered) {
        const core::Pose eye{q, {}};
        return view.Follow({eye, eye}, tick, offered, 1.75f, 15, .1f);
    };
    Check(!follow({}, 100, false), "with no prompt nothing is shown");
    constexpr core::Quat left{0, 0.70710678f, 0, 0.70710678f};
    const auto first = follow(left, 111, true);
    Check(first && first->position.x < -1.7f && std::abs(first->position.z) < 0.001f,
          "after a turn a brief offer starts ahead, not at the previous heading");
    const auto next = follow({}, 122, true);
    Check(next && next->position.x < -1.5f, "an offer already visible keeps its reading slack");
    Check(!follow({}, 133, false), "do not advertise an action once the prompt is gone");
    const auto fresh = follow({}, 144, true);
    Check(fresh && fresh->position.z < -1.7f, "each new interaction starts in front of the player");
}

void LookAtTarget() {
    core::PromptView view;
    constexpr float degree = std::numbers::pi_v<float> / 180;
    const auto follow = [&](float down, float yaw, std::uint64_t tick, float distance) {
        const core::Quat turn{0, std::sin(yaw * degree / 2), 0, std::cos(yaw * degree / 2)};
        const core::Quat pitch{-std::sin(down * degree / 2), 0, 0, std::cos(down * degree / 2)};
        const core::Pose head{core::Multiply(turn, pitch), {1, 1.6f, -2}};
        const auto pose = view.Follow({head, head}, tick, true, distance, 15, .1f);
        Check(!!pose, "a usable target has a prompt");
        const auto ray = pose->position - head.position;
        Check(std::abs(core::Length(ray) - distance) < .001f, "looking down preserves reading distance");
        Check(core::Dot(core::Rotate(pose->orientation, {0, 0, -1}), ray) > distance * .999f,
              "the prompt faces the reader");
        return core::Dot(core::Rotate(head.orientation, {0, 0, -1}), ray) / distance;
    };
    Check(follow(60, 0, 100, 1.75f) > std::cos(16 * degree), "a door or console below eye level stays in reading range");
    Check(follow(-36, 0, 111, 3) > std::cos(16 * degree), "an upward glance can still find the action");
    for (unsigned i = 0; i < 12; ++i) follow(0, 90, 122 + 11 * i, 1);
    Check(follow(0, 90, 260, 1) > std::cos(16 * degree), "a sustained turn cannot leave X outside the view");
    const float speech = Degrees(core::SubtitlePlace::kWidth * .15f) / 2;
    for (const float below : {0.f, 5.f, 15.f, 35.f}) {
        for (const float height : {.05f, .1f, core::PromptView::kTallest}) {
            for (const float pitch : {0.f, 12.f, 24.f, 45.f, 75.f, 90.f}) {
                const core::Pose eye{{-std::sin(pitch * degree / 2), 0, 0, std::cos(pitch * degree / 2)}, {}};
                const auto offer = view.Follow({eye, eye}, 300, true, 1.75f, below, height, true);
                const auto angle = std::asin(-offer->position.y / 1.75f) / degree;
                Check(std::abs(angle - below) > speech + Degrees(height) / 2,
                      "the actions never cover concurrent dialogue, even at eye level");
            }
        }
    }
}

}  // namespace

int main() {
    Band();
    Size();
    Place();
    OnArrival();
    LookAtTarget();
    return 0;
}
