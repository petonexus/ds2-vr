// A hand takes a loose piece by its handle or by an edge, through the real src/ds2/hand_cargo.cpp and src/ds2/cargo_hold.cpp.
#include "cargo_game.h"

using namespace cargo_game;

namespace {

constexpr float kFrame = 1000.f / 72;

core::Quat Turned(Vec3 axis, float angle) {
    const float s = std::sin(angle / 2);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(angle / 2)};
}

float Apart(const core::Pose& a, const core::Pose& b) {
    float most = 0;
    for (const Vec3 p : {Vec3{}, Vec3{.5f, 0, 0}, Vec3{0, .5f, 0}, Vec3{0, 0, .5f}})
        most = std::max(most, core::Length(core::Placed(a, {{}, p}).position - core::Placed(b, {{}, p}).position));
    return most;
}

core::Pose In(const core::Pose& parent, const core::Pose& pose) {
    const auto back = core::Conjugate(parent.orientation);
    return {core::Multiply(back, pose.orientation), core::Rotate(back, pose.position - parent.position)};
}

// A case of 50 x 40 x 30 cm, 60 cm in front of the player, with its handle in the middle of the top.
struct Scene {
    Session session;
    Piece& piece;
    Controller& hand;
    const core::Pose folded{Turned({0, 1, 0}, .5f), {0, 0, .17f}};

    explicit Scene(core::Quat turn = Turned({0, 0, 1}, .4f)) : piece(session.game.Add(77, kNormal, {.2f, .6f, 1})), hand(session.controllers[1]) {
        session.game.hangs = true;
        session.game.hook.offset[3] = {.08f, .01f, -.02f, 1};
        piece.Turn(turn);
        piece.model.Put(1, folded);
        Run(20);
    }
    void Run(int frames) { for (int i = 0; i < frames; ++i) session.Frame(kFrame); }
    Vec3 At(Vec3 own) const { return core::Placed(piece.pose(), {{}, own}).position; }
    core::Pose wrist() const { return {hand.turn, hand.at + hand.short_by}; }  // that is drawn, with its palm at the joint
    // Closes the hand at a point of the piece and waits for the game's animation. Whether the piece came.
    bool Take(Vec3 own) {
        hand.at = At(own);
        hand.turn = Turned({.6f, 0, .8f}, .9f);
        Run(20);
        hand.grip = 1;
        Run(10);
        return piece.slot() == session.game.hands[1].slot;
    }
    void Carry() {
        for (int i = 0; i < 40; ++i) {
            hand.at = hand.at + Vec3{-.004f, .003f, .006f};
            hand.turn = core::Multiply(Turned({0, .6f, .8f}, .02f), hand.turn);
            Run(1);
        }
    }
    // How far a point of the piece is from the palm that is drawn, and how far the handle is from where the game hangs it.
    float Off(Vec3 own) const { return core::Length(At(own) - wrist().position); }
    float OffTheHook() const {
        return Apart(core::Placed(piece.pose(), folded), core::Placed(wrist(), PoseOf(session.game.hook.offset)));
    }
    std::string Report() const { return ds2::HandCargoReport(); }
};
constexpr Vec3 kEdge{.25f, .1f, .15f};  // on the box, so what a hand takes there is this very point

