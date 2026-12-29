// A thumb up, both hands round the mouth, and a finger on the watch.
#include "core/hand_signs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "hand signs: %s\n", why);
    std::exit(1);
}

constexpr core::HandCurl kOpen{0, 0, 0}, kFist{1, 1, 1}, kThumbOff{1, 1, 0}, kPoints{0, 1, 1};
// Fingers ahead and the thumb up; the identity has the fingers down and the thumb ahead.
const core::Quat kThumbUp = core::FromAxes({1, 0, 0}, {0, 0, 1}, {0, -1, 0});

struct Player {
    unsigned ms = 11;
    std::uint64_t now = 1000;
    core::Pose head{{}, {0, 1.6f, 0}};
    core::SignHands hands;
    bool allowed = true, held = false;
    int presses = 0;
    std::uint64_t down = 0, longest = 0;

    Player() {
        for (std::size_t side = 0; side < 2; ++side) hands[side] = {core::Pose{{}, At(side, .2f, -.7f, 0)}, kOpen, true, true};
    }
    // Out to the hand's own side, up from the eyes, and ahead.
    core::Vec3 At(std::size_t side, float out, float up, float ahead) const {
        return head.position + core::Vec3{side ? out : -out, up, -ahead};
    }
    void Count(bool button) {
        presses += button && !held;
        down = button ? down + ms : 0;
        longest = std::max(longest, down);
        held = button;
    }
    template <class Follow>
    void For(unsigned total, Follow follow) {
        for (unsigned t = 0; t < total; t += ms) {
            now += ms;
            Count(follow());
        }
    }
};

// Counts the times that one is heard, and by which hand.
struct Sign {
    Player p;
    core::ThumbUp like;
    int heard = 0;
    std::optional<std::size_t> by;
    void For(unsigned total) {
        p.For(total, [&] {
            const auto side = like.Follow(p.now, p.head, core::FloorAxesOf(p.head), p.hands, p.allowed);
            if (side) ++heard, by = side;
            return false;
        });
    }
};

void Thumb() {
    for (const unsigned ms : {8u, 11u, 33u}) for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {
        const auto heard = [&](auto change) {
            Sign s;
            s.p.ms = ms;
            s.For(300);
            // As he showed it himself in run S008: the Grip alone.
            s.p.hands[side] = {core::Pose{kThumbUp, s.p.At(side, .06f, -.21f, .35f)}, {0, 1, 0}, true, true};
            change(s.p);
            s.For(2000);
            Check(!s.by || s.by == side, "by the hand that shows it");
            return s.heard;
        };
        Check(heard([](Player&) {}) == 1, "a thumb up is one sign, however long it stays");
        Check(heard([&](Player& p) { p.hands[side].curl.index = 1; }) == 1, "with the trigger too");
        Check(heard([&](Player& p) { p.hands[side].grip->position = p.At(side, .02f, -.26f, .27f); }) == 1, "as near as he held it before a case");
        Check(!heard([&](Player& p) { p.hands[side].grip->position = p.At(side, .02f, -.15f, .15f); }), "but not at the mouth");
        Check(heard([&](Player& p) { p.hands[1 - side].grip->position = p.At(1 - side, .2f, -.3f, .4f); }) == 1, "and with the other hand up, that shows none");
        Check(!heard([&](Player& p) { p.hands[side].curl = kFist; }), "a thumb on the controller says nothing");
        Check(!heard([&](Player& p) { p.hands[side].feels_thumb = false; }), "nor does a controller that feels no thumb");
        Check(!heard([&](Player& p) { p.hands[side].curl = kOpen; }), "nor an open hand");
        Check(!heard([&](Player& p) { p.hands[side].grip->orientation = {}; }), "nor a thumb that lies");
        Check(!heard([&](Player& p) { p.hands[side].free = false; }), "nor a hand that holds something");
        Check(!heard([&](Player& p) { p.hands[side].grip->position = p.At(side, .2f, -.3f, .25f); }), "nor a hand on its strap");
        Check(!heard([&](Player& p) { p.hands[side].grip->position = p.At(side, .2f, -.7f, .35f); }), "nor one that hangs");
        Check(!heard([&](Player& p) { p.allowed = false; }), "nor anything while it may not");
    }
    Sign moving;
    moving.p.hands[1] = {core::Pose{kThumbUp, moving.p.At(1, .15f, -.2f, .4f)}, kThumbOff, true, true};
    for (int i = 0; i < 60; ++i) {
        moving.p.hands[1].grip->position.y += i % 20 < 10 ? .03f : -.03f;
        moving.For(moving.p.ms);
    }
    Check(!moving.heard, "a fist on its way is no sign");
    Check(moving.like.raised(moving.p.now) == 2, "but it is drawn with its thumb up all the while");
    moving.p.hands[1].curl = kFist;
    moving.For(moving.p.ms);
    Check(!moving.like.raised(moving.p.now), "until the thumb comes down");
    Sign passes;
    passes.p.hands[0] = {core::Pose{kThumbUp, passes.p.At(0, .15f, -.2f, .4f)}, kThumbOff, true, true};
    passes.For(55);
    Check(!passes.like.raised(passes.p.now), "a hand that only passes through is drawn as it is");

    Sign both;
    for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) both.p.hands[side] = {core::Pose{kThumbUp, both.p.At(side, .15f, -.2f, .4f)}, kThumbOff, true, true};
    both.For(3000);
    Check(both.heard == 1, "both thumbs up are one sign");
    Check(both.like.raised(both.p.now) == 3, "and both are drawn");
    both.p.hands[1].curl = kOpen;
    both.For(500);
    Check(!both.like.shows(1) && both.like.shows(0), "an open hand shows none any more");
    both.p.hands[1].curl = kThumbOff;
    both.For(1000);
    Check(both.heard == 2 && both.by == 1, "and is heard again when it closes again");
}

