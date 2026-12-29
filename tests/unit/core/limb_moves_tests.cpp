// His arms between two pictures: what is on a sleeve or a hand goes with them, and which pose a picture shows.
#include "core/limb_moves.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>

namespace {

int g_failures = 0;
void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++g_failures;
}
core::Quat Turned(core::Vec3 axis, float degrees) {
    const float half = degrees * .008726646f;
    const auto by = axis * std::sin(half);
    return {by.x, by.y, by.z, std::cos(half)};
}
core::WorldPlace At(core::Vec3 v) { return {2500.5 + v.x, -875.25 + v.y, 134.5 + v.z}; }  // as far out as the game's world goes
constexpr core::WorldPlace kEye{2500.5, -875.25, 134.5};
bool Near(core::Vec3 a, core::Vec3 b, float metres) { return core::Length(a - b) < metres; }

constexpr core::Vec3 kShoulder{.2f, 0, -.2f}, kElbow{.25f, .05f, -.48f}, kWrist{.15f, .3f, -.4f}, kKnuckles{.12f, .39f, -.37f};
core::LimbPose Arm() { return {{At(kShoulder), At(kElbow), At(kWrist), At(kKnuckles)}, {}}; }
// The forearm turns about the elbow and twists, and the hand about the wrist as well.
struct Swing {
    core::Quat forearm, hand;
    core::Vec3 went;
    core::Vec3 Forearm(core::Vec3 p) const { return kElbow + core::Rotate(forearm, p - kElbow) + went; }
    core::Vec3 Hand(core::Vec3 p) const { return Forearm(kWrist) + core::Rotate(hand, p - kWrist); }
    core::LimbPose Pose() const {
        return {{At(kShoulder + went), At(kElbow + went), At(Forearm(kWrist)), At(Hand(kKnuckles))}, {core::Quat{}, forearm, hand}};
    }
};

void Sleeves() {
    const auto turn = Turned({0, 0, 1}, 14);
    const Swing swing{turn, core::Multiply(Turned({1, 0, 0}, 25), turn), {.11f, -.02f, .01f}};
    const auto moves = core::Between(Arm(), swing.Pose(), kEye);
    Check(moves.has_value(), "an arm that swings is known");
    if (!moves) return;
    const core::Vec3 side{.03f, .02f, .02f};
    const auto middle = (kElbow + kWrist) * .5f + side, palm = (kWrist + kKnuckles) * .5f + side, sleeve = (kShoulder + kElbow) * .5f + side;
    Check(Near(core::WithLimb(*moves, middle), swing.Forearm(middle), 1e-4f), "the middle of the forearm goes with the forearm");
    Check(Near(core::WithLimb(*moves, palm), swing.Hand(palm), 1e-4f), "the palm goes with the hand");
    Check(Near(core::WithLimb(*moves, sleeve), sleeve + swing.went, 1e-4f), "the upper arm goes with the shoulder");
    const auto back = core::Between(swing.Pose(), Arm(), kEye);
    Check(back && Near(core::WithLimb(*back, core::WithLimb(*moves, middle)), middle, 2e-4f), "the way back leads to where it was");
    const auto still = core::Between(Arm(), Arm(), kEye);
    Check(still && Near(core::WithLimb(*still, palm), palm, 1e-6f), "an arm that rests stays");

    // Along a line over the wrist no two neighbours part: a border would show as a tear.
    float step = 0, least = 1;
    for (int i = 0; i < 100; ++i) {
        const auto on = [&](int n) { return kElbow + (kWrist - kElbow) * (.7f + .006f * n) + side; };
        step = std::max(step, core::Length(core::WithLimb(*moves, on(i + 1)) - core::WithLimb(*moves, on(i))) / core::Length(on(i + 1) - on(i)));
        const auto parts = core::PartsAt(*moves, on(i));
        least = std::min({least, parts[0], parts[1], parts[2]});
        if (std::abs(parts[0] + parts[1] + parts[2] - 1) > 1e-5f) least = -1;
    }
    Check(step < 1.6f && least >= 0, "from the sleeve to the hand it goes over without a step");
    Check(core::OffLimb(*moves, middle) < 0 && core::OffLimb(*moves, palm) < 0, "a point of the sleeve and one of the palm are on the arm");
    Check(core::OffLimb(*moves, middle + core::Vec3{0, 0, -.2f}) > .05f, "the ground 20 cm under it is not");
}

