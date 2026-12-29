// The producer advances between placing the bearing and drawing the arrow. They must use the same view.
#include "ds2/goal_sign.h"
#include "ds2/steering.h"
#include "ds2/view_probe.h"
#include "../xr/body_fixture.h"

#include <chrono>
#include <thread>

namespace {
unsigned cameras = 0;
bool east = false;
}  // namespace

namespace ds2 {

const void* PlayerEntity() { return &cameras; }
std::optional<decima::BodyFrame> PlayerBody() { return decima::BodyFrame{}; }

std::optional<views::Construction> MainCamera(std::uint64_t) {
    ++cameras;
    views::Construction sample{};
    sample.neutral = east ? decima::ViewFrustum{{}, {0,-1,0}, {1,0,0}, {0,0,1}}
                          : decima::ViewFrustum{{}, {1,0,0}, {0,1,0}, {0,0,1}};
    return sample;
}

}  // namespace ds2

// One task due north. The real coordinate maths and memory reader have their own mission_marker test.
namespace decima {

std::optional<MissionOrderTables> ResolveMissionOrderTables() noexcept { return MissionOrderTables{}; }
std::uint64_t CurrentMission(const MissionOrderTables&) { return 7; }
std::optional<MarkTables> ResolveMarkTables() noexcept { return MarkTables{}; }
MissionMarks ReadMissionMarks(const MarkTables&, std::uint64_t key) {
    return key == 7 ? MissionMarks{MarkState::Ready, 1, {{{0, 100, 0}, 0, 3, 0, -1}}} : MissionMarks{};
}
std::optional<MissionMark> FirstTaskMark(const MissionMarks& marks, const std::array<double, 3>&) {
    return marks.mine.front();
}
float MetresTo(const MissionMark&, const std::array<double, 3>&) { return 100.f; }
std::optional<unsigned> CompassHeading(const ViewFrustum& camera, core::Vec3) {
    return camera.axis_forward[0] ? 90u : 0u;
}
core::Vec3 FromCamera(const ViewFrustum& camera, const std::array<float, 3>&) {
    return camera.axis_forward[0] ? core::Vec3{-100, 0, 0} : core::Vec3{0, 0, -100};
}

}  // namespace decima

int main() {
    Game game;
    game.first_person = game.wheeled = true;
    game.vehicle = true;
    xr::BodyFeed body(game.Ask());
    std::string why;
    Check(body.Begin(1000, 4000, why, true), "head lease");
    xr::ControllerFrame hands;
    hands.focused = hands.input.left.active = hands.input.right.active = true;
    hands.pose.left.grip = {true, true, {{}, {-.2f, 1.2f, -.4f}}};
    hands.pose.right.grip = {true, true, {{}, {.2f, 1.2f, -.4f}}};
    body.Send(Frame(1000), hands);
    body.Send(Frame(1010), hands);
    const core::Pose head{{}, {0, 1.7f, 0}};
    ds2::RideCompass compass;
    compass.Point(ds2::RideHeading(head, body, 1010));
    Check(compass.heading() == 0u && cameras == 1, "the first view looks north");
    east = true;
    auto way = compass.Arrow(head, body, 1010, true);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!way.shown && std::chrono::steady_clock::now() < until) {
        std::this_thread::yield();
        way = compass.Arrow(head, body, 1010, true);
    }
    Check(way.shown, "the requested task arrived");
    const auto reported = [](std::uint64_t now) {
        return ds2::GoalArrowJson(now).find("\"shown\": true") != std::string::npos;
    };
    Check(!reported(1010), "an arrow that has only been calculated has not reached a layer");
    Check(!compass.Submitted(1010, true) && !reported(1010), "no slot on first use leaves the native compass available");
    compass.Drawn();
    Check(!compass.Submitted(1011, false) && !reported(1011), "an unsuccessful frame cannot confirm a compass");
    compass.Drawn();
    Check(compass.Submitted(1012, true) && reported(1012), "slot and frame together confirm the destination");
    Check(cameras == 1 && way.step == 0, "north is still ahead in this picture");
    compass.Point(ds2::RideHeading(head, body, 1020));
    way = compass.Arrow(head, body, 1020, true);
    Check(cameras == 2 && compass.heading() == 90u && way.step == 54, "the next picture turns the heading and arrow together");
    Check(compass.Submitted(1020, true) && !reported(1020), "one dropped slot does not toggle the native dial or report stale pixels");
    Check(!compass.Submitted(1112, true), "a prolonged overlay failure gives the driver the native compass");
    compass.Drawn();
    Check(compass.Submitted(1120, true) && reported(1120), "the first successful layer takes over again");
    compass.Point(std::nullopt);
    Check(!compass.heading() && !reported(1120), "release clears the reported arrow immediately");
    compass.Point(ds2::RideHeading(head, body, 1121));
    Check(!compass.Submitted(1121, true) && !reported(1121), "a fresh hold does not inherit the last layer");
    Check(!compass.Arrow(head, body, 1121, false).shown, "the bearing works with goals off");
    compass.Drawn();
    Check(compass.Submitted(1122, true) && !reported(1122), "a bearing alone still replaces the native compass");
}