void Mouth() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Player p;
        p.ms = ms;
        core::MouthCall call;
        const auto follow = [&] { return call.Follow(p.now, p.head, p.hands, p.allowed); };
        const auto raise = [&](float out, float up, float ahead) {
            for (std::size_t side = 0; side < 2; ++side) p.hands[side].grip->position = p.At(side, out, up, ahead);
        };
        p.For(300, follow);
        raise(.085f, -.08f, .07f);
        p.For(250, follow);
        Check(!p.presses && call.shows(), "hands that have just come to the mouth do not call yet");
        p.For(3000, follow);
        Check(p.presses == 1 && p.longest >= 1400 && p.longest <= 1560, "one call, with an end of its own");
        raise(.2f, -.7f, 0);
        p.For(300, follow);
        Check(!call.shows(), "then the hands are down");
        raise(.085f, -.08f, .07f);
        p.For(420, follow);
        raise(.2f, -.7f, 0);
        p.longest = p.down;
        p.For(1000, follow);
        Check(p.presses == 2 && p.longest >= 560 && p.longest <= 680, "a short one is long enough for the game");
        raise(.08f, -.16f, .15f);
        p.For(1000, follow);
        Check(p.presses == 2, "his own guard is lower and further away");
        raise(.085f, -.08f, .07f);
        p.hands[0].curl = kFist;
        p.For(1000, follow);
        Check(p.presses == 2, "a closed hand holds the breath");
        p.hands[0].curl = kOpen;
        p.hands[1].grip->position = p.At(1, .2f, -.7f, 0);
        p.For(1000, follow);
        Check(p.presses == 2, "one hand is not enough");
    }
}

