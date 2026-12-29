// What the thread of the game and the one that draws know of the player's body in a scene: when his head is left out, and what one lost
// reading of his pose does.
#include "ds2/scene_self.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

#include "ds2/scene_eyes.h"

namespace {

using ds2::SceneSelf;
using ds2::SceneWay;
constexpr std::uint64_t kStep = 33;
const int kHim = 1, kAnother = 2;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scene self: %s\n", why);
    std::exit(1);
}

decima::ViewFrustum Film() { return {{3, 0, 1.6}, {0, -1, 0}, {1, 0, 0}, {0, 0, 1}, .3f, 1000, .2f, -.2f, -.3f, .3f, 0}; }

// The head at the origin, 1.6 m up, turned to the left in degrees.
decima::SceneBody His(float left = 0) {
    const float a = left * std::numbers::pi_v<float> / 180;
    return {&kHim, true, false, decima::SceneBody::Trunk{{0, 0, 1.6}, {std::cos(a), std::sin(a), 0}, {-std::sin(a), std::cos(a), 0}, {0, 0, 1}}};
}

decima::SceneBody Lost() {
    auto body = His();
    body.trunk.reset();
    return body;
}

SceneSelf::View From(SceneWay seen, double away, std::uint64_t at) { return {seen, {3, 0, 1.6}, {away, 0, 1.6}, at}; }

// R41-03 of the review of 26 December 2026: a question of the game brings the window, and a wide shot there showed him without a head.
void Window() {
    SceneSelf self;
    std::uint64_t now = 1000;
    const auto inside = [&] {
        self.Want(SceneWay::Eyes);
        self.Show(From(SceneWay::Eyes, .1, now));
        self.Read(His(), now += kStep);
    };
    inside();
    Check(self.headless() == &kHim, "eyes in his head leave it out");
    self.Want(SceneWay::Window);
    Check(!self.headless(), "the window asks for it back at once");
    self.Read(His(), now += kStep);
    Check(!self.headless(), "and a reading made there does not take it by the last picture of before");
    inside();
    Check(self.headless() == &kHim, "his eyes again, and it goes again");
    self.Show(From(SceneWay::Window, .1, now));
    Check(!self.headless(), "a picture for the window brings it back too, whatever is wanted");
    self.Read(His(), now += kStep);
    Check(!self.headless(), "and it stays");
    inside();
    self.Read(His(), now += SceneSelf::kFreshMs + kStep);
    Check(!self.headless(), "with no picture of a pair any more, the one of the game has his head");
    self = {};
    self.Read(His(), now);
    Check(!self.headless(), "outside a scene there is nothing to leave out");
}

// R41-52 of the review of 26 December 2026: pairs that end give way to the game's own picture, which is the film's and has his head in it.
void Fallen() {
    for (const auto way : {SceneWay::Eyes, SceneWay::Around}) {
        SceneSelf self;
        std::uint64_t now = 1000;
        self.Want(way);
        self.Read(His(), now);
        Check(!self.headless(), "a pair that was refused before any went out leaves nothing out");
        self.Show(From(way, .1, now));
        self.Read(His(), now += kStep);
        Check(self.headless() == &kHim, "eyes in his head leave it out");
        self.Fall();
        Check(!self.headless(), "the game's own picture has it back at once");
        self.Read(His(), now += kStep);
        Check(!self.headless() && self.Body(now), "and a reading made before the next pair does not take it, while his body is followed as ever");
        self.Show(From(way, .1, now));
        self.Read(His(), now += kStep);
        Check(self.headless() == &kHim, "the next pair takes it again");
    }
}

// Around him he leans into a head beside the camera and out of it.
void Lean() {
    SceneSelf self;
    std::uint64_t now = 1000;
    self.Want(SceneWay::Around);
    const auto at = [&](double away) {
        self.Show(From(SceneWay::Around, away, now += kStep));
        self.Read(His(), now);
        return self.headless() != nullptr;
    };
    Check(!at(.65) && at(.40) && at(.55) && !at(.65) && !at(.55), "within half a metre of his eyes, and a little more to bring it back");
    Check(at(.3), "near once more");
    self.Show(From(SceneWay::Around, 4, now));
    Check(!self.headless(), "a cut that takes him away brings it back with its own picture");
}

// R41-07: a pose that could not be read once.
void LostOnce() {
    const auto begin = [](SceneSelf& self, ds2::SceneEyes& eyes) {
        self.Want(SceneWay::Eyes);
        self.Read(His(), 1000);
        Check(eyes.Follow(Film(), self.Body(1000), true, 1000).has_value(), "his eyes at a cut");
        self.Show(From(SceneWay::Eyes, .1, 1000));
        self.Read(His(), 2000);
        Check(eyes.Follow(Film(), self.Body(2000), false, 2000)->light == 1, "in full light");
        self.Show(From(SceneWay::Eyes, .1, 2000));
    };
    {
        SceneSelf self;
        ds2::SceneEyes eyes;
        begin(self, eyes);
        self.Read(Lost(), 2033);
        const auto held = eyes.Follow(Film(), self.Body(2033), false, 2033);
        Check(held && !held->moved && held->light == 1 && self.headless() == &kHim, "one lost pose changes nothing");
        self.Read(His(60), 2066);
        const auto back = eyes.Follow(Film(), self.Body(2066), false, 2066);
        Check(back && !back->moved && back->light == 1 && back->view.axis_forward == held->view.axis_forward, "nor does it turn him when the body is back");
        self.Read(Lost(), 2099);
        Check(self.Body(2099)->trunk.has_value(), "a later one is one again");
        self.Read(Lost(), 2132);
        Check(!self.Body(2132)->trunk && !self.headless() && !eyes.Follow(Film(), self.Body(2132), false, 2132), "the second in a row ends it");
    }
    // What is more than a lost pose has its say at once.
    const auto ends = [&](decima::SceneBody body, bool cut, std::uint64_t at) {
        SceneSelf self;
        ds2::SceneEyes eyes;
        begin(self, eyes);
        self.Read(body, at);
        return !eyes.Follow(Film(), self.Body(at), cut, at);
    };
    auto loose = Lost(), hidden = Lost(), other = Lost();
    loose.bound = false, hidden.hidden = true, other.player = &kAnother;
    Check(!ends(Lost(), false, 2033) && ends(Lost(), true, 2033), "a cut");
    Check(ends(loose, false, 2033) && ends(hidden, false, 2033) && ends(other, false, 2033), "a body let go, hidden, or of somebody else");
    Check(ends(Lost(), false, 2001 + SceneSelf::kHoldMs), "and a pose too old");
    {
        SceneSelf self;
        ds2::SceneEyes eyes;
        begin(self, eyes);
        self.Read(Lost(), 2090);
        Check(self.Body(2000 + SceneSelf::kHoldMs) && !self.Body(2001 + SceneSelf::kHoldMs), "its age is that of the pose, not of the reading that kept it");
        self.Show(From(SceneWay::Eyes, .1, 2001 + SceneSelf::kHoldMs));
        Check(!self.headless(), "and his head is not left out any longer than that");
    }
    SceneSelf self;
    ds2::SceneEyes eyes;
    begin(self, eyes);
    self.Read(std::nullopt, 2033);
    Check(!self.Body(2033) && !self.headless(), "or no player at all");
}

}  // namespace

int main() {
    Window();
    Fallen();
    Lean();
    LostOnce();
    std::puts("scene self: all passed");
}