void ByAnEdge() {
    g_case = "by an edge";
    Scene scene;
    const Vec3 edge{.24f, .1f, .17f};
    scene.hand.at = scene.At(edge);
    scene.hand.turn = Turned({.6f, 0, .8f}, .9f);
    // The hand is 2 cm above the edge, which comes into the palm. The turn stays.
    auto lies = scene.piece.pose();
    lies.position = lies.position + scene.At(edge) - scene.At({.25f, .1f, .15f});
    const auto taken = In(scene.wrist(), lies);
    Check(scene.Report().find("\"let_go\": null, \"strays_placed\": null, \"strays_posed\": null, \"piece\": null") != std::string::npos,
          "what nothing measured is not zero");
    Check(scene.Take(edge), "the hand takes the piece");
    Check(Apart(In(scene.wrist(), scene.piece.pose()), taken) < .001f, "it keeps its turn, with the edge in the palm");
    scene.piece.model.Put(1, {scene.folded.orientation, {0, 0, .22f}});
    scene.Carry();
    // The game places the piece before the hand's own move of this frame.
    scene.Run(1);
    Check(Apart(In(scene.wrist(), scene.piece.pose()), taken) < .001f, "wherever the hand goes, with the handle folded out");
    scene.session.game.Hang(scene.piece, 2, scene.session.game.hook);  // the game's refresh
    scene.Run(1);
    Check(Apart(In(scene.wrist(), scene.piece.pose()), taken) < .001f, "and after the game hung it again by the handle");

    const auto seen = scene.piece.pose();
    scene.hand.grip = 0;
    double before = 0;
    for (int i = 0; i < 40 && scene.piece.freed_at < 0; ++i) scene.Run(1), before = scene.session.game.clock;
    Check(scene.piece.freed_at > 0 && before - scene.piece.freed_at < 50, "the open hand lets it go");
    Check(core::Length(scene.piece.freed_from - seen.position) < .001f, "from where it is seen");
    const auto right = scene.Report().substr(scene.Report().rfind("\"right\": {\"by_handle\""));
    Check(right.find("\"let_go\": 0.0") != std::string::npos, "and the report measured that");
}

// The arm that is drawn is too short for the ground. In the run S090, trial 002, the piece then floated beside the glove.
void ByAnEdgeOutOfReach() {
    g_case = "by an edge that the drawn arm does not reach";
    Scene scene;
    scene.hand.short_by = {.05f, -.1f, .22f};
    scene.hand.turn = Turned({.6f, 0, .8f}, .9f);
    const auto lay = scene.piece.pose().orientation;
    const auto taken = core::Multiply(core::Conjugate(scene.hand.turn), lay);
    Check(scene.Take(kEdge), "the hand takes the piece");
    Check(scene.Off(kEdge) < .001f, "its edge comes into the glove");
    scene.hand.short_by = {};
    scene.Carry();
    scene.Run(1);
    Check(scene.Off(kEdge) < .001f, "and stays there where the arm reaches");
    const auto now = core::Multiply(core::Conjugate(scene.hand.turn), scene.piece.pose().orientation);
    Check(Apart({now, {}}, {taken, {}}) < .001f, "with the turn that it had in the hand");
}

void ByTheHandle() {
    g_case = "by the handle";
    Scene scene;
    Check(scene.Take({.05f, .04f, .2f}), "the hand takes the piece");
    scene.Carry();
    scene.Run(1);
    Check(scene.OffTheHook() < .001f, "the handle is where the game puts it, on its hook");
}

void FromTheFirstFrame() {
    g_case = "in the first frame in the hand";
    Scene scene;
    scene.hand.at = scene.At(kEdge);
    scene.hand.turn = Turned({.6f, 0, .8f}, .9f);
    scene.Run(20);
    scene.hand.grip = 1;
    for (int i = 0; i < 20 && !scene.piece.placings; ++i) scene.Run(1);
    Check(scene.piece.placings > 0 && scene.Off(kEdge) < .001f, "the edge is in the glove already");
}

// The game names the handle only as a piece enters a slot. Whatever the mod took from the mover has to be back when it goes.
void AfterTheMod() {
    g_case = "when the mod stops";
    Scene scene;
    Check(scene.Take(kEdge) && scene.Off(kEdge) < .001f, "with a piece held by its edge");
    scene.session.Unload();
    scene.Run(2);
    Check(scene.OffTheHook() < .001f, "the game holds it by the handle again");
}

void AWrongReading() {
    g_case = "a hand that reads as empty";
    Scene scene;
    Check(scene.Take(kEdge), "holds a piece by its edge");
    scene.session.misread = true;
    scene.Run(1);
    scene.session.misread = false;
    scene.Run(3);
    Check(scene.Off(kEdge) < .001f, "and still does after one such reading");
    Check(scene.Report().find("\"let_go\": 0") == std::string::npos, "which was no release");
    scene.session.misread = true;
    scene.Run(3);
    Check(scene.OffTheHook() < .001f, "but leaves it to the game, by the handle, after two");
}