void Watch() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        const auto presses = [&](auto change, int touches = 1, unsigned slow = 0) {  // slow: of one frame before it and one as it touches
            Player p;
            p.ms = ms;
            // The left forearm lies across the chest with the back of the hand to the eyes, and the head looks at it.
            const auto to_eyes = core::Vec3{0, .35f, .30f} * (1 / core::Length({0, .35f, .30f}));
            const core::Vec3 x = to_eyes * -1, y{-1, 0, 0};
            p.hands[0].grip = core::Pose{core::FromAxes(x, y, core::Cross(x, y)), {.03f, 1.25f, -.30f}};
            const float pitch = -std::atan2(.35f, .30f);
            p.head.orientation = {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
            const auto watch = core::WristPanel(*p.hands[0].grip).position;
            p.hands[1].curl = kPoints;
            const auto tip = [&](float gap) { p.hands[1].grip = core::Pose{{}, watch + core::Vec3{gap, .10f, .03f}}; };
            core::WristTouch menu;
            const auto follow = [&] { return menu.Follow(p.now, p.head, p.hands, p.allowed); };
            tip(.3f);
            change(p);
            p.For(400, follow);
            p.now += slow;
            for (int i = 0; i < touches; ++i) {
                tip(.02f);
                p.For(66, follow);  // a hand that only passes over it
                tip(.3f);
                p.For(300, follow);
                tip(.02f);
                p.For(44, follow);
                p.now += slow;
                p.For(3400, follow);
                tip(.3f);
                p.For(300, follow);
            }
            Check(p.longest <= ms, "a touch is told once");
            return p.presses;
        };
        Check(presses([](Player&) {}) == 1, "a finger on the watch opens the menu once");
        Check(presses([](Player&) {}, 2) == 2, "and the next touch presses again");
        Check(presses([](Player&) {}, 2, 120) == 2 && presses([](Player&) {}, 2, 290) == 2, "also over slow frames");
        Check(presses([](Player& p) { p.hands[1].curl = kOpen; }) == 1, "he touches it with the whole hand open");
        const auto off = [](float degrees) {  // how far the head looks past the watch: the eyes do the rest
            return [=](Player& p) {
                const float pitch = -std::atan2(.35f, .30f) + degrees * 3.14159265f / 180;
                p.head.orientation = {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
                p.hands[1].curl = kOpen;
            };
        };
        Check(presses(off(37)) == 1 && presses(off(44)) == 1, "with the head as far off the watch as his was at 36:13 and 36:17");
        Check(!presses(off(60)), "and no farther");
        Check(!presses([](Player& p) { p.hands[0].curl = kFist; }), "a closed left hand guards or holds something");
        Check(!presses([](Player& p) { p.hands[1].curl = kFist; }), "nor is a fist");
        Check(!presses([](Player& p) { p.head.orientation = {}; }), "nor does it count while the player looks elsewhere");
        Check(!presses([](Player& p) { p.allowed = false; }), "nor while it may not");
    }
}

// Real play, frame by frame, taken from motion logs (xr/motion_log.h) by a tool outside of the repository: each time that a thumb up is heard in it.
struct Row {
    std::uint64_t ms;
    std::uint32_t run, flags;  // 1 allowed, then for the left and the right hand: 2 and 4 seen, 8 and 16 free, 32 and 64 feels its thumb
    std::array<float, 7> head;
    std::array<std::array<float, 7>, 2> grips;
    std::array<float, 2> index, grip, thumb;
};
static_assert(sizeof(Row) == 128);

int Replay(const char* path) {
    const auto pose = [](const std::array<float, 7>& p) { return core::Pose{{p[3], p[4], p[5], p[6]}, {p[0], p[1], p[2]}}; };
    std::FILE* file = nullptr;
    if (fopen_s(&file, path, "rb") || !file) return std::puts("no such file"), 1;
    core::ThumbUp like;
    std::uint32_t run = 0;
    for (Row row; std::fread(&row, sizeof row, 1, file) == 1;) {
        if (row.run != run) like = {}, run = row.run;
        const auto head = pose(row.head);
        core::SignHands hands;
        for (std::size_t side = 0; side < 2; ++side) {
            const auto has = [&](unsigned bit) { return (row.flags >> side & bit) != 0; };
            hands[side] = {has(2) ? std::optional(pose(row.grips[side])) : std::nullopt, {row.index[side], row.grip[side], row.thumb[side]}, has(32), has(8)};
        }
        if (const auto side = like.Follow(row.ms, head, core::FloorAxesOf(head), hands, row.flags & 1))
            std::printf("%u %llu %s\n", row.run, static_cast<unsigned long long>(row.ms), *side ? "right" : "left");
    }
    std::fclose(file);
    return 0;
}

}  // namespace

int main(int count, char** words) {
    if (count == 2) return Replay(words[1]);
    Thumb();
    Mouth();
    Watch();
    std::puts("hand signs: ok");
}
