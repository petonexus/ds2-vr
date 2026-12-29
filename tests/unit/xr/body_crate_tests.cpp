// A crate as a weapon: his swings of the fight in S011, through the whole feed and at a game that flings the crate itself.
#include "body_fixture.h"

#ifdef DS2VR_WITH_REPLAYS
#include "../core/recorded_crates.h"
#endif

namespace {

struct Swinger {
    std::string hands = R"("free", "cargo")", piece = R"("77")", fists = R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})";
    Game game;
    bool begins = true;                  // the game takes the blow
    std::optional<std::uint64_t> began;  // and since when it is in it: B was down, and one frame of the game later it agrees
    int presses = 0, swings = 0, spoiled = 0;
    std::vector<std::string> notes;      // for the log
    bool down = false;
    int said = 0;         // frames in which the mod held B for a blow, as it told the game's side
    int told = 0;         // the swings that the game's side has heard of
    std::string touched;  // its answers from then on
    int felt = 0;         // frames with a tick for the right hand
    std::uint64_t tick = 1000;
    xr::BodyFeed feed{[this](const std::string& request) {
        if (request.starts_with("fists note ")) return notes.push_back(request.substr(11)), std::string(R"({"ok": true})");
        if (request == "fists right crate") return ++told, fists;
        if (request == core::kFistButton) return ++said, fists;
        if (request.starts_with("fists")) return told && !touched.empty() ? touched : fists;
        if (!request.starts_with("arms sample")) return game.Reply(request);
        game.requests.push_back(request);
        if (request.find(" swing ") != std::string::npos) ++swings;
        const bool blow = began && tick >= *began;
        return R"({"ok": true, "near": [false, false], "weapon": false, "aim": false, "vehicle": false, "backpack": true, "hands": [)" + hands +
               R"(], "held_piece": [null, )" + (blow ? "null" : piece) + "]}";
    }};
    xr::ControllerFrame c;

    Swinger() {
        c.focused = true;
        c.input.left = c.input.right = {.active = true};
        std::string why;
        Check(feed.Begin(tick, 600000, why), "take the pad for a crate");
    }
    void Frame(std::uint64_t ms) {
        tick += ms;
        game.requests.clear();
        auto frame = ::Frame(tick);
        frame.view_serial = tick;
        const int before = said;
        feed.Send(frame, c);
        felt += feed.TakeTicks().right.amplitude >= .7f;
        const bool b = (Buttons(game) & core::kPadB) != 0;
        Check(!b || said > before, "B for a crate is told as the mod's own");
        if (b && !down) {
            ++presses;
            if (begins && !began) began = tick + 34;
        }
        spoiled += b && Triggers(game).first;
        down = b;
    }
#ifdef DS2VR_WITH_REPLAYS
    // One of his swings at so many poses a second. The eyes are 1.7 m up.
    void Play(const std::vector<recorded::Carried>& rows, double hz) {
        const auto put = [&](const recorded::Carried& a, const recorded::Carried& b, float part) {
            const auto at = [&](const int (&from)[3], const int (&to)[3]) {
                const auto one = [&](int k) { return .001f * (static_cast<float>(from[k]) + part * static_cast<float>(to[k] - from[k])); };
                return core::Pose{{}, {one(0), 1.7f + one(1), one(2)}};
            };
            c.pose.left.grip = {true, true, at(a.other, b.other)};
            c.pose.right.grip = {true, true, at(a.crate, b.crate)};
            c.input.right.squeeze = .01f * static_cast<float>(a.grip);
            c.input.right.trigger = .01f * static_cast<float>(a.trigger);
        };
        put(rows[0], rows[1], 0);
        for (int i = 0; i < 20; ++i) Frame(14);
        std::uint64_t sent = 0;
        for (double t = 0; t < rows.back().ms; t += 1000 / hz) {
            std::size_t i = 0;
            while (rows[i + 1].ms <= t) ++i;
            put(rows[i], rows[i + 1], static_cast<float>((t - rows[i].ms) / (rows[i + 1].ms - rows[i].ms)));
            const auto next = static_cast<std::uint64_t>(t);
            Frame(sent ? next - sent : 14);
            sent = next ? next : 1;
        }
    }
#endif
};

// A closed hand moves a crate across the body. Test the full controller path with generated poses.
void Synthetic() {
    const auto swing = [](Swinger& p, float step) {
        p.c.input.right.squeeze = 1;
        p.c.pose.left.grip = {true, true, {{}, {-.25f, 1.15f, -.2f}}};
        const auto place = [&](float x) {
            p.c.pose.right.grip = {true, true, {{}, {x, 1.43f, -.4f}}};
            p.Frame(14);
        };
        for (int i = 0; i < 20; ++i) place(.50f);
        for (int i = 1; i <= 8; ++i) place(.50f - step * i);
        for (int i = 0; i < 20; ++i) place(.50f - step * 8);
    };
    Swinger within;
    swing(within, .09f);
    Check(within.presses == 1 && within.told == 1 && !within.spoiled && !within.swings, "one swing, one strike and no throw");
    Swinger outside;
    outside.fists = R"({"ok": true, "reach": false, "fighting": false, "touches": [0, 0]})";
    swing(outside, .09f);
    Check(!outside.presses, "out of reach the same swing keeps the crate");
    Swinger slow;
    swing(slow, .01f);
    Check(!slow.presses, "a slow hand carries the crate");
    Swinger blocked;
    blocked.c.input.left.trigger = 1;
    swing(blocked, .09f);
    Check(!blocked.presses, "the other trigger keeps the hand from striking");
}