void InOneCall() {
    g_case = "a piece that swings";
    Scene scene;
    Field<std::uint8_t>(scene.piece.mover.at(), 0x485) = 1;
    Check(scene.Take(kEdge), "comes into the hand");
    scene.Run(5);
    const int before = scene.piece.placings;
    scene.Run(10);
    Check(scene.piece.placings == before + 10, "is placed once in each frame");
    Check(scene.Off(kEdge) < .001f, "and hangs still in a still hand");
}

void ThatNeverCame() {
    g_case = "a piece that never came to the other hand";
    Scene scene;
    auto& other = scene.session.controllers[0];
    other.at = scene.At({-.25f, .1f, .15f});
    scene.Run(20);
    other.grip = 1;
    auto& hand = scene.session.game.hands[0];
    for (int i = 0; i < 20 && !hand.arriving; ++i) scene.Run(1);
    Check(hand.arriving, "is asked for");
    hand.arriving = 0;
    Field<std::uint64_t>(hand.pickup(), 0x78) = decima::kNoPiece;
    other.grip = 0;
    other.at = {-.6f, .1f, 1.2f};
    scene.Run(20);
    Check(scene.Take(kEdge), "is taken by this one");
    Check(scene.Off(kEdge) < .001f, "by the edge");
}

void NotByAFace() {
    g_case = "the middle of a face";
    Scene scene;
    scene.piece.model.Put(1, {{}, {-.12f, .08f, .17f}});  // the hand is 17 cm from its handle
    Check(!scene.Take({.14f, -.11f, .17f}), "holds nothing");
    Check(scene.Report().find("the middle of a face") != std::string::npos, "and the report says why");
    scene.hand.grip = 0;
    scene.Run(20);
    Check(scene.Take({.22f, -.11f, .17f}), "the edge beside it does");
}

void WithoutAHandle() {
    g_case = "without a handle";
    Scene scene;
    Field<std::int32_t>(scene.piece.resource.at(), 0x50) = 0;
    Check(scene.Take({.14f, -.11f, .17f}), "a face holds as before");
}

void ANeighbour() {
    g_case = "a neighbour's handle";
    Scene scene({});
    // The hand is on the side of the first case, by its edge. The handle of the other is nearer to the hand than that edge.
    auto& other = scene.session.game.Add(78, kNormal, {.2f + .25f + .15f + .25f, .6f, 1});
    other.model.Put(1, {{}, {-.30f, .1f, .1f}});
    Check(scene.Take({.29f, .1f, .1f}), "the piece that the hand touches comes");
    Check(!other.slot(), "and the other stays");
}

void OnTopOfAnother() {
    g_case = "a case on a larger one";
    // The palm rests on the lower case, away from its edges and its handle.
    const auto take = [](Vec3 upper, Vec3 handle, Vec3 palm = {.14f, -.11f, .17f}) {
        Scene scene({});
        scene.piece.model.Put(1, {{}, {-.12f, .08f, .17f}});
        auto& other = scene.session.game.Add(78, kNormal, upper);
        other.model.Put(1, {{}, handle});
        Check(!scene.Take(palm), "the face of the lower one holds nothing");
        return other.slot() == scene.session.game.hands[1].slot;
    };
    Check(take({.03f, .6f, 1.30f}, {.27f, -.11f, -.13f}), "the one that stands 6 cm beside the hand comes by its handle");
    Check(!take({.34f, .49f, 1.44f}, {0, 0, .1f}), "and one 12 cm away, only within reach, stays");
    // A case of the same size with its side against this one and its handle far from the hand: its nearest point is its edge.
    Check(!take({.70f, .6f, 1}, {.2f, .1f, .17f}, {.162f, -.11f, .17f}),
          "the case that stands level beside the lower one stays, 9 cm from the hand");
}

void OnTheBack() {
    g_case = "on its way to the back";
    Scene scene;
    Check(scene.Take({.24f, .1f, .17f}), "the hand takes the piece");
    scene.session.game.body.Put(3, {{}, {0, -.3f, 1.4f}});
    scene.session.game.Hang(scene.piece, 3, {});
    scene.Run(2);
    Check(Apart(core::Placed(scene.piece.pose(), scene.folded), {{}, {0, -.3f, 1.4f}}) < .001f, "the game's own way holds there");
}

