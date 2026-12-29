// From the looks at the pad to the hand and to the drawn list: what is believed, what waits for an enemy, and where the list stands.
#include "ds2/prompt_watch.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <optional>
#include <string>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "prompt watch: %s\n", why);
    std::exit(1);
}

using core::PromptButton;
constexpr core::Prompt kTruck{168, 5, PromptButton::X, false, true}, kWater{331, 0x118, PromptButton::Y, false, true};
constexpr core::Prompt kRepair{193, 0x48, PromptButton::B, true, true};

core::PromptList List(std::initializer_list<core::Prompt> prompts) {
    core::PromptList list;
    for (const auto& prompt : prompts) list.Add(prompt);
    return list;
}
core::Prompt Dim(core::Prompt prompt) {
    prompt.ready = false;
    return prompt;
}

std::atomic<double> g_pick = 1;

struct Player {
    ds2::PromptWatch watch;
    std::uint64_t now = 1000;
    std::string fists = R"({"ok": true, "reach": false, "fighting": false, "touches": [0, 0]})";
    int asked = 0;

    Player() { ds2::PromptWatch::pick = &g_pick; }
    void Look(const std::optional<core::PromptList>& look) {
        now += 40;
        watch.Look(now, look, 0, [&](const std::string& request) { return asked += request.starts_with("fists"), fists; });
    }
    std::optional<core::PromptList> Offered(bool walks = true) const { return watch.Offered(walks, now); }
};

void Believes() {
    Player p;
    Check(p.Offered() == List({}), "nothing yet");
    p.Look(List({kTruck, kWater}));
    Check(p.Offered() == List({}), "one look is not believed");
    p.Look(List({kTruck, kWater}));
    Check(p.Offered() == List({kTruck, kWater}), "two are");
    p.Look(List({kTruck}));
    p.Look(List({kTruck, kWater}));
    p.Look({});
    Check(p.Offered() == List({kTruck, kWater}), "a look that misses one, or proves nothing, changes nothing");
    Check(!p.asked, "without a prompt on B nobody asks for enemies");
    p.Look(List({kTruck, Dim(kWater)}));
    Check(p.Offered() == List({kTruck, Dim(kWater)}), "but one that is not safe to press any more is so at once");
    Check(p.Offered(false) == List({}), "nothing is offered to one who does not walk");
    p.now += 250;
    Check(p.Offered() == List({}), "nor once nobody looks any more");
    p.Look(List({}));
    p.Look(List({}));
    Check(p.Offered() == List({}), "and an empty pad offers nothing");
    g_pick = 0;
    Check(!p.Offered(), "with the switch off the hand has the X of before");
    g_pick = 1;
}

void Enemies() {
    const struct {
        const char* fists;
        bool ready;
        const char* why;
    } cases[] = {
        {R"({"ok": true, "reach": false, "fighting": false, "touches": [0, 0]})", true, "with nobody near B may be pressed"},
        {R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})", false, "with an enemy near it is only shown"},
        {R"({"ok": true, "reach": false, "fighting": true, "touches": [0, 0]})", false, "as in a fight"},
        {R"({"ok": true, "fighting": false, "touches": [0, 0]})", false, "as when the game's list of enemies is not known to work"},
        {R"({"ok": false})", false, "or does not answer"},
    };
    for (const auto& one : cases) {
        Player p;
        p.fists = one.fists;
        for (int i = 0; i < 2; ++i) p.Look(List({kTruck, kRepair}));
        Check(p.Offered() == List({kTruck, one.ready ? kRepair : Dim(kRepair)}), one.why);
        Check(p.asked == 2, "it asks once for a look");
    }
    Player comes;
    for (int i = 0; i < 2; ++i) comes.Look(List({kRepair}));
    comes.fists = R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})";
    comes.Look(List({kRepair}));
    Check(comes.Offered() == List({Dim(kRepair)}), "an enemy who comes takes B away at once");
}

void Stands() {
    Player p;
    for (int i = 0; i < 2; ++i) p.Look(List({kTruck, kWater}));
    const core::Pose head{{}, {0, 1.6f, 0}};
    core::EyePair eyes{head, head};
    core::PromptPick hand;
    core::SignHands hands;
    for (auto& each : hands) each.free = true, each.curl = {0, 0, 0};
    hands[0].grip = core::Pose{{}, {-.2f, .9f, 0}};
    std::uint64_t now = 0;
    const auto frames = [&](float up, bool closed, int count) {
        hands[1].grip = core::Pose{{}, {.15f, 1.6f + up, -.5f}};
        hands[1].curl = closed ? core::HandCurl{0, 1, 1} : core::HandCurl{0, 0, 0};
        for (int i = 0; i < count; ++i) hand.Follow(now += 11, head, core::FloorAxesOf(head), hands, *p.Offered(), true);
        p.watch.Place(hand, eyes, true);
    };
    p.watch.Place(hand, eyes, true);
    Check(!p.watch.shown(), "no hand, no list");
    frames(-.2f, false, 20);
    Check(p.watch.shown(), "the list comes with the hand");
    render::PanelUi ui;
    for (int i = 0; i < 4; ++i) ui.Frame({}, {});
    std::uint32_t width = 0, height = 0;
    const auto plane = p.watch.Draw(ui, width, height);
    const auto first = ui.picture();
    Check(width == render::kPromptsWidth && height == render::PromptsHeight(2) && plane.pose.position.z < -.8f, "it stands before him, two rows high");
    eyes = {{{}, {1, 1.6f, 0}}, {{}, {1, 1.6f, 0}}};
    frames(-.33f, false, 20);
    const auto still = p.watch.Draw(ui, width, height);
    Check(still.pose.position.x == plane.pose.position.x && ui.picture() != first, "it stays there, and the lit row goes with the hand");
    frames(-.33f, true, 20);
    Check(!p.watch.shown(), "the press closes it");
    frames(-.33f, false, 40);
    Check(p.watch.shown(), "a new reach opens it again");
    p.watch.Place(hand, eyes, false);
    Check(!p.watch.shown(), "a menu closes it");
    p.Look(List({kTruck, kWater}));
    const auto status = ds2::PromptsJson();
    for (const auto* part : {R"("on": true)", R"("button": "Y", "function": 331, "key": 280, "hold": false, "ready": true, "name": "")", R"("opened": 2)", R"("pressed": 1)"})
        if (status.find(part) == status.npos) std::fprintf(stderr, "%s\n", status.c_str()), Check(false, part);
}

}  // namespace

int main() {
    Believes();
    Enemies();
    Stands();
    std::puts("prompt watch: ok");
}
