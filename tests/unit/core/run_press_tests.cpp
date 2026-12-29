// The arms ask for the game's run, against a stand-in that takes the button as the game does (0xFB69B0, 0xFAFD70).
#include "core/run_press.h"

#include <cstdio>
#include <cstdlib>
#include <deque>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "run press: %s\n", why);
    std::exit(1);
}

struct Player {
    bool toggles = true;    // one press begins the run and the next one ends it, or the run lasts while the button is down
    bool boost = false;     // the equipment takes a press during the run
    bool tired = false;
    unsigned step = 33, late = 1;  // milliseconds a frame, and frames until the mod reads the game

    core::RunPress press;
    std::uint64_t now = 1000;
    bool arms = false, click = false, silent = false;
    float push = 1;

    bool running = false, held = false, ended = false;
    int begun = 0, boosts = 0, presses = 0;
    std::uint64_t longest = 0, down_at = 0, moved = 0;
    std::deque<bool> word;

    void Step() {
        now += step;
        word.push_back(running);
        while (word.size() > late + 1) word.pop_front();
        const auto out = press.Follow(now, arms, push >= .25f, click, silent ? std::nullopt : std::optional(core::RunWord{word.front(), boost}));
        const bool down = out.press || click;
        const float walk = out.still ? 0 : push;
        if (out.press && !click && !held) ++presses;
        if (down && !held) down_at = now;
        if (out.press) longest = std::max(longest, now - down_at);
        const bool edge = down && !held;
        held = down;
        if (running) {
            if (walk <= .02f || tired) running = false, ended = true;
            else if (toggles && edge && boost) ++boosts;
            else if (toggles && edge) running = false, ended = true;
            else if (!toggles && !down) running = false, ended = true;
        } else if (walk > .01f && !tired && (toggles && ended ? edge : down)) {
            running = true;
            ++begun;
        }
        if (running) moved += step;
    }
    void For(unsigned ms) { for (unsigned t = 0; t < ms; t += step) Step(); }
};

void RunsWithTheArms(bool toggles, unsigned step, unsigned late) {
    Player player{.toggles = toggles, .step = step, .late = late};
    player.For(1000);
    Check(!player.presses, "arms at rest press nothing");
    for (int again = 0; again < 3; ++again) {
        player.arms = true;
        player.For(300);
        Check(player.running || (!toggles && !again), "the run begins with the arms");
        player.moved = 0;
        player.For(3000);
        Check(player.running && player.moved > (again ? 2900u : 2500u), "and lasts as long as they do");
        player.arms = false;
        player.For(400);
        Check(!player.running, "and ends with them");
        player.For(2000);
        Check(!player.running, "for good");
    }
    if (toggles) Check(player.presses == 6 && player.longest < 400, "one short press to begin and one to end, never a held breath");
    if (!toggles) Check(player.begun <= 5, "a game that wants the button down is understood after two tries");
}

}  // namespace

int main() {
    for (const bool toggles : {true, false})
        for (const unsigned step : {8u, 11u, 33u})
            for (const unsigned late : {0u, 1u, 3u}) RunsWithTheArms(toggles, step, late);

    {
        Player player;
        player.click = true;
        player.For(130);
        player.click = false;
        player.For(1000);
        Check(player.running, "the click begins a run as today");
        player.arms = true;
        player.For(2000);
        Check(player.running && !player.presses, "arms that join it press nothing");
        player.arms = false;
        player.For(2000);
        Check(player.running && !player.presses, "and leave it when they stop");
    }
    {
        Player player;
        player.click = true;
        player.For(130);
        player.click = false;
        player.arms = true;
        player.For(3000);
        Check(player.running && !player.presses, "arms right after a click wait for what the game makes of it");
    }
    {
        Player player;
        player.arms = true;
        player.For(1000);
        player.click = true;
        player.For(130);
        player.click = false;
        player.For(3000);
        Check(!player.running, "a click during the run of the arms ends it, and they do not begin it again");
        player.arms = false;
        player.For(500);
        player.arms = true;
        player.For(500);
        Check(player.running, "until they have rested");
    }
    {
        Player player;
        player.tired = true;
        player.arms = true;
        player.For(6000);
        Check(!player.running && player.presses >= 2 && player.presses <= 5 && player.longest < 400, "a refusal is asked again now and then");
        player.tired = false;
        player.For(2000);
        Check(player.running, "and the run comes when the game lets it");
        player.tired = true;
        player.For(100);
        player.tired = false;
        player.For(1500);
        Check(player.running, "and comes back after the game ended it");
    }
    {
        Player player;
        player.arms = true;
        player.For(1000);
        player.push = 0;
        player.For(200);
        Check(!player.running, "a stick at rest ends it");
        const int presses = player.presses;
        player.For(3000);
        Check(player.presses == presses, "and without the stick the arms press nothing");
        player.push = 1;
        player.For(400);
        Check(player.running, "and pushed again it goes on");
    }
    {
        Player player;
        player.boost = true;
        player.arms = true;
        player.For(1500);
        player.arms = false;
        player.For(500);
        Check(!player.running && !player.boosts, "with a boost at hand the run ends without one");
    }
    {
        Player player;
        player.arms = true;
        player.For(60);
        player.arms = false;
        player.For(1500);
        Check(!player.running, "arms that stop before the game has answered leave no run behind");
    }
    {
        Player player{.late = 12};  // the word comes four tenths of a second later
        player.arms = true;
        player.For(200);
        player.arms = false;
        player.For(1500);
        Check(!player.running, "nor when its answer comes long after the press");
    }
    {
        Player player;
        player.arms = true;
        player.For(1000);
        player.silent = true;
        const int presses = player.presses;
        player.For(3000);
        Check(player.presses == presses, "nothing is pressed while the game says nothing");
        player.silent = false;
        player.For(200);
        player.arms = false;
        player.For(500);
        Check(!player.running, "and the run is still the arms' own after it");
    }
    {
        Player player;
        player.arms = true;
        player.For(1000);
        player.arms = false;
        player.For(100);
        player.arms = true;
        player.For(700);
        Check(player.running, "arms that pause and go on run again");
    }
}