void Doubt() {
    const Swing swing{Turned({0, 0, 1}, 14), Turned({0, 0, 1}, 14), {}};
    auto longer = swing.Pose();
    longer.joints[1] = At(kElbow + core::Vec3{0, 0, .1f});
    Check(!core::Between(Arm(), longer, kEye), "a bone of another length is no arm that moved");
    Check(!core::Between(Arm(), Swing{{}, Turned({0, 1, 0}, 130), {}}.Pose(), kEye), "a hand that turned over to the other side is not followed");
    auto lost = swing.Pose();
    lost.joints[2][1] = std::numeric_limits<double>::quiet_NaN();
    Check(!core::Between(Arm(), lost, kEye) && !core::Between(lost, Arm(), kEye), "a place that is no number is none");
    lost = swing.Pose(), lost.turns[1] = {0, 0, 0, 0};
    Check(!core::Between(Arm(), lost, kEye), "a turn that is none is none");
}

void Pictures() {
    core::LimbBook book;
    const auto pose = [](float x) { core::LimbPose arm; arm.joints[2] = {x, .5, 1.25}; return core::LimbsPosed{arm, {}}; };
    const auto at = [](float y) { return core::BodyPlace{{2500, .5 * y, 100}, Turned({0, 0, 1}, 90)}; };  // ahead in the model is west in the world
    const auto is = [&](std::uint32_t serial, core::LimbTie tie, double x, double y) {  // the body goes half a metre in each update
        const auto limbs = book.Of(serial, tie);
        return limbs[0] && std::hypot(limbs[0]->joints[2][0] - x, limbs[0]->joints[2][1] - y, limbs[0]->joints[2][2] - 101.25) < 1e-4;
    };
    const auto none = [&](std::uint32_t serial, core::LimbTie tie) { return !book.Of(serial, tie)[0]; };
    book.Numbered(7, 1);
    Check(none(7, {0, 0}), "before the body was posed no picture shows it");
    book.Posed(1.00, pose(.25f), at(10)), book.Numbered(6, 1.01), book.Posed(1.03, pose(.5f), at(11)), book.Numbered(8, 1.04);
    book.Posed(1.06, pose(.75f), at(12)), book.Numbered(9, 1.07);
    Check(is(8, {0, 0}, 2499.5, 6) && is(9, {0, 0}, 2499.5, 6.75), "a picture keeps the pose that was the newest as it began");
    Check(is(9, {1, 1}, 2499.5, 6) && is(9, {2, 2}, 2499.5, 5.25), "a pose from before that one");
    Check(is(9, {1, 0}, 2499.5, 6.5), "the arms of one update on the body of the next");
    Check(none(8, {2, 2}) && none(7, {0, 0}) && none(10, {0, 0}) && none(8 + 16, {0, 0}) && none(0, {0, 0}) && !book.Of(8, {0, 0})[1], "what nobody knows is none");
    book.Numbered(10, 1.5);
    Check(none(10, {0, 0}) && book.uneven() == 1, "a body that is not posed any more leaves no arm behind, and the picture counts as uneven");
    book.Posed(1.6, {}, at(12)), book.Numbered(11, 1.61);
    Check(none(11, {0, 0}), "an update without his hands leaves none either");
    book.Posed(1.62, pose(.1f), at(12)), book.Posed(1.63, pose(.2f), at(12)), book.Numbered(12, 1.64), book.Numbered(13, 1.65), book.Posed(1.66, pose(.3f), at(12)), book.Numbered(14, 1.67);
    Check(none(12, {0, 0}) && none(13, {0, 0}) && is(14, {0, 0}, 2499.5, 6.3) && book.uneven() == 3, "two updates for one picture, or none, leave nothing for it, and the next one is known again");
    for (int i = 0; i < 40; ++i) book.Posed(1.68 + .001 * i, pose(1), at(20));
    Check(none(9, {0, 0}) && none(14, {0, 0}), "a pose that was written over is none, not another one");
}

