// Three gestures over the frames of a player: the left hand that closes on a ladder, the crouch on the board, and the hand that closes on
// an item that the stick lit in the wheel. What each does, and when. Without a file it plays a short stretch of its own. With one it says
// what a real session would have got, frame by frame and with nobody in the headset:
//
//     hand_replay_tests rows.txt
//
// A row is a line of kColumns numbers, in the order of `Column`. Metres, and 0 to 1.
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <optional>
#include <sstream>
#include <string>

#include "core/board_boost.h"
#include "core/two_hand_aim.h"
#include "xr/gear_wheel.h"

namespace {

enum Column {
    kMs, kHead, kLeft = kHead + 3, kRight = kLeft + 3, kTurn = kRight + 3, kLeftGrip = kTurn + 4, kRightGrip, kLeftTrigger, kRightTrigger,
    kStickX, kStickY, kClick, kFaces,  // the click of the left stick, and X 1, Y 2, A 4, B 8, menu 16
    kLadder, kBoard, kWheel,           // whether a ladder is in the hand, he rides the board, and the wheel may be open
    kStands,                           // the height of his eyes as he stands
    kColumns
};
using Row = std::array<double, kColumns>;

core::Vec3 At(const Row& row, int first) {
    return {static_cast<float>(row[first]), static_cast<float>(row[first + 1]), static_cast<float>(row[first + 2])};
}

struct Seen {
    int shown = 0, laid = 0, boosts = 0, ends = 0, clicks = 0, opened = 0, taken = 0;
};

class Player {
public:
    explicit Player(bool say) : say_(say) {}

    void Follow(const Row& row) {
        ms_ = static_cast<std::uint64_t>(row[kMs]);
        Ladder(row);
        Board(row);
        Wheel(row);
    }
    Seen seen;

private:
    void Tell(const char* what) const {
        if (say_) std::printf("%llu %s\n", static_cast<unsigned long long>(ms_), what);
    }

    void Ladder(const Row& row) {
        if (row[kLadder] != 0) {
            const core::Quat turn{static_cast<float>(row[kTurn]), static_cast<float>(row[kTurn + 1]), static_cast<float>(row[kTurn + 2]),
                                  static_cast<float>(row[kTurn + 3])};
            aim_.Follow({ms_, At(row, kHead), {At(row, kLeft), At(row, kRight)}, {static_cast<float>(row[kLeftGrip]), static_cast<float>(row[kRightGrip])},
                         core::Pose{turn, At(row, kRight)}, row[kLeftTrigger] > .12, true, true});
        } else aim_.Cancel();
        const bool shown = aim_.aim().has_value(), left = aim_.left();
        if (left && !left_) ++seen.shown, Tell("left hand on the ladder");
        if (shown && !shown_ && !left) Tell("both hands show the ladder");
        if (aim_.pressed() && aim_.pressed() != pressed_) ++seen.laid, Tell("laid");
        if (!shown && shown_ && !pressed_) Tell("gone, not laid");
        shown_ = shown, left_ = left, pressed_ = aim_.pressed();
    }

    // The game of a player who has the option to switch it: a press of the stick turns the turbo on or off.
    void Board(const Row& row) {
        const bool rides = row[kBoard] != 0, drives = row[kRightTrigger] > .12;
        const auto below = rides ? std::optional(static_cast<float>(row[kHead + 1] - row[kStands])) : std::nullopt;
        const bool click = row[kClick] > .5, down = knees_.Follow(ms_, below, drives, click, turbo_, rides, true) || click;
        const bool was = turbo_.on;
        if (down && !down_ && rides) turbo_.on = !turbo_.on;
        if (!drives || !rides) turbo_.on = false;
        down_ = down;
        if (turbo_.on && !was) ++(click ? seen.clicks : seen.boosts), Tell(click ? "turbo by his click" : "turbo by his knees");
        if (!turbo_.on && was) ++seen.ends, Tell("no turbo");
    }