void WithoutTheHeadset() {
    g_case = "without the headset";
    Scene scene;
    Check(scene.Take(kEdge) && scene.Off(kEdge) < .001f, "with a piece held by its edge");
    for (bool* gone : {&scene.session.game.steered, &scene.session.game.other_camera}) {
        *gone = !*gone;
        scene.Run(3);
        Check(scene.OffTheHook() < .001f, "the game's own hand holds it by the handle");
        *gone = !*gone;
        scene.Run(3);
        Check(scene.Off(kEdge) < .001f, "and the tracked hand has the edge again");
    }
}

void SwappedByTheGame() {
    g_case = "a piece that the game swaps for another";
    Scene scene;
    auto& game = scene.session.game;
    auto& other = game.Add(78, kNormal, {-1.2f, .6f, 1});
    other.model.Put(1, scene.folded);
    Check(scene.Take(kEdge), "the hand takes the first");
    // The hook on the back is within reach of the hand, as when he reaches behind himself.
    const core::Pose back{{}, scene.hand.at + Vec3{0, 0, .1f}};
    game.body.Put(3, back);
    game.Hang(scene.piece, 3, {});
    game.Place(game.hands[1], &other);
    scene.Run(4);
    Check(Apart(core::Placed(scene.piece.pose(), scene.folded), back) < .001f, "the first one stays on its hook");
}

// A hand that closes 40 cm over the case and comes down on it within the time that a close may wait.
void AFistThatHasTheEdge() {
    for (const bool edge : {false, true}) {
        g_case = edge ? "a fist that pulls at an edge past a case" : "a fist that comes down on a case";
        Scene scene;
        const auto case_top = scene.At(kEdge);
        scene.hand.turn = Turned({.6f, 0, .8f}, .9f);
        scene.hand.at = case_top + Vec3{0, 0, .40f};
        scene.Run(20);
        scene.hand.grip = 1;
        scene.hand.elsewhere = edge;
        for (int i = 0; i < 12; ++i) scene.hand.at = scene.hand.at + Vec3{0, 0, -.40f / 12}, scene.Run(1);
        scene.Run(12);
        Check((scene.piece.slot() == scene.session.game.hands[1].slot) == !edge, edge ? "the case stays where it is" : "it takes the case");
        if (!edge) continue;
        scene.hand.grip = 0;
        scene.hand.elsewhere = false;
        scene.Run(20);
        Check(scene.Take(kEdge), "and the next close takes it");
    }
}

// A crate taken with the grip button can strike while the button stays down.
void ToSwing() {
    g_case = "to swing at somebody";
    Scene scene;
    const auto sample = [] { return ds2::UpdateCargoSample(GetTickCount64(), {}); };
    scene.hand.at = scene.At(kEdge);
    scene.hand.turn = Turned({.6f, 0, .8f}, .9f);
    scene.Run(20);
    scene.hand.grip = 1;
    bool came = false;
    for (int i = 0; i < 20 && scene.piece.slot() != scene.session.game.hands[1].slot; ++i) {
        scene.Run(1);
        if (scene.piece.slot() == scene.session.game.hands[1].slot) break;
        came |= sample().reserved[1];
        Check(!sample().held[1], "a piece that is still on its way is not in the hand");
    }
    Check(came, "and the hand is taken while it comes");
    scene.Run(12);
    for (const float trigger : {0.f, 1.f}) {
        scene.hand.trigger = trigger;
        scene.Carry();
        const auto now = sample();
        Check(!now.reserved[1] && now.held[1] == 77, "the closed Grip holds the very piece that a swing takes");
    }
    scene.hand.trigger = 0;
    scene.hand.grip = 0;
    scene.Run(40);
    Check(!sample().held[1] && !sample().reserved[1], "and an open hand has none");
}

}  // namespace

int main() {
    ToSwing();
    OnTopOfAnother();
    ByAnEdge();
    ByAnEdgeOutOfReach();
    ByTheHandle();
    FromTheFirstFrame();
    AfterTheMod();
    AWrongReading();
    InOneCall();
    ThatNeverCame();
    NotByAFace();
    WithoutAHandle();
    ANeighbour();
    OnTheBack();
    WithoutTheHeadset();
    SwappedByTheGame();
    AFistThatHasTheEdge();
    return 0;
}