// What was not seen all the way is no way, also when no picture fell into the gap.
void Interrupted() {
    const auto known = [](auto between, unsigned holds) {
        core::LimbBook book;
        const auto put = [&](double seconds, core::LimbsPosed limbs, core::BodyPlace body, unsigned hold) { book.Posed(seconds, std::move(limbs), body, {hold, 0}); };
        const core::LimbsPosed arms{Arm(), Arm()};
        put(1, arms, {}, 0), book.Numbered(1, 1), put(1.03, arms, {}, 0), book.Numbered(2, 1.03);
        between(put, arms), book.Numbered(3, 1.09), put(1.1, arms, {}, holds), book.Numbered(4, 1.1), put(1.11, arms, {}, holds), book.Numbered(5, 1.11);
        const auto a = book.Of(2, {0, 0}), b = book.Of(4, {0, 0}), c = book.Of(5, {0, 0});
        const auto way = [&](std::size_t side) { return a[side] && b[side] && core::Between(*a[side], *b[side], kEye).has_value(); };
        return std::array{way(0), way(1), b[0] && c[0] && core::Between(*b[0], *c[0], kEye).has_value()};
    };
    using Got = std::array<bool, 3>;
    Check(known([](auto&, auto&) {}, 0) == Got{true, true, true}, "without a break the way is known");
    Check(known([](auto& put, auto& arms) { put(1.06, core::LimbsPosed{std::nullopt, arms[1]}, {}, 0); }, 0) == Got{false, true, true}, "a hand that was lost for one update starts anew, the other one goes on");
    Check(known([](auto&, auto&) {}, 1) == Got{false, true, true}, "a hand that took hold of something starts anew");
    Check(known([](auto& put, auto& arms) { put(1.06, arms, {{40, 0, 0}, {}}, 0); }, 0) == Got{false, false, true}, "a player who was set elsewhere starts anew");
    Check(known([](auto& put, auto& arms) { put(1.06, arms, {{}, Turned({0, 0, 1}, 90)}, 0); }, 0) == Got{false, false, true}, "and one who was turned round");
}

void Ties() {
    // A hand that swings before the ground: the choice that fits has the skin always as far before the wrist, the others beside it or not at all.
    const auto gaps = [](int i, std::size_t right) {
        core::WristGaps out;
        for (std::size_t n = 0; n < out.size(); ++n) out[n] = n == right ? .03f + .01f * (i % 2) : .035f + .05f * std::sin(static_cast<float>(i + 3 * n)) - (i % 5 ? 0 : 1.2f);
        return out;
    };
    core::LimbTies ties;
    for (int i = 0; i < 100; ++i) ties.Seen(gaps(i, 2), .01f);
    Check(!ties.Best() && !ties.seen(), "a hand that rests tells nothing");
    for (int i = 0; i < core::LimbTies::kEnough - 1; ++i) ties.Seen(gaps(i, 2), .05f);
    Check(!ties.Best(), "a few pictures are not enough");
    for (int i = 0; i < 60; ++i) ties.Seen(gaps(i, 2), .05f);
    Check(ties.Best() == 2 && ties.worst() < .01f && ties.off()[2] < .01f && ties.off()[1] > .03f, "the choice that fits is found");
    for (int i = 0; i < 200; ++i) ties.Seen(gaps(i, 4), .05f);
    Check(ties.Best() == 4, "and found again if it changes");
    auto lost = gaps(1, 0);
    lost[3] = std::numeric_limits<float>::quiet_NaN();
    const int seen = ties.seen();
    ties.Seen(lost, .05f);
    Check(ties.seen() == seen, "a wrist outside of the picture tells nothing");
    core::LimbTies wrong;
    for (int i = 0; i < 100; ++i) wrong.Seen(gaps(i, 99), .05f);
    Check(!wrong.Best(), "where none fits nobody is trusted");
}

}  // namespace

int main() {
    Sleeves();
    Doubt();
    Pictures();
    Interrupted();
    Ties();
    std::printf(g_failures ? "limb moves: %d checks failed\n" : "limb moves: all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
