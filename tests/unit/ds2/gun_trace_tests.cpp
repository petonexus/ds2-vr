#include "ds2/gun_trace.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

namespace {
void Check(bool value, const char* why) {
    if (value) return;
    std::fprintf(stderr, "gun trace: %s\n", why);
    std::exit(1);
}
}  // namespace

int main() {
    using namespace ds2;
    GunTrace trace;
    const decima::Gun gun{77, 4, 47};
    const decima::Reticle owner{0, 1, std::array<double, 3>{17, 19, 23}, gun};
    const decima::BodyFrame body{{100, 200, 300}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};
    const decima::Bullet bullet{{96, 201.25, 303}, {-200, 0, 0}};
    const GunGrip arm{990, gun, {{}, {1, 2, 3}}, true};
    const SightView shown{990, 314, {}, {0, 0, -15}};
    const auto has = [&](const char* part) { return trace.Read(1011).find(part) != std::string::npos; };
    trace.Submitted(shown);
    trace.Fired(1000, 1, arm, body, owner, bullet);
    Check(!trace.Active(1000) && !has("\"number\": 1"), "nothing captured on ordinary gameplay");
    trace.Start(950);
    trace.Fired(1000, 2, arm, body, owner, bullet);
    Check(trace.Active(1000) && has("\"number\": 2") && has("\"supported\": true") && has("\"id\": 47"),
          "opt-in records the real gun at the projectile, including support");
    Check(has("\"start_grip\": [0.25,2,0]") && has("\"velocity_grip\": [0,200,0]"),
          "subtract world doubles before changing axes and subtracting the grip");
    Check(has("\"sight\": null") && !has("\"serial\": 314"), "a shot alone cannot prove the marker was shown");
    auto earlier = shown;
    earlier.tick = 989;
    trace.Submitted(earlier);
    Check(has("\"sight\": null"), "a nearby tick must not be guessed");
    trace.Submitted(shown);
    Check(has("\"serial\": 314") && !has("\"sight\": null"), "the real receipt can arrive after the projectile");
    Check(has("\"muzzle\": null"), "legacy directions cannot count as observations of the native muzzle");
    trace.Fired(1001, 3, arm, body, owner, bullet);
    Check(has("\"number\": 3") && !has("\"sight\": null"), "a receipt already submitted can serve another projectile");
    trace.Submitted(shown);
    Check(!has("\"sight\": null"), "a duplicate notification for the same serial is harmless");
    auto twin = shown;
    twin.serial++;
    trace.Submitted(twin);
    Check(!has("\"serial\": 314") && !has("\"serial\": 315"), "two distinct frames at the same tick are ambiguous");
    trace.Start(950);
    auto wrong = arm;
    wrong.gun.weapon = 78;
    trace.Fired(1003, 4, wrong, body, owner, bullet);
    trace.Fired(1091, 5, arm, body, owner, bullet);
    auto bad = arm;
    bad.model.orientation.x = std::numeric_limits<float>::infinity();
    trace.Fired(1005, 6, bad, body, owner, bullet);
    Check(has("\"records\": []") && has("\"rejected\": 3"), "a replacement gun, stale arm or corrupt grip cannot be compared");
    trace.Fired(1006, 7, arm, body, owner, bullet);
    Check(has("\"number\": 7") && has("\"sight\": null"), "a new trace cannot inherit an old receipt");
    Check(!trace.Active(60950), "collection expires automatically");
    trace.Start(960);
    auto live = shown;
    live.muzzle = MuzzleReading{970, 980, gun.id, true, {{0, -.5f, 0}, {0, -1, 0}}, 990};
    trace.Submitted(live);
    trace.Fired(1006, 8, arm, body, owner, bullet);
    Check(has("\"muzzle\": {\"input\": 970, \"sampled\": 980, \"id\": 47, \"supported\": true") &&
          has("\"used\": 990") && has("\"origin\": [0,-0.5,0]") && has("\"axis\": [0,-1,0]"),
          "preserve the specific barrel that produced this marker");
    trace.Stop();
    Check(!trace.Active(1011) && has("\"records\": []"), "stopping clears the measurements");
    return 0;
}
