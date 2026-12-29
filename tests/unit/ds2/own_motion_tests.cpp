// The mod makes pictures between two pairs only from a pair whose motion it knows, and it knows that where the cameras of both can be
// joined (decima::sky::Between). A camera that looks ahead of the head turns farther from pair to pair than the head does.
#include "decima/sky_motion.h"
#include "core/made_frame.h"
#include "ds2/feet_height.h"
#include "ds2/own_cut.h"
#include "ds2/smooth_projection.h"
#include "ds2/turn_margin.h"
#include "xr/head_lead.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

#include "look_samples.h"

namespace {

constexpr float kRad = .01745329252f;
constexpr XrTime kRefresh = 11'111'111;
constexpr int kEvery = 3;  // refreshes from one pair to the next
constexpr float kAhead = .072f;
constexpr decima::dlss::Size kDrawn{2448, 1384};
const ds2::EyeLens kLens{{core::FrustumFromAngles(-54 * kRad, 40 * kRad, -55 * kRad, 44 * kRad),
                          core::FrustumFromAngles(-40 * kRad, 54 * kRad, -55 * kRad, 44 * kRad)}, .063f};

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: own motion: %s\n", why);
    std::exit(1);
}

// What the game tells DLSS about one eye.
decima::dlss::Constants Told(int eye) {
    decima::dlss::Constants out{};
    const float scale[]{eye ? -1.f : -.5f, .5f};
    const unsigned char flags[]{1, 1, 0, 0, 0, 0, 1};
    std::memcpy(out.bytes.data() + 0x148, scale, sizeof scale);
    std::memcpy(out.bytes.data() + 0x198, flags, sizeof flags);
    return out;
}

// The two cameras that draw a pair for this look and this field, as the records of the game hold them.
decima::sky::Stereo Drawn(std::uint32_t serial, core::Quat look, const ds2::EyeLens& lens) {
    decima::sky::Stereo out{serial, {}};
    for (int eye = 0; eye < 2; ++eye) {
        auto& to = out.eyes[eye];
        to.viewport = {0, 0, (eye + 1) * kDrawn.width / 2, kDrawn.height};
        const auto ahead = core::Rotate(look, {0, 0, -1}), up = core::Rotate(look, {0, 1, 0});
        to.camera.frustum.axis_forward = {ahead.x, -ahead.z, ahead.y};  // up is Z there
        to.camera.frustum.axis_up = {up.x, -up.z, up.y};
        const auto& f = lens.fields[eye];
        const float across = 2 / (f.right - f.left), upward = 2 / (f.up - f.down);
        // The record of the right eye is as wide as both, so the middle of its view and its scale are in halves of that.
        const float middle = -f.left / (f.right - f.left);
        auto& p = to.camera.camera_to_projected;
        p[0] = eye ? across / 2 : across;
        p[4] = eye ? middle : 2 * middle - 1;
        p[6] = -(2 * f.up / (f.up - f.down) - 1);
        p[7] = 1, p[10] = upward, p[13] = -.1f;
    }
    return out;
}

// The same pair as FrameWarp gets it: what the cameras did (PairGuides::Keep) and what the head did.
float Alone(const decima::sky::Transfer& way, core::Quat then, core::Quat now) {
    render::WarpEye eye{way.views[0].now, way.views[0].before, way.views[0].near_plane, {}, {}, core::SeenBefore({now, {}}, {then, {}})};
    eye.camera = decima::sky::WholeWay(way, 0);
    return ds2::TurnedAlone(eye, kDrawn.width / 2, kDrawn.height);
}

struct Pairs {
    int all = 0, lost = 0, wider = 0, lost_same_width = 0, turned = 0, lost_near = 0;
    float most = 0;  // degrees from one camera to the next
    float alone = 0;  // the same without what the head turned
};

