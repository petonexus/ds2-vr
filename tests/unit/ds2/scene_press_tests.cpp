// What the log says of a press of the menu button in a scene, from the hand to the pause.
#include "ds2/scene_press.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using ds2::ScenePress;

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "scene press: %s\n", why.c_str());
    std::exit(1);
}

bool Has(const std::string& text, const char* part) { return text.find(part) != text.npos; }

// The hand and the game in frames of 10 ms, from 1000 on. What the game gets, reads and does is up to each case.
struct Play {
    std::uint64_t from = 1000, to = 1100;  // the button
    std::uint64_t given = 1100;            // to the game for 250 ms, 0 for never
    std::uint64_t reads = 1120, pauses = 0, scene_ends = 0;
    std::optional<bool> offered = false;
    std::uint64_t again = 0;  // a second press, for 100 ms
    bool scene = true;
    std::uint64_t scene_from = 0, offered_from = 0;  // `offered_from`: a part to skip begins
    std::uint64_t lost = 0, lost_ms = 0;             // the headset gives the button as one that is up
    bool blind = false;                              // the game's buttons cannot be read
    bool cutscene = true;
};
std::vector<std::string> Lines(const Play& play, std::uint64_t* refused_at = nullptr) {
    ScenePress press;
    std::vector<std::string> lines;
    for (std::uint64_t now = 1000; now < 9000; now += 10) {
        const auto within = [now](std::uint64_t at, std::uint64_t ms) { return at && now >= at && now < at + ms; };
        const bool scene = play.scene && now >= play.scene_from && !(play.scene_ends && now >= play.scene_ends);
        const bool lost = within(play.lost, play.lost_ms);
        press.Hand({.down = !lost && ((now >= play.from && now < play.to) || within(play.again, 100)), .lost = lost, .given = within(play.given, 250), .scene = scene}, now);
        const auto line = press.Follow({.scene = scene, .paused = play.pauses && now >= play.pauses, .cutscene = play.cutscene,
                                        .menu_down = play.blind ? std::nullopt : std::optional(within(play.reads, 250)),
                                        .offered = play.offered_from ? std::optional(now >= play.offered_from) : play.offered}, now);
        if (line) lines.push_back(*line);
    }
    if (refused_at) *refused_at = press.refused_at();
    return lines;
}

void Ends() {
    auto lines = Lines({});
    Check(lines.size() == 1 && Has(lines[0], "held 100 ms, the game saw it down after 20 ms and up after 270 ms, no part to skip ran: nothing came of it in 3 s"),
          "a press read by the game without a pause or skip: " + (lines.empty() ? "" : lines[0]));
    lines = Lines({.pauses = 1390, .offered = true});
    Check(lines.size() == 1 && Has(lines[0], "a part to skip ran: the pause came 290 ms after it was given"), "one that pauses");
    lines = Lines({.reads = 0, .offered = {}});
    Check(lines.size() == 1 && Has(lines[0], "given, and the game saw no press, whether a part to skip ran is not known: nothing came"), "one lost on the way to the game, of a scene that cannot be read");
    lines = Lines({.blind = true});
    Check(lines.size() == 1 && Has(lines[0], "given, and whether the game saw it is not known"), "what cannot be read is no press that the game missed");
    lines = Lines({.reads = 900});
    Check(lines.size() == 1 && Has(lines[0], "given, and the game saw no press"), "a button that was down before is an older press");
    lines = Lines({.offered_from = 2000});
    Check(lines.size() == 1 && Has(lines[0], "no part to skip ran: nothing came"), "a part that begins after it was let go had no part in it");
    lines = Lines({.given = 0, .reads = 0});
    Check(lines.size() == 1 && Has(lines[0], "not given to the game") && Has(lines[0], ": the mod kept it"), "one that the mod kept");
    lines = Lines({.scene_ends = 1500});
    Check(lines.size() == 1 && Has(lines[0], ": the scene ended first"), "one at the end of a scene");
    lines = Lines({.to = 1000, .given = 2000, .reads = 2010});
    Check(lines.size() == 1 && Has(lines[0], "by a finger on the watch, the game saw it down after 10 ms"), "a finger on the watch is one too");
}

void Joined() {
    auto lines = Lines({.lost = 1050, .lost_ms = 10});
    Check(lines.size() == 1 && Has(lines[0], "held 100 ms, the game"), "a press goes on over a frame without the button, as it does for the panel");
    lines = Lines({.to = 1600, .given = 0, .reads = 0, .lost = 1050, .lost_ms = 300});
    Check(lines.size() == 1 && Has(lines[0], "until the headset lost it, not given") && Has(lines[0], ": the mod kept it"), "one that was lost says so");
    lines = Lines({.scene_from = 1050});
    Check(lines.size() == 1 && Has(lines[0], "held 100 ms, the game saw"), "one that began before the scene is the hand's");
    lines = Lines({.from = 1100, .to = 1200, .given = 1200, .reads = 0, .pauses = 1050});
    Check(lines.size() == 1 && Has(lines[0], ": the pause was open already"), "one in a scene that stands paused did not pause it");
}

// Only a scene known to have no pause should report that it cannot be paused.
void Refused() {
    const auto at = [](const Play& play) {
        std::uint64_t refused = 0;
        Lines(play, &refused);
        return refused;
    };
    Check(at({}) == 1670, "said 300 ms after the game saw the button let go");
    Check(at({.to = 1000, .given = 2000, .reads = 2010}) == 2560, "for a finger on the watch too");
    Check(!at({.offered = true}) && !at({.offered = {}}), "not of a scene with a part to skip, nor of one that cannot be read");
    Check(!at({.reads = 0}) && !at({.blind = true}) && !at({.given = 0, .reads = 0}), "not for a press that the game did not see for certain");
    Check(!at({.pauses = 1500}) && !at({.scene_ends = 1500}), "not when a pause came all the same, nor after the scene");
    Check(!at({.cutscene = false}), "not where he only acts, and the button opens the game's menu");
}

void Apart() {
    const auto lines = Lines({.pauses = 2500, .again = 2000});
    Check(lines.size() == 2 && Has(lines[0], "the next press came before anything else"), "a press that is followed by another is told, and what comes after belongs to the last");
    Check(Lines({.scene = false}).empty(), "outside a scene nothing is written");
    ScenePress press;
    press.Hand({.down = true, .scene = true}, 1010);
    Check(!press.Follow({.scene = true}, 1000), "a frame of the game that is older than the press waits for the next");
}

}  // namespace

int main() {
    Ends();
    Joined();
    Refused();
    Apart();
    std::puts("scene press: all passed");
}
