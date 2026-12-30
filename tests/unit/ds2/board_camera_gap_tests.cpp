// A gap in the observed board visits does not tell us the age of the native first-person context.
#include "ds2/head_pulse.h"
#include "ds2/main_view_watch.h"
#include "ds2/steering.h"
#include "../xr/body_fixture.h"

namespace {

enum class Case { Fresh, Expired, LostRoute, Menu };

void Ramp(Case test) {
    Game game;
    game.first_person = true;
    game.vehicle = true;
    game.firearm = R"(, "board": true)";
    ds2::HeadPulse head;
    int rider{};
    ds2::BoardVisit visit{&rider, 1000, 8};
    std::uint64_t now = 1000;
    xr::BodyFeed feed([&](const std::string& command) -> std::string {
        Check(!command.starts_with("head retry "), "never retry the previous board visit");
        if (command.starts_with("head begin ")) {
            const auto duration = ds2::ParseHeadDuration(command.substr(11));
            Check(duration && !head.Requested(), "only a new, bounded head request");
            head.Begin(*duration, now);
            return "{\"ok\": true, \"id\": " + std::to_string(head.id()) + "}";
        }
        if (command.starts_with("head sample ")) {
            const auto packet = ds2::ParseHeadPacket(command.substr(12));
            Check(packet.has_value(), "valid headset packet");
            const auto reply = head.Submit(*packet, now);
            Check(reply != ds2::HeadReply::Stale, "headset tracking stays current during the gap");
            return reply == ds2::HeadReply::Expired ? R"({"ok": false, "expired": true})" : R"({"ok": true})";
        }
        return game.Reply(command);
    });
    xr::ControllerFrame controls;
    controls.focused = true;
    const auto send = [&](std::uint64_t tick) { now = tick; return feed.Send(Frame(now), controls); };
    std::string why;
    Check(feed.Begin(now, 7000, why, true) && send(1000), "begin in first person");
    head.Context(77, 1000);
    Check(head.TrackedInContext(1000) && visit.Current(&rider, 1000) == 8, "tracked before the pause");
    const auto original = head.id();
    game.requests.clear();

    // Same 515 ms draw gap. Vary the last native context independently of the visit and tracked poses.
    const bool fresh = test == Case::Fresh || test == Case::LostRoute;
    if (fresh) head.Context(77, 1015);
    Check(!visit.Current(&rider, 1101) && send(1480), "board evidence lapses while the headset continues");
    visit.Observe(&rider, 1515);
    Check(visit.Current(&rider, 1515) == 9, "a distinct board visit even with the same rider");
    if (test == Case::Fresh) {
        Check(head.Ready(1515) && send(1515) && head.TrackedInContext(1515) && head.id() == original,
              "500 ms context is still valid at this check, subject to the separate route checks");
        return;
    }

    if (test == Case::LostRoute) {
        Check(head.Ready(1515), "a current context does not certify the producer route");
        ds2::MainViewWatch watch;
        if (!watch.Accept({true, 1515 - 1000, true, 0, 0})) head.Cancel("the main perspective view is unavailable");
        const auto loss = watch.Take();
        Check(loss && loss->Stale() && loss->route_age_ms == 515, "only the renderer route is stale");
    }
    Check(!head.Ready(1515) && !head.Requested() && !head.RetryCamera(original, 1515),
          "neither a stale context nor a rejected route can lend the old camera");
    Check(!send(1515) && !feed.head_taken(), "discard the expired lease on the next sample");
    head.Context(77, 1520);
    Check(!head.Ready(1520) && !send(2775) && !feed.head_taken(), "new context alone cannot revive a dead lease");
    Check(std::find(game.requests.begin(), game.requests.end(), "viewpoint on") == game.requests.end(),
          "the first 1.26 seconds are still inside the menu guard");
    const auto retry = 1515 + xr::BodyFeed::kMenuMs;
    if (test == Case::Menu) feed.OnMenu(core::MenuStick::List);
    Check(!send(retry) && !send(retry + xr::BodyFeed::kBlendMs - 1), "wait through the normal camera transition");
    if (test == Case::Menu) {
        Check(!send(retry + xr::BodyFeed::kBlendMs) && !feed.head_taken() && !head.Requested() &&
              std::find(game.requests.begin(), game.requests.end(), "viewpoint on") == game.requests.end(),
              "a real menu keeps its camera");
        return;
    }
    Check(send(retry + xr::BodyFeed::kBlendMs) && feed.head_taken() && head.id() != original && !head.Ready(now),
          "fresh lease after the full delay and blend, still waiting for the game's camera");
    head.Context(77, now);
    Check(head.TrackedInContext(now), "only the new tracked request can use the new context");
}

}  // namespace

int main() {
    for (auto test : {Case::Fresh, Case::Expired, Case::LostRoute, Case::Menu}) Ramp(test);
}
