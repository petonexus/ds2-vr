// Hand over hand on a rope, through what the controllers send and what the game's pad gets.
#include "xr/body_feed.h"

#include "fake_input.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>

namespace {

int failures = 0;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "rope pull: %s\n", why);
    ++failures;
}

struct Player {
    xr::ControllerFrame controls{};
    std::uint64_t tick = 100;
    unsigned frame_ms = 11;
    int mode = 1;                    // of the rope; below zero, he walks with no rope
    bool placed = true;              // whether the game says where he is
    bool silent = false;             // a reply that says nothing of the player
    double height = 20, along = 0;
    float across = 0, ahead = 1;     // the stick that goes along the rope
    float yaw = 0, pitch = 0;
    int left_x = 0, left_y = 0, buttons = 0;
    std::uint64_t pad_tick = 0, arm_tick = 0;
    unsigned up_frames = 0, down_frames = 0;
    xr::BodyFeed feed{[this](const std::string& request) { return Reply(request); }};

    Player() {
        controls.focused = true;
        controls.input.left = controls.input.right = {.active = true};
        controls.pose.left.grip = {true, true, {{}, {-.2f, 1.5f, -.4f}}};
        controls.pose.right.grip = {true, true, {{}, {.2f, 1.5f, -.4f}}};
        std::string why;
        Check(feed.Begin(tick, 600'000, why), "begin");
        for (int i = 0; i < 20; ++i) Step();
    }

    std::string Reply(const std::string& request) {
        if (request.find(" begin ") != std::string::npos) return R"({"ok": true, "id": 3})";
        if (request.starts_with("pad xr sample")) {
            if (pad_tick == tick) return R"({"ok": false, "stale": true})";
            pad_tick = tick;
            std::istringstream words(request);
            std::string word;
            buttons = 0;  // left out of the request at rest
            for (int i = 1; words >> word; ++i) {
                if (i == 6) left_x = std::stoi(word);
                if (i == 7) left_y = std::stoi(word);
                if (i == 10) buttons = std::stoi(word);
            }
            up_frames += left_y > 5500;
            down_frames += left_y < -5500;
            const double moved = .45 * frame_ms / 1000 * (left_y > 5500 ? 1 : left_y < -5500 ? -1 : 0);
            (mode == 0 ? along : height) += moved;
        }
        if (request.starts_with("arms sample")) {
            if (arm_tick == tick) return R"({"ok": false, "stale": true})";
            arm_tick = tick;
            if (silent) return R"({"ok": true, "near": [false, false]})";
            std::string reply = R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false)";
            if (mode >= 0) reply += R"(, "rope": true)";
            if (mode == 1 || mode == 2) reply += R"(, "rope_vertical": true)";
            if (mode >= 0 && placed) {
                char spot[160];
                std::snprintf(spot, sizeof spot, R"(, "rope_spot": [%d,%.4f,%.4f,%.4f,%.4f,%.4f])", mode, 1520.25, -340.5 + along, height, across, ahead);
                reply += spot;
            }
            return reply + "}";
        }
        return R"({"ok": true})";
    }

    void Step(bool duplicate = false) {
        if (!duplicate) tick += frame_ms;
        display += frame_ms;
        xr::StereoFrame frame{nullptr, {{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}}, static_cast<XrTime>(display * 1'000'000)};
        for (std::size_t i = 0; i < 2; ++i)
            frame.views[i].pose = {{std::cos(yaw / 2) * std::sin(pitch / 2), std::sin(yaw / 2) * std::cos(pitch / 2),
                                    -std::sin(yaw / 2) * std::sin(pitch / 2), std::cos(yaw / 2) * std::cos(pitch / 2)}, {i ? .03f : -.03f, 1.7f, 0}};
        frame.view_flags = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT |
                           XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
        frame.view_tick = tick;
        frame.view_serial = display;
        feed.Send(frame, controls);
    }
    std::uint64_t display = 1000;

    void Wait(int ms) { for (int at = 0; at < ms; at += static_cast<int>(frame_ms)) Step(); }
    float& Y(xr::Hand hand) { return controls.pose[hand].grip.pose.position.y; }
    void Take(xr::Hand hand, float y) {
        controls.input[hand].squeeze = 0;
        Y(hand) = y;
        Wait(60);
        controls.input[hand].squeeze = 1;
        Wait(60);
    }
    void Pull(xr::Hand hand, float metres, float speed = .6f) {
        const float from = Y(hand);
        const int frames = static_cast<int>(1000 * metres / speed / static_cast<float>(frame_ms));
        for (int i = 1; i <= frames; ++i) {
            Y(hand) = from - metres * static_cast<float>(i) / static_cast<float>(frames);
            Step();
        }
    }
};

constexpr auto L = xr::Hand::Left, R = xr::Hand::Right;
xr::Hand Other(xr::Hand hand) { return hand == L ? R : L; }

void HandOverHand() {
    for (const unsigned ms : {8u, 11u, 14u, 17u, 33u}) {
        for (const auto first : {L, R}) {
            for (const int mode : {1, 2, 0}) {
                Player p;
                p.frame_ms = ms;
                p.mode = mode;
                auto hand = first;
                const double from = p.height + p.along;
                for (int i = 0; i < 4; ++i, hand = Other(hand)) {
                    p.Take(hand, 1.5f);
                    p.controls.input[Other(hand)].squeeze = 0;
                    p.Pull(hand, .25f);
                    p.Wait(500);
                }
                p.Wait(500);  // the last step goes on a little after the arm
                const double climbed = p.height + p.along - from;
                // Up a wall the game makes the last 10 cm of a step by itself, which this one does not.
                const double least = mode == 1 ? 4 * .29 : 4 * .37;
                if (!(climbed > least && climbed < 1.75))
                    std::fprintf(stderr, "%u ms, first %d, mode %d: %.3f m\n", ms, static_cast<int>(first), mode, climbed);
                Check(climbed > least && climbed < 1.75, "four pulls of 25 cm are four steps");
                Check(!p.left_y && !p.down_frames, "and he hangs at the end");
                Check(!(p.buttons & (core::kPadA | core::kPadB | core::kPadX | core::kPadY)), "with no button pressed");
            }
        }
    }
}

void AlongTheRope() {
    // Looking 40 degrees aside on a slope: the stick goes where the body faces, not where he looks.
    Player p;
    p.mode = 0;
    p.across = -.6428f;
    p.ahead = .7660f;
    p.yaw = -.698f;
    p.Take(R, 1.5f);
    p.Pull(R, .15f);
    Check(std::abs(p.left_x + 21063) < 40 && std::abs(p.left_y - 25100) < 40, "a pull on a slope walks along the rope");
}

void OpenHandsHang() {
    Player p;
    p.Take(R, 1.6f);
    p.Pull(R, .4f, 2);
    Check(p.left_y == 32767, "the pull climbs");
    p.controls.input.right.squeeze = 0;
    p.Wait(1200);
    Check(!p.left_y && p.height > 20.28 && p.height < 20.45, "an open hand has its step, and hangs");
    const double at = p.height;
    p.Y(R) = 1.7f;
    p.Pull(R, .3f);
    p.Wait(1000);
    Check(p.height == at, "and pulls nothing");
}

void AMenuInTheClimb() {
    for (const bool panel : {true, false}) {
        Player p;
        p.Take(R, 1.6f);
        p.Pull(R, .2f);
        if (panel) p.feed.Hold(true);
        else p.controls.focused = false;
        p.Step();
        const double at = p.height;
        p.Pull(R, .2f);
        Check(!p.left_y || p.height == at, "nothing climbs behind a menu");
        const double after = p.height;
        if (panel) p.feed.Hold(false);
        else p.controls.focused = true;
        p.Pull(R, .2f);
        Check(p.height == after, "a hand closed since before it has to take the rope again");
        p.Take(R, 1.6f);
        p.Pull(R, .2f);
        p.Wait(400);
        Check(p.height > after + .12, "and then climbs");
    }
}

void TheStick() {
    // The stick pushed up or down while a hand pulls: only the stick counts, and it keeps its own length.
    for (const float push : {.7f, -.7f}) {
        Player p;
        p.Take(R, 1.6f);
        p.Pull(R, .1f);
        p.controls.input.left.stick_y = push;
        p.Step();
        const int alone = p.left_y;
        p.Pull(R, .3f);
        Check(p.left_y == alone && alone != 32767 && alone != -32768 && (alone > 0) == (push > 0), "the stick alone climbs while it is pushed");
        p.controls.input.left.stick_y = 0;
        p.Step();
        Check(!p.left_y, "and nothing is left over when it is let go");
    }
}

// The player's choice: no stick up a rope that he hangs from. Nothing may leave him there for good, so it still goes down.
void OnlyTheHands() {
    for (const float push : {1.f, -1.f}) {
        Player p;
        p.feed.SetImmersiveClimbing(true);
        p.controls.input.left.stick_y = push;
        const double from = p.height;
        p.Wait(600);
        Check(!p.up_frames && (push > 0 ? p.height == from && !p.down_frames : p.height < from - .2), "the stick goes down the rope, and not up");
        if (push < 0) {
            p.controls.input.left.stick_x = 1;
            p.controls.input.left.stick_y = -.5f;
            p.Step();
            const double aside = p.height;
            p.Wait(300);
            Check(p.height == aside && !p.left_x, "nor aside");
            p.controls.input.left.stick_x = p.controls.input.left.stick_y = 0;  // on its way down it comes before the hands
            p.Step();
        }
        const double hung = p.height;
        p.up_frames = p.down_frames = 0;
        p.Take(R, 1.6f);
        p.Pull(R, .2f);
        p.Wait(900);
        Check(p.height > hung + .28 && p.height < hung + .45, "and a thumb that pushes it up does not keep the hands from it");
        p.controls.input.right.squeeze = 0;
        p.Take(L, 1.35f);
        const double at = p.height;
        p.Pull(L, -.35f, -.8f);  // up
        p.Wait(300);
        Check(p.height < at - .05, "down goes by the hands too");
        p.controls.input.left.stick_y = push;

        const auto moves = [&](const char* why) {
            p.controls.input.left.squeeze = p.controls.input.right.squeeze = 0;
            p.Wait(300);
            const double before = p.height + p.along;
            p.Wait(300);
            Check((p.height + p.along - before) * push > .05, why);
        };
        p.mode = 0;
        moves("where the rope only follows him he walks with the stick");
        p.mode = 1;
        p.placed = false;
        moves("nor does he hang there while the game does not say where he is");
        p.placed = true;
        p.controls.pose.right.grip.tracked = p.controls.pose.right.grip.valid = false;
        moves("or with a hand out of sight");
        p.controls.pose.right.grip.tracked = p.controls.pose.right.grip.valid = true;
        p.feed.SetImmersiveClimbing(false);
        moves("and with comfort the stick climbs as before");
    }
}

void AThumbAtRestOnAWornStick() {
    // The maintainer's left stick says 0.10 to 0.25 when nobody pushes it, thumb on it or not.
    for (const auto [x, y] : {std::pair{0.f, .25f}, {0.f, -.25f}, {-.24f, .05f}, {.17f, -.17f}, {0.f, .15f}}) {
        Player p;
        p.controls.input.left.stick_x = x;
        p.controls.input.left.stick_y = y;
        p.controls.input.left.thumb_touch = true;
        p.Take(R, 1.6f);
        const double from = p.height;
        p.Wait(500);
        const bool still = p.height == from;
        p.Pull(R, .25f);
        p.Wait(500);
        const double climbed = p.height - from;
        if (!still || !(climbed > .26 && climbed < .42)) std::fprintf(stderr, "stick %.2f,%.2f: %s, %.3f m\n", x, y, still ? "still" : "moved", climbed);
        Check(still, "a hand that only holds stays where it is");
        Check(climbed > .26 && climbed < .42, "and it pulls him up as with a sound stick");
    }
}

void TheEndOfTheRope() {
    Player p;
    p.Take(R, 1.6f);
    p.Pull(R, .4f, 2);
    Check(p.left_y > 0, "climbing");
    p.mode = -1;  // over the top, or on the ground
    p.Step();
    Check(!p.left_y, "he does not walk on when the rope ends");
    p.Pull(R, .3f);
    p.Wait(200);
    Check(!p.left_y, "nor does a pull walk him");
}

void MissingAndRepeatedReplies() {
    Player p;
    p.Take(R, 1.6f);
    const double from = p.height;
    for (int i = 0; i < 60; ++i) {
        p.Y(R) -= .005f;
        p.silent = i == 20;
        p.Step(i % 7 == 3);
        if (i == 20) Check(!p.left_y, "a reply that says nothing does not climb");
    }
    p.silent = false;
    p.Wait(500);
    Check(p.height - from > .26 && p.height - from < .42, "and does not take the rope from the hand");

    Player q;
    q.placed = false;
    q.Take(R, 1.6f);
    q.Pull(R, .4f);
    Check(!q.up_frames, "without a place there is no pull");
}

void HandsThatAreLost() {
    Player p;
    p.Take(R, 1.6f);
    p.controls.pose.left.grip.tracked = p.controls.pose.left.grip.valid = false;
    p.Pull(R, .25f);
    p.Wait(400);
    Check(p.height > 20.18, "the free hand may go out of sight");
    p.Pull(R, .2f, 2);
    p.controls.pose.right.grip.tracked = p.controls.pose.right.grip.valid = false;
    p.Step();
    p.Step();
    Check(!p.left_y && !p.down_frames && !p.buttons, "the hand that holds may too, and he hangs");

    // The runtime stops reading the grip in the middle of a pull, as when a controller sleeps for a moment.
    Player q;
    q.Take(R, 1.6f);
    q.Pull(R, .06f, 1);
    q.controls.input.right.squeeze_inactive = true;
    q.controls.input.right.squeeze = 0;
    q.Step();
    Check(!q.left_y && !q.down_frames && !q.buttons, "a grip that is not read leaves him hanging");
    q.Wait(500);
    const double at = q.height;
    q.controls.input.right.squeeze_inactive = false;
    q.controls.input.right.squeeze = 1;
    q.Wait(200);
    Check(q.height == at, "it comes back without a jump");
    q.Pull(R, .12f);
    q.Wait(500);
    Check(q.height > at + .12, "and pulls on");
}

void FistsFromBefore() {
    // He comes to the rope with his hands closed, and in a vehicle a pull is no climb.
    Player p;
    p.mode = -1;
    p.Take(R, 1.6f);
    p.mode = 1;
    p.Pull(R, .4f);
    p.Wait(300);
    Check(!p.up_frames, "a hand closed since before the rope does not climb it");
    p.Take(R, 1.6f);
    p.Pull(R, .2f);
    Check(p.up_frames, "and climbs once it takes it");
}

// He looks at where he goes, his finger lies on the trigger, and the hand that is not moving holds on.
void TheWayDown() {
    struct Way {
        float pitch = 0, yaw = 0, trigger = 0;
        bool both = false;
    };
    for (const bool immersive : {false, true}) {
        for (const Way way : {Way{}, {-.9f}, {-1.4f}, {0, 1.05f}, {0, 0, .15f}, {0, 0, 1}, {0, 0, 0, true}, {-1.2f, .5f, .15f, true}}) {
            Player p;
            p.feed.SetImmersiveClimbing(immersive);
            p.pitch = way.pitch;
            p.yaw = way.yaw;
            p.controls.input.left.trigger = p.controls.input.right.trigger = way.trigger;
            p.Wait(100);
            auto hand = R;
            const double from = p.height;
            for (int i = 0; i < 3; ++i, hand = Other(hand)) {
                if (!way.both) p.controls.input[Other(hand)].squeeze = 0;
                p.Take(hand, 1.3f);
                p.Pull(hand, -.28f, -.8f);  // up
                p.Wait(900);
            }
            const double went = from - p.height;
            const bool ok = went > 3 * .28 && went < 3 * .45 && !p.up_frames && !p.left_y;
            if (!ok) std::fprintf(stderr, "pitch %.1f, yaw %.1f, trigger %.2f, %s: %.2f m\n", way.pitch, way.yaw, way.trigger, way.both ? "both" : "one", went);
            Check(ok, "each low hand that goes up takes him down one step, and he hangs");
        }
    }
    Player p;
    p.Take(R, 1.3f);
    p.Pull(R, -.28f, -.8f);
    p.Pull(R, .6f);
    p.Wait(600);
    Check(p.down_frames && !p.up_frames, "and that hand has to take the rope again to climb");
}

void ALadderIsNoRope() {
    for (const char* reply : {R"({"ok": true, "weapon": false, "vehicle": false, "ladder": true, "rope_spot": [1,1,2,3,0,1]})",
                              R"({"ok": true, "weapon": true, "vehicle": false, "rope": true, "rope_spot": [1,1,2,3,0,1]})",
                              R"({"ok": true, "weapon": false, "vehicle": false, "rope": true, "rope_spot": [4,1,2,3,0,1]})",
                              R"({"ok": true, "weapon": false, "vehicle": false, "rope": true, "rope_spot": [1,1,2,nan,0,1]})",
                              R"({"ok": true, "weapon": false, "vehicle": false, "rope": true, "rope_spot": [1,1,2,3,0]})",
                              R"({"ok": true, "weapon": false, "vehicle": false, "rope": true, "rope_spot": [1,1,2,3,9,9]})",
                              R"({"ok": true, "weapon": false, "vehicle": false, "rope": true, "rope_spot": [1,1,2,3)"})
        Check(!core::RopePlace(reply), "no place from a reply that is not a rope's");
    const auto spot = core::RopePlace(R"({"ok": true, "weapon": false, "vehicle": false, "rope": true, "rope_spot": [2,-1520.2512,2.5,310.0625,-0.6000,0.8000]})");
    Check(spot && spot->mode == 2 && spot->at[0] == -1520.2512 && spot->at[2] == 310.0625 && spot->across == -.6f && spot->ahead == .8f, "the place as sent");
}

}  // namespace

int main() {
    HandOverHand();
    AlongTheRope();
    OpenHandsHang();
    AMenuInTheClimb();
    TheStick();
    OnlyTheHands();
    AThumbAtRestOnAWornStick();
    TheEndOfTheRope();
    MissingAndRepeatedReplies();
    HandsThatAreLost();
    FistsFromBefore();
    TheWayDown();
    ALadderIsNoRope();
    return failures != 0;
}
