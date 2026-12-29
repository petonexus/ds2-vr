// With one eye in turn, the way of the camera since the frame before holds the step from the other eye and what the player walked. For his
// arms, which go with him, only the first counts (measured on 24 December, S095: sleeves torn as soon as he walked).
#include <windows.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ds2/one_eye.h"

namespace {

constexpr decima::dlss::Size kDrawn{2864, 1616};
constexpr float kNear = .1f, kSide = 1.f;  // spans of one tangent to each side
constexpr double kSpeed = 1.5;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "one eye, walking: %s\n", why);
    std::exit(1);
}

decima::dlss::Constants Told(int eye) {
    decima::dlss::Constants out{};
    const float scale[]{eye ? -1.f : -.5f, .5f};
    const unsigned char flags[]{1, 1, 0, 0, 0, 0, 1};
    std::memcpy(out.bytes.data() + 0x148, scale, sizeof scale);
    std::memcpy(out.bytes.data() + 0x198, flags, sizeof flags);
    return out;
}

// The one eye that was drawn, in both records.
decima::sky::Stereo Drawn(std::uint32_t serial, std::array<double, 3> place, int both = kDrawn.width) {
    decima::sky::Stereo out{serial, {}};
    for (int tile = 0; tile < 2; ++tile) {
        auto& to = out.eyes[tile];
        to.viewport = {0, 0, (tile + 1) * both / 2, kDrawn.height};
        auto& eye = to.camera.frustum;
        eye.axis_forward = {0, 1, 0}, eye.axis_up = {0, 0, 1};
        for (std::size_t i = 0; i < 3; ++i) eye.position[i] = static_cast<std::remove_reference_t<decltype(eye.position[i])>>(place[i]);
        auto& p = to.camera.camera_to_projected;
        p[0] = tile ? kSide / 2 : kSide, p[4] = tile ? .5f : 0.f, p[7] = 1, p[10] = kSide, p[13] = -kNear;
    }
    return out;
}

}  // namespace