Pairs Count(std::span<const core::Quat> heads) {
    const auto left = Told(0), right = Told(1);
    xr::HeadLead lead;
    ds2::TurnMargin margin;
    std::optional<decima::sky::Stereo> before;
    core::Quat looked{};
    float width = 0;
    Pairs out;
    for (std::size_t i = 0; i < heads.size(); ++i) {
        const auto& q = heads[i];
        std::array<XrView, 2> views{{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}};
        for (const int eye : {0, 1}) views[eye].pose = {{q.x, q.y, q.z, q.w}, {eye ? .0315f : -.0315f, 0, 0}};
        const auto now = static_cast<XrTime>(i + 1) * kRefresh;
        lead.Follow(views, now, 1, true);
        const auto look = xr::ToCore(lead.Eyes(views, kAhead)[0]).orientation;
        const auto lens = margin.Of(kLens, q, q, 0, now, true, 6 * kRefresh, true, 0);
        if (i % kEvery) continue;
        const auto drawn = Drawn(static_cast<std::uint32_t>(i / kEvery + 1), look, lens);
        const float wide = lens.fields[0].right - lens.fields[0].left;
        if (before) {
            const auto turn = core::Multiply(core::Conjugate(looked), look);
            const float angle = 2 * std::atan2(std::hypot(turn.x, turn.y, turn.z), std::abs(turn.w)) / kRad;
            const auto way = decima::sky::Between(*before, drawn, kDrawn, left, right, decima::sky::kQuickLook);
            if (way) out.alone = std::max(out.alone, Alone(*way, looked, look));
            const bool lost = !way, changed = std::abs(wide - width) > 1e-6f, much = angle > 19.9f;
            ++out.all, out.lost += lost, out.wider += changed, out.lost_same_width += lost && !changed, out.turned += much, out.lost_near += lost && !much;
            out.most = std::max(out.most, angle);
        }
        before = drawn, looked = look, width = wide;
    }
    return out;
}

// A head whose place comes only every `every` seconds and stands still in between, 45 degrees to each side without a stop.
std::vector<core::Quat> Stepped(float speed, float every) {
    std::vector<core::Quat> out;
    for (int i = 0; i < 360; ++i) {
        const float t = every > 0 ? std::floor(i / 90.f / every) * every : i / 90.f, way = std::fmod(t * speed + 45, 180.f);
        out.push_back(ds2::TurnYaw(way < 90 ? way - 45 : 135 - way));
    }
    return out;
}

Pairs Tell(const char* what, std::span<const core::Quat> heads) {
    const auto pairs = Count(heads);
    std::printf("%s: %d pairs, %d without motion. The field changed its width in %d of them; without motion at the same width: %d. "
                "The camera turned more than 19.9 degrees in %d, %.1f at most; without motion below that: %d. Without the head: %.2f degrees at most\n",
                what, pairs.all, pairs.lost, pairs.wider, pairs.lost_same_width, pairs.turned, pairs.most, pairs.lost_near, pairs.alone);
    return pairs;
}

}  // namespace