#ifdef DS2VR_WITH_REPLAYS
void His() {
    int blows = 0, all = 0;
    for (const auto& rows : recorded::kCrateBlows) for (const double hz : {60., 72., 90.}) {
        Swinger p;
        p.Play(rows, hz);
        ++all;
        blows += p.presses == 1;
        Check(p.presses <= 1 && !p.spoiled, "one blow for a swing, and no other trigger with it");
        Check(p.told == p.presses && !p.felt, "the game's side hears of it once, and the hand feels nothing that was not touched");
        Swinger hits;
        hits.touched = R"({"ok": true, "reach": true, "fighting": true, "touches": [0, 1], "blows": 1})";
        hits.fists = R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})";
        hits.Play(rows, hz);
        for (int i = 0; i < 10; ++i) hits.Frame(14);
        Check(hits.felt == hits.presses, "the hand feels once that the crate touched somebody");
        Check(!p.swings, "the game's blow throws the crate, not the hand as well");

        Swinger nobody;
        nobody.fists = R"({"ok": true, "reach": false, "fighting": false, "touches": [0, 0]})";
        nobody.Play(rows, hz);
        Check(!nobody.presses, "with nobody in reach the crate stays in the hand");
        const bool thrown = rows.back().grip < 40 && rows.back().trigger < 40;
        Check((nobody.swings > 0) == thrown, "until he throws it");

        Swinger refused;
        refused.begins = false;
        refused.Play(rows, hz);
        Check((refused.swings > 0) == thrown, "a blow that the game does not begin leaves the throw");
    }
    if (blows != all) std::fprintf(stderr, "body feed: %d of his %d swings with a crate are blows\n", blows, all), std::exit(1);
}

// The other hand on a trigger is a hand on a strap or a guard, and the game takes no blow then.
void OtherTrigger() {
    Swinger p;
    p.c.input.left.trigger = 1;
    p.Play(recorded::kCrateBlows[0], 72);
    Check(!p.presses, "never with the trigger of the other hand");
}

void Carried() {
    for (const auto& rows : recorded::kCrateCarried) for (const double hz : {60., 72., 90.}) {
        Swinger p;
        p.Play(rows, hz);
        Check(!p.presses, "a crate that is only carried strikes nobody");
    }
}

// The log says of each swing near an enemy what became of it.
void Notes() {
    const auto play = [](std::size_t blow, const std::string& fists, const std::string& hands, bool begins, float other, const std::string& says) {
        Swinger p;
        p.begins = begins;
        p.c.input.left.trigger = other;
        p.fists = fists;
        const auto& rows = recorded::kCrateBlows[blow];
        for (int i = 0; i < 10; ++i) p.c.pose.left.grip = p.c.pose.right.grip = {true, true, {{}, {.3f, 1.4f, -.2f}}}, p.Frame(14);
        p.hands = hands;
        p.Play(rows, 72);
        for (int i = 0; i < 60; ++i) p.Frame(14);
        const bool ok = says.empty() ? p.notes.empty() : p.notes.size() == 1 && p.notes[0].starts_with("the right hand swung a crate ") && p.notes[0].ends_with(says);
        if (ok) return;
        std::fprintf(stderr, "body feed: %zu notes, for \"%s\"\n", p.notes.size(), says.c_str());
        for (const auto& note : p.notes) std::fprintf(stderr, "  %s\n", note.c_str());
        std::exit(1);
    };
    const auto at = [](const char* reach, const char* gap) {
        return std::string(R"({"ok": true, "reach": )") + reach + R"(, "fighting": false, "touches": [0, 0], "gaps": [null, )" + gap + "]}";
    };
    const std::string free = R"("free", "cargo")";
    play(0, at("true", "140"), free, true, 0, "the nearest enemy 1.4 m from it: the game strikes with it");
    play(7, at("true", "140"), free, true, 0, "the game strikes with it");
    play(3, at("true", "140"), free, false, 0, "asked for, and the game began no blow");
    play(3, at("false", "260"), free, true, 0, "2.6 m from it: nobody in reach");
    play(3, at("true", "140"), free, true, 1, "the other hand was on its trigger");
    play(3, at("false", "800"), free, true, 0, "");
    play(3, at("false", "null"), free, true, 0, "");
}
#endif

}  // namespace

int main() {
    Synthetic();
#ifdef DS2VR_WITH_REPLAYS
    Notes();
    Carried();
    OtherTrigger();
    His();
#endif
    return 0;
}
