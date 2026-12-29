// Proof of the judgement of a turn of the head, on a world of far detail drawn in memory for lenses like the headset's.
#include <cmath>

#include "test_support.h"
#include "turned.h"

namespace judge::test {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kWidth = 1032, kHeight = 1104;
const Lens kLens{1.37, 0.97, 0.97, 1.37};  // tangents of each eye to its own left and right, as the simulator's lenses
constexpr double kUp = 1.428;              // and up and down: 55 degrees

double Degrees(double radians) { return radians * 180 / kPi; }

// What one eye sees of a far world with the head turned `yaw` degrees to the left: detail by direction, 12 px a degree.
// The sky, above 30 degrees, may lag behind at `sky_yaw`, as a sky drawn from another camera would.
Picture Far(double left, double right, double yaw, double sky_yaw) {
    static const synthetic::Texture world(17, 3000, 1600);
    Picture picture{kWidth, kHeight, std::vector<std::uint8_t>(static_cast<std::size_t>(kWidth) * kHeight * 3)};
    std::uint8_t* out = picture.rgb.data();
    for (int y = 0; y < kHeight; ++y) {
        const double v = kUp - (y + 0.5) / kHeight * 2 * kUp;
        for (int x = 0; x < kWidth; ++x) {
            const double u = -left + (x + 0.5) / kWidth * (left + right);
            const double around = Degrees(std::atan(u)), up = Degrees(std::atan(v / std::sqrt(1 + u * u)));
            const double turned = up > 30 ? sky_yaw : yaw;
            const std::uint8_t level = synthetic::Level(world.At((around - turned + 120) * 12, (70 - up) * 12));
            *out++ = level, *out++ = level, *out++ = level;
        }
    }
    return picture;
}

Eyes Seen(double yaw, double right_yaw, double sky_yaw) {
    return {Far(kLens.left_eye_left, kLens.left_eye_right, yaw, sky_yaw), Far(kLens.right_eye_left, kLens.right_eye_right, right_yaw, sky_yaw)};
}
Eyes Seen(double yaw) { return Seen(yaw, yaw, yaw); }

Verdict Turn(const Eyes& before, const Eyes& now, double yaw) { return JudgeTurn({&now, &before, kLens, yaw, kUp, kUp}); }

void StillWorld() {
    const Eyes ahead = Seen(0);
    const Verdict left = Turn(ahead, Seen(10), 10);
    Expect(Outcome::Passed, left, "the head turns 10 degrees to the left and the far world stays");
    Check(Near(Metric(left, "left_deg"), 10, 0.1) && Near(Metric(left, "right_deg"), 10, 0.1), "both eyes read the turn to a tenth of a degree");
    Check(Near(Metric(left, "left_sky_deg"), 10, 0.1) && Near(Metric(left, "right_far_deg"), 10, 0.1), "the sky and the far ground alike");
    Expect(Outcome::Passed, Turn(ahead, Seen(-20), -20), "the head turns 20 degrees to the right");
    Expect(Outcome::Passed, Turn(ahead, Seen(0.2), 0), "a turn too small to matter");
}

void WorldThatFollows() {
    const Eyes ahead = Seen(0);
    Expect(Outcome::Failed, Turn(ahead, Seen(8), 10), "the world turns 2 degrees along with the head", "of the left eye moved 8.0");
    Expect(Outcome::Failed, Turn(ahead, Seen(10, 10, 5), 10), "only the sky lags behind", "the sky of the left eye moved 5.0");
    Expect(Outcome::Failed, Turn(ahead, Seen(10, 8.5, 10), 10), "only the right eye lags behind", "right eye moved 8.5");
}

void NothingToFollow() {
    const Picture grey = synthetic::Solid(kWidth, kHeight, 90);
    const Eyes flat{grey, grey};
    Expect(Outcome::Unknown, Turn(flat, flat, 10), "a sky without detail", "too little far detail");
}

}  // namespace

void TurnTests() {
    StillWorld();
    WorldThatFollows();
    NothingToFollow();
}

}  // namespace judge::test
