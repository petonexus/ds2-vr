// The calm camera of a recording: it follows the head and not the guess, never shows the side of a picture, and keeps one lens.
#include "core/steady_look.h"

#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <vector>

namespace {

using namespace core;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "steady look: %s\n", why);
    std::exit(1);
}

constexpr float kDegree = std::numbers::pi_v<float> / 180;
Quat Yaw(float degrees) { return {0, std::sin(degrees * kDegree / 2), 0, std::cos(degrees * kDegree / 2)}; }
float YawOf(Quat q) { return 2 * std::atan2(q.y, q.w) / kDegree; }

// The left eye of his headset.
Frustum Eye(float wider = 0) {
    return FrustumFromAngles(-(54 + wider) * kDegree, (40 + wider) * kDegree, -(55 + wider) * kDegree, (44 + wider) * kDegree);
}

struct Run {
    std::vector<float> shown, head;
    int uncovered = 0;
};

// Loops of 34 ms, each with a picture 75 ms later that was drawn `ahead` degrees (of loop k) past the head. The window at 60 Hz.
Run Play(auto&& head, auto&& ahead, double seconds, SteadyLook& steady, double start = 100) {
    const auto lens = *RecordLens(Eye());
    Run run;
    int loop = -1;
    for (double t = 0; t < seconds; t += 1. / 60) {
        for (; (loop + 1) * .034 <= t; ++loop) steady.Follow(Yaw(head((loop + 1) * .034 + .04)), 5000 + start + (loop + 1) * .034 + .04, start + (loop + 1) * .034, 1);
        const int old = static_cast<int>((t - .075) / .034);
        if (t < .4) continue;
        const DrawnLook drawn{Yaw(head(old * .034 + .04) + ahead(old)), Eye()};
        const auto look = steady.At(start + t, drawn, lens);
        run.uncovered += !Covers(drawn, look, lens);
        run.shown.push_back(YawOf(look));
        run.head.push_back(head(t + .04 - .03));
    }
    return run;
}

// The share of steps, in percent, that go the other way than the one before.
float Reversals(const std::vector<float>& path) {
    int turned = 0, all = 0;
    for (std::size_t i = 2; i < path.size(); ++i, ++all) turned += (path[i] - path[i - 1]) * (path[i - 1] - path[i - 2]) < -1e-7f;
    return 100.f * turned / all;
}

}  // namespace

