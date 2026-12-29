// The head that a picture is drawn with against the head that sees it, eight pulses of 90 Hz after the time it was asked for.
#include "xr/head_lead.h"

#include "body_fixture.h"

#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

namespace {

constexpr XrTime kPulse = 11'111'111, kStart = 1'000'000'000;
constexpr float kRad = .01745329252f;

core::Quat About(core::Vec3 axis, float degrees) {
    const float half = degrees * kRad / 2, s = std::sin(half) / core::Length(axis);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

// Degrees from one look to the other.
float Apart(core::Quat a, core::Quat b) {
    const auto q = core::Multiply(core::Conjugate(a), b);
    return 2 * std::atan2(std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z), std::abs(q.w)) / kRad;
}

std::array<XrView, 2> Eyes(core::Quat head, core::Vec3 middle = {.1f, 1.7f, -.2f}) {
    std::array<XrView, 2> views{{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}};
    for (const auto eye : {0, 1}) {
        const auto at = middle + core::Rotate(head, {eye ? .031f : -.031f, 0, 0});
        views[eye].pose = {{head.x, head.y, head.z, head.w}, {at.x, at.y, at.z}};
    }
    return views;
}

using Look = std::function<core::Quat(float)>;  // of the head at this second

// The widest gap between a picture and the head that sees it, over two seconds of these loops, with the lead or without.
float Behind(const Look& look, const std::vector<int>& loops, bool lead) {
    xr::HeadLead ahead;
    float widest = 0;
    XrTime now = kStart;
    for (std::size_t i = 0; now < kStart + 2'000'000'000; ++i) {
        const auto second = [](XrTime at) { return static_cast<float>(at - kStart) * 1e-9f; };
        const auto views = Eyes(look(second(now)));
        ahead.Follow(views, now, 1, true);
        const auto drawn = lead ? xr::ToCore(ahead.Eyes(views)[0]) : xr::ToCore(views[0].pose);
        if (i > 1) widest = std::max(widest, Apart(drawn.orientation, look(second(now + 8 * kPulse))));
        now += loops[i % loops.size()] * kPulse;
    }
    return widest;
}

void ASteadyTurnIsCaughtUp() {
    for (const core::Vec3 axis : {core::Vec3{0, 1, 0}, core::Vec3{1, 0, 0}, core::Vec3{.2f, 1, -.3f}}) for (const float speed : {70.f, -100.f, 200.f}) {
        const Look turn = [&](float t) { return core::Multiply(About(axis, speed * t), About({1, 0, 0}, -20)); };
        const float now = Behind(turn, {3}, false), then = Behind(turn, {3}, true);
        Check(std::abs(now - std::abs(speed) * .0889f) < .1f, "without the lead a picture lies eight pulses behind the head");
        Check(then < std::abs(speed) * .012f + .02f, "with it one pulse is left");
        Check(Behind(turn, {3, 3, 4, 3, 2, 3}, true) < std::abs(speed) * .02f + .02f, "also when the loops are uneven");
        Check(Behind(turn, {6}, true) < std::abs(speed) * .012f + .02f, "and when a full card halves their number");
    }
}

// A look aside and back, as a head does it: it speeds up and slows down all the time.
void AQuickLookGainsToo() {
    for (const float seconds : {.6f, 1.f, 2.f}) {
        const Look look = [&](float t) { return About({0, 1, 0}, 35 * std::sin(t * 6.2831853f / seconds)); };
        const float now = Behind(look, {3}, false), then = Behind(look, {3}, true);
        std::printf("35 degrees aside and back in %.1f s: %.1f degrees behind, %.1f with the lead\n", seconds, now, then);
        Check(then < now * (seconds < 1 ? .9f : .6f), "a look aside leaves less open than before");
    }
}

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_head_turns.inl"

int TurnsBack(const std::vector<core::Quat>& looks) {
    int back = 0;
    core::Vec3 before{};
    for (std::size_t i = 1; i < looks.size(); ++i) {
        const auto q = core::Multiply(core::Conjugate(looks[i - 1]), looks[i]);
        const core::Vec3 step = core::Vec3{q.x, q.y, q.z} * std::copysign(2 / kRad, q.w);
        const bool both = core::Length(step) > .03f && core::Length(before) > .03f;
        back += both && step.x * before.x + step.y * before.y + step.z * before.z < 0;
        before = step;
    }
    return back;
}

void ACalmHeadIsNotShaken() {
    xr::HeadLead lead;
    std::vector<core::Quat> head, drawn;
    XrTime now = kStart;
    for (const auto turn : kCalm) {
        const float size = core::Length(turn);
        const auto views = Eyes(size > 0 ? About(turn, size) : core::Quat{0, 0, 0, 1});
        lead.Follow(views, now += 3 * kPulse, 1, true);
        head.push_back(xr::ToCore(views[0].pose).orientation), drawn.push_back(xr::ToCore(lead.Eyes(views)[0]).orientation);
    }
    std::printf("his calm head turns back in %d of 59 steps, the drawn one in %d\n", TurnsBack(head), TurnsBack(drawn));
    Check(TurnsBack(drawn) <= TurnsBack(head) + 2, "the picture of a calm head does not shake");
}
#endif

void TheEyesStayInTheirPlace() {
    xr::HeadLead lead;
    lead.Follow(Eyes(About({0, 1, 0}, -5)), kStart - 3 * kPulse, 1, true);
    lead.Follow(Eyes(About({0, 1, 0}, 0)), kStart, 1, true);
    const auto views = Eyes(About({0, 1, 0}, 5));
    lead.Follow(views, kStart + 3 * kPulse, 1, true);
    const auto ahead = lead.Eyes(views);
    const auto left = xr::ToCore(ahead[0]), right = xr::ToCore(ahead[1]);
    const auto middle = (left.position + right.position) * .5f;
    Check(core::Length(middle - core::Vec3{.1f, 1.7f, -.2f}) < 1e-5f, "the middle between the eyes is not guessed");
    Check(std::abs(core::Length(right.position - left.position) - .062f) < 1e-5f, "they keep their distance");
    Check(core::Length(core::Rotate(left.orientation, {.062f, 0, 0}) - (right.position - left.position)) < 1e-5f, "side by side in the new look");
    Check(std::abs(Apart(xr::ToCore(views[0].pose).orientation, left.orientation) - 5 * 7 / 3.f) < .05f, "seven pulses ahead");
}

// Whatever breaks the row of looks leaves the head as the headset gave it, bit for bit.
void ABreakGuessesNothing() {
    const auto same = [](const xr::HeadLead& lead, const std::array<XrView, 2>& views) {
        const auto eyes = lead.Eyes(views);
        return !std::memcmp(&eyes[0], &views[0].pose, sizeof(XrPosef)) && !std::memcmp(&eyes[1], &views[1].pose, sizeof(XrPosef));
    };
    const auto a = Eyes(About({0, 1, 0}, 0)), b = Eyes(About({0, 1, 0}, 4)), far_off = Eyes(About({0, 1, 0}, 40));
    const auto begun = [&] { xr::HeadLead lead; lead.Follow(a, kStart, 1, true); return lead; };
    auto lead = begun();
    Check(same(lead, a), "the first look has no speed");
    lead.Follow(b, kStart + 3 * kPulse, 1, true);
    Check(!same(lead, b), "the second one has");
    lead.Follow(b, kStart + 6 * kPulse, 1, true);
    Check(same(lead, b), "a head that stopped is not carried on");
    lead = begun(), lead.Follow(b, kStart + 3 * kPulse, 2, true);
    Check(same(lead, b), "a new space");
    lead = begun(), lead.Follow(b, kStart + 3 * kPulse, 1, false);
    Check(same(lead, b), "lost tracking");
    lead.Follow(far_off, kStart + 6 * kPulse, 1, true);
    Check(same(lead, far_off), "and the first look after it");
    lead = begun(), lead.Follow(b, kStart + 12 * kPulse, 1, true);
    Check(same(lead, b), "a stall");
    lead = begun(), lead.Follow(b, kStart, 1, true);
    Check(same(lead, b), "the same time twice");
    lead = begun(), lead.Follow(far_off, kStart + 3 * kPulse, 1, true);
    Check(same(lead, far_off), "a jump of the tracking");
    lead = begun(), lead.Follow(Eyes(About({0, 1, 0}, 19)), kStart + 3 * kPulse, 1, true);
    Check(Apart(About({0, 1, 0}, 19), xr::ToCore(lead.Eyes(Eyes(About({0, 1, 0}, 19)))[0]).orientation) < 20.1f, "never more than twenty degrees");
}

std::vector<float> Numbers(const std::string& request) {
    std::istringstream in(request);
    std::string word;
    in >> word >> word;
    std::vector<float> out;
    for (float number; in >> number;) out.push_back(number);
    return out;
}

// The camera takes the look ahead. What the hands and the body are measured from stays the head as it is.
void OnlyTheCameraLooksAhead() {
    const auto run = [](bool ahead) {
        Game game;
        game.first_person = true;
        xr::BodyFeed feed(game.Ask());
        std::string why;
        Check(feed.Begin(100, 100'000, why), "begins");
        xr::ControllerFrame pad;
        pad.focused = true;
        for (auto* hand : {&pad.pose.left.grip, &pad.pose.right.grip}) hand->valid = hand->tracked = true, hand->pose.position = {.2f, 1.2f, -.3f};
        for (std::uint64_t tick = 110; tick < 1500; tick += 10) {
            auto frame = Frame(tick);
            frame.display_time = static_cast<XrTime>(tick) * 1'000'000;
            if (ahead) {
                const auto eyes = Eyes(About({0, 1, 0}, 9), {0, 1.7f, 0});
                frame.ahead = {eyes[0].pose, eyes[1].pose};
            }
            feed.Send(frame, pad);
        }
        return std::array{Sent(game, "head"), Sent(game, "arms")};
    };
    const auto before = run(false), after = run(true);
    Check(!before[0].empty() && !before[1].empty(), "both samples went out");
    Check(before[1] == after[1], "the arms' sample is the same, the head in it too");
    const auto a = Numbers(before[0]), b = Numbers(after[0]);
    Check(a.size() == b.size() && a.size() >= 10, "the same request");
    // id, time, serial, then the turn as x y z w and the place
    Check(std::abs(a[4]) < 1e-5f && std::abs(b[4] - std::sin(4.5f * kRad)) < 1e-4f, "the camera is turned by the nine degrees");
    for (std::size_t i = 7; i < a.size(); ++i) Check(std::abs(a[i] - b[i]) < 1e-5f, "and stands where it stood");
}

}  // namespace

int main() {
    ASteadyTurnIsCaughtUp();
    AQuickLookGainsToo();
#ifdef DS2VR_WITH_REPLAYS
    ACalmHeadIsNotShaken();
#endif
    TheEyesStayInTheirPlace();
    ABreakGuessesNothing();
    OnlyTheCameraLooksAhead();
}
