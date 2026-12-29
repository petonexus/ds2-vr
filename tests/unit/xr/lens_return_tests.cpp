#include "body_fixture.h"

namespace {

void BoardLensChanges() {
    enum Case { Moving, Menu, Lost, Recenter, Different, Dismount, Rejected, Stale };
    for (Case event : {Moving, Menu, Lost, Recenter, Different, Dismount, Rejected, Stale}) {
        Game game;
        game.first_person = true;
        game.vehicle = true;
        bool expired = false, change = true;
        int renewals = 0;
        xr::BodyFeed feed([&](const std::string& request) {
            if (expired && request.starts_with("head sample")) {
                expired = false;
                return std::string(R"({"ok": false, "expired": true, "camera_pending": true, "board_camera": true})");
            }
            if (request == "head") {
                if (change) return std::string(R"({"ok": true, "id": 6, "camera_pending": true, "board_camera": true})");
                if (event == Different) return std::string(R"({"ok": true, "id": 8, "same_camera": true, "board_camera": true})");
                if (event == Dismount) return std::string(R"({"ok": true, "id": 6, "same_camera": true})");
                return std::string(R"({"ok": true, "id": 6, "same_camera": true, "board_camera": true})");
            }
            if (request.starts_with("head retry 6 ")) {
                ++renewals;
                if (event == Rejected) return std::string(R"({"ok": false, "id": 6})");
                return std::string(R"({"ok": true, "id": 9})");
            }
            return game.Reply(request);
        });
        xr::ControllerFrame controls;
        controls.focused = true;
        std::string why;
        Check(feed.Begin(1000, 6000, why, true) && feed.Send(Frame(1000), controls), "start on a boarded camera");
        game.requests.clear();
        expired = true;
        Check(!feed.Send(Frame(1100), controls) && !feed.head_taken(), "no stale board head during a lens change");
        Check(!feed.Send(Frame(1150), controls) && !feed.head_taken(), "wait through intermediate projection changes");
        change = false;
        const std::uint64_t now = event == Stale ? 1500 : 1240;
        auto settled = Frame(now);
        if (event == Recenter) ++settled.view_epoch;
        if (event == Menu) feed.OnMenu(core::MenuStick::List);
        if (event == Lost) settled.view_flags = 0;
        feed.Send(settled, controls);
        feed.OnMenu(core::MenuStick::Analog);
        const bool tracked = feed.Send(Frame(now + 15), controls);
        if (event == Moving) {
            Check(tracked && renewals == 1, "a confirmed board lens settling in 140 ms does not become a two-second menu");
        } else {
            Check(!tracked && !feed.head_taken() && renewals == (event == Rejected ? 1 : 0),
                  "a changed board, owner, reference space, menu, refusal or timeout must abandon the retry");
        }
        for (const auto& r : game.requests)
            Check(r != "viewpoint on" && !r.starts_with("head begin"), "rechecking a board never forces first person");
    }
}

void LensBetweenProducerAndConsumer() {
    // The XR thread can submit a new sample after the old lens was rejected but
    // before the game has published the next matching single view.
    enum Case { Delayed, StillOld, Menu, Lost, Recenter, Different, Refused, Expired, Panel, Page };
    for (Case event : {Delayed, StillOld, Menu, Lost, Recenter, Different, Refused, Expired, Panel, Page}) {
        Game game;
        game.first_person = true;
        bool lose = false, ready = false;
        int begins = 0;
        xr::BodyFeed feed([&](const std::string& request) {
            if (request.starts_with("head begin")) ++begins;
            if (lose && request.starts_with("head sample")) {
                lose = false;
                return std::string(R"({"ok": false, "expired": true, "camera_pending": true})");
            }
            if (request == "head") {
                if (!ready || event == StillOld) return std::string(R"({"ok": true, "id": 6, "camera_pending": true})");
                if (event == Different) return std::string(R"({"ok": true, "id": 7, "same_camera": true})");
                if (event == Refused) return std::string(R"({"ok": true, "id": 6})");
                return std::string(R"({"ok": true, "id": 6, "same_camera": true})");
            }
            return game.Reply(request);
        });
        xr::ControllerFrame controls;
        controls.focused = true;
        std::string why;
        Check(feed.Begin(1000, 5000, why, true) && feed.Send(Frame(1000), controls), "initial tracked camera");
        game.requests.clear();
        lose = true;
        Check(!feed.Send(Frame(1100), controls) && !feed.head_taken(), "an unconfirmed camera owns no head");
        Check(!feed.Send(Frame(1110), controls) && !feed.head_taken(), "do not trust a producer before the consumer");
        ready = true;
        auto after = Frame(event == Expired ? 1240 : 1120);
        if (event == Lost) after.view_flags = 0;
        if (event == Recenter) ++after.view_epoch;
        if (event == Menu) controls.input.left.active = controls.input.left.menu = true;
        if (event == Page) feed.OnMenu(core::MenuStick::List);
        feed.Hold(event == Panel);
        feed.Send(after, controls);
        feed.Hold(false);
        feed.OnMenu(core::MenuStick::Analog);
        controls.input.left.menu = false;
        const bool tracked = feed.Send(Frame(event == Expired ? 1250 : 1130), controls);
        if (event == Delayed) {
            Check(tracked && begins == 2, "retake the same verified lens next frame instead of treating it as a two-second menu");
        } else {
            Check(!tracked && !feed.head_taken() && begins == 1, "do not reclaim a camera after interruption or a changed owner");
        }
        Check(std::find(game.requests.begin(), game.requests.end(), "viewpoint on") == game.requests.end(),
              "a delayed lens check cannot switch the game into first person");
    }
}

void WaitForTheNativeLens() {
    // A native map has already closed. The first 300 ms have elapsed, but
    // the renderer is still interpolating its own lens between two frames.
    for (int event = 0; event < 5; ++event) {
        Game game;
        bool changing = true;
        unsigned begin = 0;
        xr::BodyFeed feed([&](const std::string& request) {
            if (request.starts_with("head begin")) ++begin;
            if (request == "head")
                return std::string(changing ? R"({"ok": true, "lens_changing": true})" : R"({"ok": true})");
            return game.Reply(request);
        });
        xr::ControllerFrame hands;
        hands.focused = true;
        std::string why;
        Check(feed.Begin(1000, 5000, why, true), "begin with the camera released");
        feed.Return(1000);
        Check(!feed.Send(Frame(1000), hands) && !feed.Send(Frame(1299), hands), "usual native blend");
        game.requests.clear();
        Check(!feed.Send(Frame(1300), hands) && begin == 0, "no stale lease while a single-view projection still moves");
        if (event == 2) feed.OnMenu(core::MenuStick::Other);
        if (event == 3) hands.input.left.menu = hands.input.left.active = true;
        if (event == 4) feed.Hold(true);
        changing = event == 1;
        if (event == 0) {
            Check(feed.Send(Frame(1350), hands) && begin == 1, "settling does not cost a two-second retry");
        } else if (event == 1) {
            for (const auto t : {1350, 1400})
                Check(!feed.Send(Frame(t), hands) && !begin, "short bounded grace for a settling lens");
            Check(feed.Send(Frame(1450), hands) && begin == 1, "dynamic zoom returns to the normal verified path");
        } else {
            Check(!feed.Send(Frame(1350), hands) && !begin, "navigation owns the controls during the extension");
            for (const auto& request : game.requests)
                Check(request != "viewpoint on", "the grace period cannot turn the camera on again");
        }
    }
}

void NativePageDuringBlend() {
    Game game;
    xr::BodyFeed feed(game.Ask());
    xr::ControllerFrame controls;
    controls.focused = true;
    std::string why;
    Check(feed.Begin(1000, 5000, why, true) && !feed.Send(Frame(1000), controls), "start the camera transition");
    game.requests.clear();
    // A page can take the stick before the asynchronous camera release finishes.
    feed.OnMenu(core::MenuStick::List);
    for (int t : {1300, 1560, 1800})
        Check(!feed.Send(Frame(t), controls) && !feed.head_taken(), "the page owns the camera during the transition");
    for (const auto& r : game.requests)
        Check(r != "viewpoint on" && !r.starts_with("head begin"), "no camera requests inside a page");
    feed.OnMenu(core::MenuStick::Analog);
    feed.Return(1820);
    Check(!feed.Send(Frame(1820), controls) && !feed.Send(Frame(2119), controls) && feed.Send(Frame(2120), controls),
          "a known return starts a fresh blend immediately");
}

}  // namespace

int main() {
    BoardLensChanges();
    WaitForTheNativeLens();
    NativePageDuringBlend();
    LensBetweenProducerAndConsumer();
}