int main() {
    using namespace ds2::one_eye;
    SetEnvironmentVariableW(L"DS2VR_ONE_EYE", L"1");
    SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", L"1");
    Check(Begin(), "the form of the picture draws one eye");
    decima::ViewFrustum look{};
    look.axis_forward = {0, 1, 0}, look.axis_right = {1, 0, 0}, look.axis_up = {0, 0, 1};
    constexpr std::array<core::Frustum, 2> fields{{{-1, 1, -1, 1}, {-1, 1, -1, 1}}};
    std::array<decima::sky::Stereo, 3> drawn;
    std::array<double, 3> across{};
    std::uint32_t serial = 100;
    // The game's own motion is good for the middle pictures only where both eyes were drawn twice in a row.
    std::optional<decima::sky::Stereo> last;
    const auto paired = [&] {
        const auto turn = *TurnOf(serial);
        const auto now = Drawn(serial, {0, kSpeed * turn.seconds, 1.7});
        const auto frame = FrameOf(turn, now, MotionOf(turn, now, last, {}, kDrawn, Told(0), Told(1)), kDrawn);
        last = now;
        Check(frame.has_value(), "the frame is known");
        return frame->paired;
    };
    bool both = false;  // the pair before
    Ready(true);
    // Pairs do not come evenly, and he walks by the clock.
    for (int alone = 0; alone < 3; ++serial) {
        Sleep(serial % 2 ? 40 : 20);
        auto left = look, right = look;
        left.position[0] = -.0315, right.position[0] = .0315;
        const auto way = Choose({left, right}, fields, true);
        Number(serial);
        Check(paired() == (both && way == Way::Both), "the motion leads from both eyes to both only between two such pairs");
        both = way == Way::Both;
        if (both) { Check(serial < 120, "one eye in the end"); continue; }
        const auto at = static_cast<std::size_t>(alone++);
        across[at] = way == Way::Left ? -.0315 : .0315;
        drawn[at] = Drawn(serial, {across[at], kSpeed * TurnOf(serial)->seconds, 1.7});
    }
    const auto motion = MotionOf(*TurnOf(serial - 1), drawn[2], drawn[1], drawn[0], kDrawn, Told(0), Told(1));
    Check(motion.way && motion.way->older && motion.way->older->tile == 0 && !motion.forgets, "the frame leads to the same eye's last one");
    // The same eye on more pixels, after two that had their tile: the way back is counted in those, and the shares of the picture stay.
    {
        constexpr decima::dlss::Size kWide{3584, kDrawn.height};
        auto wide = Drawn(serial - 1, {across[2], kSpeed * TurnOf(serial - 1)->seconds, 1.7}, kWide.width);
        const auto wider = MotionOf(*TurnOf(serial - 1), wide, drawn[1], drawn[0], kWide, Told(0), Told(1));
        Check(wider.way && wider.way->older && !wider.forgets, "a wider eye goes on from its own narrower one");
        const auto at = [](const decima::sky::Transfer& way, double share, int width) {
            const float px = static_cast<float>(share * width / 2), py = kDrawn.height / 3.f, near_by = 2.f;
            std::array<float, 3> to{};
            for (int r = 0; r < 3; ++r) to[r] = way.rows[r * 4] * px + way.rows[r * 4 + 1] * py + way.rows[r * 4 + 2] + way.closer[r] * near_by * way.views[0].near_plane;
            return to[0] / to[2] / (static_cast<float>(width) / 2);
        };
        Check(std::abs(at(*wider.way, .7, kWide.width) - at(*motion.way, .7, kDrawn.width)) < 1e-4f, "to the same place");
        auto odd = drawn[1];
        odd.eyes[1].viewport[2] = kWide.width;
        Check(!MotionOf(*TurnOf(serial - 1), wide, odd, drawn[0], kWide, Told(0), Told(1)).way, "two records that do not tell of one size are no pair");
        Check(!MotionOf(*TurnOf(serial - 1), Drawn(serial - 1, {0, 0, 1.7}, 4640), drawn[1], drawn[0], {4640, kDrawn.height}, Told(0), Told(1)).way, "nor is twice the width");
    }
    // A sleeve, 30 cm before the eye drawn now and 20 to its side, all the while.
    constexpr double kAhead = .3, kAside = .2;
    const double half = kDrawn.width / 4.;
    const float x = static_cast<float>(half + half * kAside / kAhead), y = kDrawn.height / 2.f, depth = motion.way->views[0].near_plane / static_cast<float>(kAhead);
    const auto was = [&](const std::array<float, 4>& step) {
        std::array<float, 3> to{};
        for (int r = 0; r < 3; ++r) to[r] = motion.way->rows[r * 4] * x + motion.way->rows[r * 4 + 1] * y + motion.way->rows[r * 4 + 2] + step[r] * depth;
        return to[0] / to[2];
    };
    const double want = half + half * (kAside + across[2] - across[1]) / kAhead;
    const auto closer = decima::sky::Closer(*motion.way);
    const auto beside = decima::sky::Older(*motion.way)->beside;
    std::printf("walking: the sleeve was at %.2f, found at %.2f, as a thing of the world at %.2f\n", want, was(beside),
                was({closer[0], closer[1], closer[2], 0}));
    Check(std::abs(was(beside) - want) < .5, "a sleeve is found where the other eye saw it, however he walks");
    Check(std::abs(was({closer[0], closer[1], closer[2], 0}) - want) > 20, "which the camera's whole way does not say");
    // The middle pair was drawn four centimetres before or after the position predicted
    // by the clock. Both eyes went with the rider. Their separation did not change.
    for (const double shift : {-.04, .04}) {
        auto middle = drawn[1];
        for (auto& tile : middle.eyes) tile.camera.frustum.position[1] += shift;
        const auto ride = MotionOf(*TurnOf(serial - 1), drawn[2], middle, drawn[0], kDrawn, Told(0), Told(1));
        Check(ride.way && ride.way->older && !ride.forgets, "both intervals of an uneven ride are known");
        const auto carried = decima::sky::Older(*ride.way)->beside;
        const auto ground = decima::sky::Closer(*ride.way);
        std::printf("uneven ride: sleeve %.2f, expected %.2f, ground step %.3f\n", was(carried), want, ground[2] * depth);
        Check(std::abs(was(carried) - want) < .5, "the step between eyes on the rider is independent of acceleration");
        Check(std::abs((ground[2] - closer[2]) * motion.way->views[0].near_plane + shift) < .001,
              "the full measured step still moves the ground");
    }
    Missed();
    for (const bool should : {false, true}) {
        Sleep(20);
        Check(Choose({look, look}, fields, true) == Way::Both, "both eyes while the maker recovers");
        Number(serial);
        if (!should) {
            // drawn[2] is the pair before, of one eye, and drawn[1] the one before that, of the other.
            const auto turn = *TurnOf(serial);
            const std::size_t missed = TurnOf(serial - 1)->way == Way::Left ? 1 : 0;
            auto now = Drawn(serial, {0, kSpeed * turn.seconds, 1.7});
            for (std::size_t eye = 0; eye < 2; ++eye) now.eyes[eye].camera.frustum.position[0] = eye ? .0315f : -.0315f;
            const auto both_now = MotionOf(turn, now, drawn[2], drawn[1], kDrawn, Told(0), Told(1));
            Check(!both_now.forgets && both_now.way && both_now.way->older && both_now.way->older->tile == missed,
                  "the first pair with both eyes goes on from what DLSS remembers of each");
            const auto& to = *both_now.way->older;
            const double metres = kSpeed * (turn.seconds - TurnOf(serial - 2)->seconds), ahead = 5;  // a stone before that eye, five metres away
            std::array<float, 3> at{};
            for (int r = 0; r < 3; ++r) at[r] = to.rows[r * 4] * x + to.rows[r * 4 + 1] * y + to.rows[r * 4 + 2] + 2 * to.closer[r] * both_now.way->views[missed].near_plane / static_cast<float>(ahead);
            Check(std::abs(at[0] / at[2] - (half + (x - half) * ahead / (ahead + metres))) < .5, "the eye that was missed leads past the other one, to its own last picture");
            Check(both_now.leads[missed] && both_now.leads[1 - missed] && both_now.leads[missed]->seconds > both_now.leads[1 - missed]->seconds, "and says when that was");
            const auto frame = FrameOf(turn, now, both_now, kDrawn);
            Check(frame && !frame->paired, "but the game's own motion is not that of two such pairs");
            Check(MotionOf(turn, now, drawn[2], {}, kDrawn, Told(0), Told(1)).forgets, "without that picture DLSS starts anew");
        }
        Check(paired() == should, "and the first of those pairs leads to the one eye before it");
        ++serial;
    }
    return 0;
}