int main() {
    const auto look = QuickGlance();
    float alone = 0;
    int lost = 0;
    const auto add = [&](const Pairs& pairs) { lost += pairs.lost, alone = std::max(alone, pairs.alone); };
    add(Tell("a quick look", look));
    for (const float every : {0.f, .014f, .02f, .03f, .04f}) {
        for (const float speed : {60.f, 180.f}) {
            char what[64];
            std::snprintf(what, sizeof what, "%.0f degrees/s, a place every %.0f ms", speed, every * 1000);
            add(Tell(what, Stepped(speed, every)));
        }
    }
    Check(lost == 0, "no pair of a turning head is without its motion");
    Check(alone < 1, "all that a camera turns in a look is the head's own turn");
    // A snap turn or a cut, with the head still and in the middle of a look: the camera goes farther than the head.
    for (const float snap : {-45.f, 45.f, 55.f}) for (const float looks : {0.f, 5.f, -5.f}) {
        const auto then = ds2::TurnYaw(10), now = ds2::TurnYaw(10 + looks);
        const auto way = decima::sky::Between(Drawn(1, then, kLens), Drawn(2, ds2::TurnYaw(10 + looks + snap), kLens), kDrawn, Told(0), Told(1), decima::sky::kQuickLook);
        const float by = way ? Alone(*way, then, now) : 0;
        std::printf("a snap of %.0f degrees while the head turns %.0f: %.1f without the head\n", snap, looks, by);
        Check(!way || (std::abs(by - std::abs(snap)) < 1 && by > ds2::kCutDegrees), "a snap turn is a cut however the head turns");
    }
    // The window that records puts each picture where the world is. With the newest pair's heading a made one lay as far beside it as the
    // player had yet to turn: 19 pixels a third of a pair before its end at the speed of his stick.
    const auto at_part = [](float before, float newest, float part) { return ds2::HeadingBetween(before, newest, part).value_or(-1); };
    Check(std::abs(at_part(10, 12.4f, 1 / 3.f) - 10.8f) < 1e-3f && std::abs(at_part(10, 12.4f, 2 / 3.f) - 11.6f) < 1e-3f, "a made picture has the heading of its own moment");
    Check(std::abs(std::remainder(at_part(359, 1, .5f) - 360, 360.f)) < 1e-3f && std::abs(std::remainder(at_part(1, 359, .25f) - .5f, 360.f)) < 1e-3f, "also past the full turn");
    Check(ds2::HeadingBetween({}, 5.f, .5f) == 5.f && !ds2::HeadingBetween(5.f, {}, .5f), "none before it: the newest one's; a snap turn has none");
    // Its moment goes with it: a turn is shown evenly by the time that lies between the two.
    const auto moment = ds2::MomentBetween(core::EvenTurn::Moment{1'000'000'000, 359}, {1'036'000'000, 1.4f}, .25f);
    Check(moment.display == 1'009'000'000 && std::abs(std::remainder(moment.heading - 359.6f, 360.f)) < 1e-3f, "a made picture has its own moment too");
    Check(ds2::MomentBetween({}, {7, 5.f}, 1).display == 7, "a pair that is shown as it is has the one that it was drawn for");
    // DLSS alone keeps its own limit, and a cut has no motion for anybody.
    const auto at = [](std::uint32_t serial, float yaw) { return Drawn(serial, ds2::TurnYaw(yaw), kLens); };
    const auto joined = [&](float yaw, double alike) { return decima::sky::Between(at(1, 0), at(2, yaw), kDrawn, Told(0), Told(1), alike).has_value(); };
    Check(joined(19, decima::sky::kOneScene) && !joined(21, decima::sky::kOneScene), "without frames of the mod's own the limit is 20 degrees");
    Check(joined(59, decima::sky::kQuickLook) && !joined(61, decima::sky::kQuickLook) && !joined(180, decima::sky::kQuickLook), "a cut is a cut");
    Check(!decima::sky::Between(at(1, 0), at(3, 0), kDrawn, Told(0), Told(1), decima::sky::kQuickLook), "nothing is joined over a missing frame");
    // How the eye stands over the ground, for telling grass from trees: 20 degrees up, 12.5 metres high.
    auto before = Drawn(1, {std::sin(10 * kRad), 0, 0, std::cos(10 * kRad)}, kLens), high = before;
    high.serial = 2;
    for (auto* pair : {&before, &high}) for (auto& eye : pair->eyes) eye.camera.frustum.position[2] = 12.5;
    const auto stands = decima::sky::Between(before, high, kDrawn, Told(0), Told(1), decima::sky::kQuickLook);
    Check(stands.has_value(), "a camera at rest is joined with itself");
    for (const auto& view : stands->views)
        Check(std::abs(view.rise[0]) < 1e-5f && std::abs(view.rise[1] - std::cos(20 * kRad)) < 1e-5f && std::abs(view.rise[2] - std::sin(20 * kRad)) < 1e-5f && view.height == 12.5,
              "it knows where the sky is, and how high it stands");
    using ds2::FeetHeight;
    Check(!FeetHeight::Of(10), "nobody told how high the feet stand");
    FeetHeight::Tell(10.8, 1000);
    Check(FeetHeight::Of(1000) == 10.8 && FeetHeight::Of(1249) == 10.8, "the feet stand where the last frame of play had them");
    Check(!FeetHeight::Of(1250), "and nowhere in a scene, which may be on other ground");
    FeetHeight::Tell({}, 2000);
    Check(!FeetHeight::Of(2000), "nor without a body");
    return 0;
}