int main() {
    const auto lens = *RecordLens(Eye());
    const float width = lens.right - lens.left, height = lens.up - lens.down;
    Check(std::abs(width / height - 16.f / 9) < .001f, "the lens has the shape of the window");
    Check(lens.left < -1.1f && lens.right > .67f && lens.up > 0 && lens.down < -lens.up, "it keeps most of the eye, and the horizon above the middle");
    const DrawnLook ahead{Yaw(30), Eye()};
    Check(Covers(ahead, Yaw(30 + 5.9f), lens) && Covers(ahead, Yaw(30 - 5.9f), lens), "a picture can be turned by the margin");
    Check(!Covers(ahead, Yaw(30 + 6.5f), lens) && !Covers(ahead, Yaw(30 - 6.5f), lens), "and by no more");
    Check(!Covers(ahead, Yaw(200), lens), "nor to look behind");
    Check(!RecordLens(Frustum{-.05f, .05f, -.05f, .05f}) && !RecordLens(Frustum{0, 0, 0, 0}) && !RecordLens(Frustum{std::nanf(""), 1, -1, 1}),
          "a field that is too narrow, empty or no number gives no lens");
    const auto tall = *RecordLens(FrustumFromAngles(-60 * kDegree, 60 * kDegree, -30 * kDegree, 20 * kDegree));
    Check(tall.up <= std::tan(14.01f * kDegree) && tall.down >= -std::tan(24.01f * kDegree) &&
              std::abs((tall.right - tall.left) / (tall.up - tall.down) - 16.f / 9) < .001f, "a low field gives a smaller lens inside it");

    // Where a direction of the world falls in the window must be where the lens puts it, however the picture was drawn.
    for (const float wider : {0.f, 7.f}) {
        const DrawnLook drawn{Multiply(Yaw(20), {std::sin(.03f), 0, 0, std::cos(.03f)}), Eye(wider)};
        const auto look = Yaw(23);
        const auto map = MapInto(drawn, look, lens);
        for (const float u : {.1f, .5f, .93f}) for (const float v : {.07f, .6f}) {
            const auto ray = Rotate(look, {lens.left + u * width, lens.up - v * height, -1});
            const auto own = Rotate(Conjugate(drawn.look), ray);
            const float x = (own.x / -own.z - drawn.field.left) / (drawn.field.right - drawn.field.left);
            const float y = (drawn.field.up - own.y / -own.z) / (drawn.field.up - drawn.field.down);
            const auto row = [&](int i) { return map[i][0] * u + map[i][1] * v + map[i][2]; };
            Check(std::abs(row(0) / row(2) - x) < 1e-4f && std::abs(row(1) / row(2) - y) < 1e-4f, "every place is read where the picture has that direction");
        }
    }
    const auto whole = MapWhole(16.f / 9, 16.f / 9), beside = MapWhole(4.f / 3, 16.f / 9);
    Check(whole[0][0] == 1 && whole[0][2] == 0 && whole[1][1] == 1, "a flat picture of the window's shape fills it");
    Check(std::abs(beside[0][0] - 4.f / 3) < 1e-4f && std::abs(beside[0][2] + 1.f / 6) < 1e-4f && beside[1][1] == 1, "a narrower one keeps its shape");

    // A head that turns slowly to and fro, and a guess that shakes by a degree and a half from picture to picture.
    const auto slow = [](double t) { return static_cast<float>(12 * std::sin(t * .9)); };
    const auto shake = [](int loop) { return 1.5f * static_cast<float>(std::sin(loop * 2.1) + .4 * std::sin(loop * 5.3)); };
    SteadyLook calm;
    const auto still = Play(slow, shake, 20, calm);
    float most = 0;
    for (std::size_t i = 60; i < still.shown.size(); ++i) most = std::max(most, std::abs(still.shown[i] - still.head[i]));
    std::printf("slow head: %.2f %% of the steps turn back, %.2f degrees from the head at most\n", Reversals(still.shown), most);
    Check(Reversals(still.shown) < 1.5f, "the shake of the guess does not reach the recording");
    Check(most < 1.6f, "and the camera stays with the head");
    Check(still.uncovered == 0 && calm.pulled() == 0, "with no side of a picture in the way");

    // 110 degrees a second and a stop. The guess goes on for some 80 ms.
    const auto quick = [](double t) { return static_cast<float>(t < 1 ? 0 : t < 2 ? 110 * (t - 1) : 110); };
    const auto over = [&](int loop) { const double t = loop * .034; return t > 1 && t < 2 ? 8.5f : 0.f; };
    SteadyLook fast;
    const auto turn = Play(quick, over, 4, fast);
    Check(turn.uncovered == 0, "a fast turn never shows the side of a picture");
    Check(Reversals(turn.shown) < 3 && std::abs(turn.shown.back() - 110) < .1f, "and ends where the head does");

    // A snap turn: the samples jump at once, the pictures follow three frames later. Before that, each shows what it was drawn as.
    SteadyLook snap;
    for (int i = 0; i < 30; ++i) snap.Follow(Yaw(i < 28 ? 0.f : 45.f), 10 + i * .034, 10 + i * .034, 1);
    const double now = 10 + 29 * .034 + .03;
    Check(std::abs(YawOf(snap.At(now, {Yaw(0), Eye()}, lens))) < .01f, "an old picture stays as it was drawn over a cut");
    Check(std::abs(YawOf(snap.At(now + .017, {Yaw(45), Eye()}, lens)) - 45) < .5f, "the first new one is shown at the new place at once");

    SteadyLook lost;
    Check(std::abs(YawOf(lost.At(1, {Yaw(33), Eye()}, lens)) - 33) < .01f, "with no head known a picture is shown as it was drawn");
    for (int i = 0; i < 5; ++i) lost.Follow(Yaw(33), 10 + i * .034, 10 + i * .034, 1);
    lost.Follow(Yaw(80), 10 + 5 * .034, 10 + 5 * .034, 2);
    Check(std::abs(YawOf(lost.At(10.2, {Yaw(33), Eye()}, lens)) - 33) < .01f, "a new tracking space is not joined to the old one");
    return 0;
}
