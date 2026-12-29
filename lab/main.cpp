// Runs the mod's own session in a small scene and follows a script: python tools/vrdev.py lab [script].
// Each "look" leaves two pairs of pictures: what the mod drew and what the headset would show.
#include "../tests/sim/studio.h"
#include "body.h"
#include "core/head_anchor.h"
#include "room.h"

using namespace sim;

namespace {

void Describe(const char* name, const std::optional<core::BodyArm>& arm) {
    if (!arm) {
        std::printf("  %s hand not seen\n", name);
        return;
    }
    const core::Vec3 at = arm->hand.position;
    std::printf("  %s hand %.3f %.3f %.3f\n", name, at.x, at.y, at.z);
}

}  // namespace

int wmain(int count, wchar_t** arguments) {
    if (count != 2) Fail("give the script's path");
    std::ifstream script(arguments[1]);
    if (!script) Fail("cannot open the script");
    Studio studio("ds2vr lab");
    studio.boxes = lab::Room();
    lab::BodyView body;
    studio.camera = [&body](const auto& frame, const auto& controllers, auto& boxes) {
        return body.Frame(frame, controllers, boxes);
    };

    std::string block, line;
    const auto send = [&] {
        if (!block.empty()) studio.player().Command(block);
        block.clear();
    };
    while (std::getline(script, line)) {
        if (line.starts_with("#")) continue;
        if (line.starts_with("look ")) {
            send();
            studio.Look(line.substr(5));
            const core::EyePair eyes = core::TransformEyes(body.pose().world_from_tracking, studio.player().eyes());
            const core::Vec3 head = core::HeadFromEyes(eyes).position;
            std::printf("%s: head %.3f %.3f %.3f, eyes %.1f mm apart\n", line.c_str() + 5, head.x, head.y, head.z,
                        core::EyeSeparation(eyes) * 1000);
            Describe("left", body.pose().arms[0]);
            Describe("right", body.pose().arms[1]);
        } else if (line.empty()) {
            send();
        } else {
            block += (block.empty() ? "" : "\n") + line;
        }
    }
    send();
    studio.Leave();
    return 0;
}