    // With no ray the only item that a closing hand can take is the one that the stick lit.
    void Wheel(const Row& row) {
        xr::ControllerFrame frame;
        auto &left = frame.input.left, &right = frame.input.right;
        const auto faces = static_cast<unsigned>(row[kFaces]);
        frame.focused = left.active = right.active = true;
        for (auto* pose : {&frame.pose.left.grip, &frame.pose.right.grip}) pose->valid = pose->tracked = true;
        left.squeeze = static_cast<float>(row[kLeftGrip]), right.squeeze = static_cast<float>(row[kRightGrip]);
        left.trigger = static_cast<float>(row[kLeftTrigger]), right.trigger = static_cast<float>(row[kRightTrigger]);
        right.stick_x = static_cast<float>(row[kStickX]), right.stick_y = static_cast<float>(row[kStickY]);
        left.stick_click = row[kClick] > .5;
        left.primary = faces & 1, left.secondary = faces & 2, right.primary = faces & 4, right.secondary = faces & 8, left.menu = faces & 16;
        const bool y = left.secondary;
        wheel_.Follow(row[kWheel] != 0, frame, ms_, [&](core::GearAction action, unsigned, std::uint64_t) {
            if (action == core::GearAction::Open) ++seen.opened, Tell("the wheel opens");
            if (action == core::GearAction::Choose) {
                if (y || y_) Tell("Y takes the item");
                else ++seen.taken, Tell("the closing hand takes what the stick lit");
            }
            if (action == core::GearAction::Cancel) Tell("the wheel shuts");
            core::GearList list;
            list.tab = core::GearTab::Tools;
            list.count = 8;
            for (unsigned i = 0; i < list.count; ++i) list.rows[i].slot = static_cast<std::uint8_t>(i + 1);
            return std::optional(list);
        });
        wheel_.Drew();
        y_ = y;
    }

    bool say_, shown_ = false, left_ = false, down_ = false, y_ = false;
    std::uint64_t ms_ = 0;
    core::TwoHandAim aim_;
    core::BoardBoost knees_;
    core::BoostWord turbo_;
    xr::GearWheel wheel_;
    std::optional<std::uint64_t> pressed_;
};

bool Parse(const std::string& line, Row& row) {
    std::istringstream words(line);
    for (auto& number : row) words >> number;
    return static_cast<bool>(words);
}

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "hand replay: %s\n", why);
    std::exit(1);
}

}  // namespace

int main(int count, char** words) {
    if (count > 1) {
        std::ifstream file(words[1]);
        Check(file.good(), "no such file");
        Player player(true);
        Row row;
        for (std::string line; std::getline(file, line) && Parse(line, row);) player.Follow(row);
        const auto& seen = player.seen;
        std::printf("left hand %d, laid %d, turbo by knees %d and by click %d, wheel %d, taken %d\n", seen.shown, seen.laid, seen.boosts, seen.clicks,
                    seen.opened, seen.taken);
        return 0;
    }
    // He carries a ladder: a tap and then a hold of the left hand. Then he rides: he stands, crouches for two seconds and stands. Then he
    // opens the wheel, lights an item by the stick and closes the right hand, and once more with Y.
    Player player(false);
    for (unsigned t = 0; t < 20000; t += 11) {
        const auto within = [t](unsigned from, unsigned to) { return t > from && t < to ? 1. : 0.; };
        Row row{};
        row[kMs] = 1000 + t;
        row[kHead + 1] = 1.6 - .35 * within(8000, 10000);
        row[kStands] = 1.6;
        row[kLeft] = -.13, row[kLeft + 1] = 1.05, row[kLeft + 2] = -.35;
        row[kRight] = .12, row[kRight + 1] = 1, row[kRight + 2] = -.3;
        row[kTurn + 3] = 1;
        row[kLadder] = t < 5000;
        row[kLeftGrip] = within(1000, 1200) + within(2000, 3000);
        row[kBoard] = within(5000, 14000);
        row[kClick] = within(11000, 11100) + within(12000, 12100);
        row[kRightTrigger] = within(6000, 13000);
        row[kWheel] = t >= 15000;
        row[kStickY] = within(15200, 15300) - within(15600, 15700) + within(17200, 17300) - within(17600, 17700);
        row[kRightGrip] = within(16000, 16300);
        row[kFaces] = 2 * within(18000, 18200);
        player.Follow(row);
    }
    const auto& seen = player.seen;
    Check(seen.shown == 2 && seen.laid == 1, "a tap shows the ladder and a hold lays it");
    Check(seen.boosts == 1 && seen.clicks == 1 && seen.ends == 2, "one crouch is one turbo, and a click of his own is another");
    Check(seen.opened == 2 && seen.taken == 1, "the closing hand takes what the stick lit, and Y the next time");
    Row row;
    std::string line;
    for (int i = 0; i < kColumns; ++i) line += std::to_string(i) + " ";
    Check(Parse(line, row) && row[kMs] == 0 && row[kStands] == kColumns - 1, "a row of a file");
    Check(!Parse("12 0 1.6", row), "a row that was cut short");
    std::puts("hand replay: ok");
}
