// A hand that picks one of the game's prompts, from the poses of the controllers to the button that the game gets.
#include "body_fixture.h"

#include <array>
#include <initializer_list>
#include <string>

namespace {

using core::PromptButton;
constexpr core::Prompt kTruck{168, 5, PromptButton::X, false, true}, kWater{331, 0x118, PromptButton::Y, false, true};
constexpr core::Prompt kRepair{193, 0x48, PromptButton::B, true, true};
constexpr int kFace = core::kPadA | core::kPadB | core::kPadX | core::kPadY;

struct Rig {
    Game game;
    std::string uses = R"("free", "free")", more = R"(, "backpack": true)";
    xr::BodyFeed feed{[this](const std::string& request) {
        if (request.starts_with("fists")) return std::string(R"({"ok": true, "reach": false, "fighting": false, "touches": [0, 0]})");
        if (!request.starts_with("arms sample")) return game.Reply(request);
        game.requests.push_back(request);
        return R"({"ok": true, "near": )" + game.nearby + R"(, "weapon": )" + (game.armed ? "true" : "false") +
               R"(, "aim": false, "vehicle": false)" + more + R"(, "hands": [)" + uses + "]}";
    }};
    xr::ControllerFrame c;
    std::optional<core::PromptList> prompts;
    std::array<core::Pose, 2> grips{};
    std::uint64_t tick = 100;
    int all = 0, felt = 0;  // the buttons, and the hands that had a tick with the left one in bit 0, since the last Clear

    explicit Rig(std::initializer_list<core::Prompt> offered) {
        c.focused = true;
        c.input.left = c.input.right = {.active = true, .thumb_known = true};
        for (std::size_t side = 0; side < 2; ++side) Put(side, .2f, -.7f, 0);
        std::string why;
        Check(feed.Begin(100, 600000, why), "take the pad");
        prompts.emplace();
        for (const auto& prompt : offered) prompts->Add(prompt);
        Run(600);
        Check(!all, "arms that hang press nothing");
        feed.TakeTicks();
    }
    void Put(std::size_t side, float out, float up, float ahead) { grips[side] = {{}, core::Vec3{side ? out : -out, 1.7f + up, -ahead}}; }
    void Close(std::size_t side, float squeeze) { (side ? c.input.right : c.input.left).squeeze = squeeze; }
    void Clear() { all = felt = 0; }
    void Frame1() {
        game.requests.clear();
        feed.SetUseOffer(core::UseOffer::Tap);  // the X of before is there all the time
        feed.SetPrompts(prompts);
        for (std::size_t side = 0; side < 2; ++side) (side ? c.pose.right : c.pose.left).grip = {true, true, grips[side]};
        feed.Send(Frame(tick += 11), c);
        all |= Buttons(game);
        const auto ticks = feed.TakeTicks();
        felt |= (ticks.left.amplitude > 0 ? 1 : 0) | (ticks.right.amplitude > 0 ? 2 : 0);
    }
    void Run(unsigned ms) { for (unsigned t = 0; t < ms; t += 11) Frame1(); }
    // The right hand goes out open, down by so much, and closes for so long.
    int Reach(float down = 0, unsigned closed = 400) {
        Close(1, 0);
        Put(1, .15f, -.2f, .5f);
        Run(300);
        for (int i = 1; i <= 30; ++i) Put(1, .15f, -.2f - down * static_cast<float>(i) / 30, .5f), Frame1();
        Run(300);
        const int felt_before = felt;
        Clear();
        Close(1, 1);
        Run(closed);
        felt = felt_before;
        return all & kFace;
    }
};

void Picks() {
    Rig none({});
    Check(!none.Reach(), "nothing offered, nothing pressed, whatever the X of before says");
    Rig before({});
    before.prompts.reset();
    Check(before.Reach() == core::kPadX, "without a word on the prompts the hand has that X");
    Rig one({kWater});
    Check(one.Reach() == core::kPadY && !one.felt, "one prompt is answered by its button, with no list and no tick on the way");
    Rig first({kTruck, kWater, kRepair});
    Check(first.Reach() == core::kPadX, "of several the first");
    Rig second({kTruck, kWater, kRepair});
    Check(second.Reach(.13f) == core::kPadY && second.felt == 2, "or the one further down, which that hand alone felt");
    Rig third({kTruck, kWater, kRepair});
    Check(third.Reach(.25f, 1500) == core::kPadB && (Buttons(third.game) & core::kPadB), "one that wants to be held is held");
    third.Close(1, 0);
    third.Run(100);
    Check(!(Buttons(third.game) & core::kPadB), "until the hand opens");
}

void WaitsForSafety() {
    auto shown = kRepair;
    shown.ready = false;
    Rig rig({kTruck, shown});
    Check(!rig.Reach(.13f, 1000), "a prompt that may not be pressed is not, and no other one in its place");
}

void OtherThings() {
    for (const auto* nearby : {"[false, true]", "[true, false]"}) {
        Rig cargo({kTruck, kWater});
        cargo.game.nearby = nearby;
        Check(!cargo.Reach(), "a piece of cargo beside a hand comes first");
        Check(!cargo.feed.prompt_pick().shown(), "and there is no list");
    }
    Rig offered({kTruck, kWater});
    offered.more += R"(, "offered": [false, true])";
    Check(!offered.Reach(), "as does one that the game offers to it");
    Rig box({kTruck, kWater});
    box.uses = R"("cargo", "free")";
    box.Close(0, 1);
    Check(box.Reach(.13f) == core::kPadY, "with a box in the left hand the right one picks and presses");
    Rig full({kTruck, kWater});
    full.uses = R"("free", "cargo")";
    Check(!full.Reach(), "the hand that has the box does not");
    Rig gun({kTruck, kWater});
    gun.game.armed = true;
    Check(!gun.Reach(), "nor one with a gun out");
}

}  // namespace

int main() {
    Picks();
    WaitsForSafety();
    OtherThings();
    std::puts("body prompts: ok");
}
