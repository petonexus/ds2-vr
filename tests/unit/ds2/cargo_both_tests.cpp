// A piece in both hands, handed from one to the other, and left on a limb, through the real src/ds2/hand_cargo.cpp and
// src/ds2/cargo_hold.cpp.
#include "cargo_game.h"

using namespace cargo_game;

namespace {

constexpr float kFrame = 1000.f / 72;
constexpr std::size_t kBoxAt = 0x170;  // of a piece, in its entity

core::Quat Turned(Vec3 axis, float angle) {
    const float s = std::sin(angle / 2);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(angle / 2)};
}

// A case of 50 x 40 x 30 cm in front of the player, with its handle in the middle of the top.
struct Scene {
    Session session;
    Piece& piece;
    std::array<Controller, 2>& hands;

    Scene() : piece(session.game.Add(77, kNormal, {0, .5f, .8f})), hands(session.controllers) {
        session.game.hangs = true;
        piece.model.Put(1, core::Pose{Turned({0, 1, 0}, .5f), {0, 0, .17f}});
        Run(20);
    }
    void Run(int frames) { for (int i = 0; i < frames; ++i) session.Frame(kFrame); }
    Vec3 At(Vec3 own) const { return core::Placed(piece.pose(), {{}, own}).position; }
    bool In(int side) const { return piece.slot() == session.game.hands[side].slot; }
    bool Has(std::string_view what) const { return ds2::HandCargoReport().find(what) != std::string::npos; }
    // Closes a hand at a point of the piece, from outside.
    void Close(int side, Vec3 own) {
        hands[side].at = At(own);
        Run(5);
        hands[side].grip = 1;
        Run(10);
    }
    void Move(int side, Vec3 by, int frames) {
        for (int i = 0; i < frames; ++i) hands[side].at = hands[side].at + by * (1.f / frames), Run(1);
    }
    void MoveBoth(Vec3 by, int frames) {
        for (int i = 0; i < frames; ++i) {
            for (auto& hand : hands) hand.at = hand.at + by * (1.f / frames);
            Run(1);
        }
    }
};
constexpr Vec3 kRightEnd{.26f, 0, .12f}, kLeftEnd{-.26f, 0, .12f};

void BothLiftIt(int first) {
    g_case = first ? "the right hand first" : "the left hand first";
    Scene scene;
    const int second = 1 - first;
    scene.Close(first, first ? kRightEnd : kLeftEnd);
    Check(scene.In(first), "the first hand takes it");
    scene.Close(second, second ? kRightEnd : kLeftEnd);
    scene.Run(30);
    Check(scene.In(first) && scene.Has("\"also\": \"77\""), "the other hand holds it too, and it stays in the first: " + ds2::HandCargoReport());
    scene.MoveBoth({0, -.10f, .4f}, 40);
    scene.Move(second, {0, 0, .15f}, 30);
    scene.Run(10);
    const float ends[]{core::Length(scene.At(kLeftEnd) - scene.hands[0].at), core::Length(scene.At(kRightEnd) - scene.hands[1].at)};
    Check(ends[0] < .05f && ends[1] < .05f, "both ends follow their hands: " + std::to_string(ends[0]) + " " + std::to_string(ends[1]));

    // The hand that had it opens. The other one goes on with it, and nothing jumps.
    const auto before = scene.piece.pose();
    scene.hands[first].grip = 0;
    scene.Run(1);
    for (int i = 0; i < 20; ++i) {
        scene.Run(1);
        Check(scene.piece.slot() != 0, "it never lies free on the way");
        Check(core::Length(scene.piece.pose().position - before.position) < .03f, "and it stays where it is");
    }
    Check(scene.In(second) && scene.session.game.hands[first].put_downs == 0, "the other hand has it now");
    scene.Move(first, {first ? .3f : -.3f, 0, 0}, 10);
    const auto held = scene.At({}) - scene.hands[second].at;
    scene.Move(second, {0, .1f, .1f}, 20);
    scene.Run(3);
    Check(core::Length(scene.At({}) - scene.hands[second].at - held) < .01f, "and carries it alone");
    scene.hands[second].grip = 0;
    scene.Run(80);
    Check(!scene.piece.slot(), "until it opens too");
    // Both hands are free again.
    scene.Close(first, first ? kRightEnd : kLeftEnd);
    Check(scene.In(first), "and can take it again: " + ds2::HandCargoReport());
}

void BothCloseAtOnce() {
    g_case = "both at once";
    for (const int apart : {0, 1, 3, 8}) {
        Scene scene;
        scene.hands[0].at = scene.At(kLeftEnd);
        scene.hands[1].at = scene.At(kRightEnd);
        scene.Run(5);
        scene.hands[1].grip = 1;
        if (apart) scene.Run(apart);
        scene.hands[0].grip = 1;
        scene.Run(30);
        Check((scene.In(0) || scene.In(1)) && scene.Has("\"also\": \"77\""),
              "one lifts it and the other holds it too, " + std::to_string(apart) + " frames later: " + ds2::HandCargoReport());
        const int has = scene.In(1);
        scene.hands[has].grip = 0;
        scene.Run(10);
        Check(scene.In(1 - has), "and keeps it");
    }
}

void OnlyWhereAHandHolds() {
    g_case = "the second hand";
    {
        Scene scene;
        scene.Close(1, kRightEnd);
        scene.Close(0, {0, -.20f, 0});  // the middle of the large front
        Check(!scene.Has("\"also\": \"77\""), "never holds the middle of a face");
        scene.Run(80);  // a squeeze still fresh may catch the edge of the piece as it falls past
        scene.hands[1].grip = 0;
        scene.Run(80);
        Check(!scene.piece.slot(), "so the piece goes down: " + ds2::HandCargoReport());
    }
    {
        Scene scene;
        scene.Close(1, kRightEnd);
        scene.hands[0].grip = 1;  // elsewhere, and only then to the piece
        scene.Run(40);
        scene.hands[0].at = scene.At(kLeftEnd);
        scene.Run(20);
        Check(!scene.Has("\"also\": \"77\""), "that comes closed holds nothing");
    }
    {
        Scene scene;
        scene.Close(1, kRightEnd);
        scene.Close(0, kLeftEnd);
        scene.Move(0, {-.4f, 0, 0}, 20);
        Check(!scene.Has("\"also\": \"77\"") && scene.In(1), "loses it when it goes away closed");
        const auto held = scene.At({}) - scene.hands[1].at;
        scene.Move(1, {0, 0, .1f}, 10);
        scene.Run(3);
        Check(core::Length(scene.At({}) - scene.hands[1].at - held) < .01f, "and the first hand carries it on");
        scene.hands[1].grip = 0;
        scene.Run(80);
        Check(!scene.piece.slot(), "and puts it down");
    }
}

// Two grips can move apart along the case without dropping it.
void HandsDrawApart() {
    g_case = "hands that draw apart";
    struct Try { float first, second, apart; };
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_cargo_spread.inl"
#else
    constexpr Try spreads[]{{.2f, 0, .15f}, {.2f, -.1f, .16f}, {.22f, -.12f, .14f}};
#endif
    for (const Try t : spreads) {
        for (const int side : {0, 1}) {
            Scene scene;
            const float out = side ? 1.f : -1.f;
            scene.Close(side, {out * t.first, -.20f, .15f});
            scene.Close(1 - side, {out * t.second, -.20f, .15f});
            Check(scene.Has("\"also\": \"77\""), "both hold it");
            const auto before = scene.piece.pose();
            for (int i = 0; i < 70; ++i) {
                const auto last = scene.At({});
                scene.Move(1 - side, {-out * t.apart / 70, 0, 0}, 1);
                Check(core::Length(scene.At({}) - last) < .01f, "it does not jump");
            }
            Check(scene.Has("\"also\": \"77\""), "and still do: " + ds2::HandCargoReport());
            Check(core::Length(scene.piece.pose().position - before.position) < .06f, "the hand slides along it");
            scene.hands[side].grip = 0;
            scene.Run(10);
            Check(scene.In(1 - side), "and has it when the first one opens");
        }
    }
}

// A gap in tracking must not prevent the next release.
void ClosedOverAGap() {
    g_case = "closed over a gap";
    for (const bool lost : {false, true}) {
        for (const bool both : {false, true}) {
            Scene scene;
            scene.Close(1, kRightEnd);
            scene.hands[1].tracked = !lost;
            scene.session.Frame(400);
            scene.hands[1].tracked = true;
            scene.Run(200);
            if (both) scene.Close(0, kLeftEnd);
            Check(scene.In(1), "it stays in the closed hand");
            scene.hands[1].grip = 0;
            scene.Run(40);
            Check(both ? scene.In(0) : !scene.piece.slot(), "and leaves it as it opens: " + ds2::HandCargoReport());
        }
    }
}

void OverByTheHandle() {
    g_case = "over by the handle";
    for (const int first : {0, 1}) {
        Scene scene;
        const Vec3 handle{0, 0, .17f};
        scene.Close(first, first ? kRightEnd : kLeftEnd);
        scene.Close(1 - first, handle + Vec3{first ? -.05f : .05f, 0, .10f});
        Check(scene.Has("\"also\": \"77\"") && scene.Has("\"by_edge\": 1"), "one at an edge, the other at the handle");
        scene.Run(20);
        scene.hands[first].grip = 0;
        for (int i = 0; i < 40; ++i) {
            const auto last = scene.At(handle);
            scene.Run(1);
            Check(core::Length(scene.At(handle) - last) < .04f, "it comes to the hand and does not jump there");
        }
        Check(scene.In(1 - first) && scene.Has("\"by_handle\": 1"), "the hand at the handle has it by the handle: " + ds2::HandCargoReport());
        Check(core::Length(scene.At(handle) - scene.hands[1 - first].at) < .005f, "which lies in it");
    }
}

struct Shoulder : Scene {
    int side;
    int requests = 0;
    Vec3 spot;

    explicit Shoulder(int which) : side(which) {
        session.game.Set(2, true);  // on foot in first person
        Close(side, side ? kRightEnd : kLeftEnd);
        Check(In(side), "the intended hand holds the case");
        ds2::TakeCargoFeel();
        const Vec3 shoulder{side ? .20f : -.20f, 0, 1.5f};
        session.shoulders[side] = shoulder;
        spot = shoulder + Vec3{0, -.08f, -.18f};
        session.game.stows = [this](Hand& hand, std::uint8_t kind) {
            Check(&hand == &session.game.hands[side] && kind == decima::kBackSlot, "the same hand asks for the backpack");
            ++requests;
            Field<std::uint8_t>(hand.holding.at(), 0xCC) |= 2;
            Field<std::uint8_t>(hand.holding.at(), 0x138) = kind;
            return true;
        };
    }
    void Bring(int frames = 20) {
        hands[side].at = spot;
        Run(frames);
    }
    ds2::CargoFeel Pulse() {
        const auto felt = ds2::TakeCargoFeel();
        Check(felt[1 - side] == ds2::CargoFeel::None, "the free hand is quiet");
        return felt[side];
    }
};

void ReadyToStow() {
    using ds2::CargoFeel;
    for (int side : {0, 1}) {
        g_case = "backpack, hand " + std::to_string(side);
        Shoulder scene(side);
        auto& hand = scene.hands[side];
        scene.Bring(4);
        Check(scene.Pulse() == CargoFeel::None, "crossing the shoulder does not mean the hand will rest there");
        scene.Run(12);
        Check(scene.Pulse() == CargoFeel::WouldStay, "one pulse when the case will fit, just behind the shoulder");
        scene.Run(60);
        Check(scene.Pulse() == CargoFeel::None && !scene.requests, "no repeated signal or transfer with Grip still held");
        hand.grip = 0;
        scene.Run(10);
        Check(scene.requests == 1 && scene.Pulse() == CargoFeel::None, "one request, no confirmation until the case arrives");
    }
    {
        g_case = "a full backpack";
        Shoulder scene(0);
        auto& game = scene.session.game;
        game.fits = [](std::uint8_t kind) { return kind != decima::kBackSlot; };
        scene.Bring(60);
        Check(scene.Pulse() == CargoFeel::None, "no signal if the pack will not take this case");
        game.fits = {};
        scene.Run(20);
        Check(scene.Pulse() == CargoFeel::WouldStay, "the hand feels the space when it becomes available");
        game.fits = [](std::uint8_t kind) { return kind != decima::kBackSlot; };
        scene.hands[0].grip = 0;
        scene.Run(4);
        Check(scene.Pulse() == CargoFeel::Blocked && !scene.requests, "check again on opening");
        scene.hands[0].at = {-.3f, .3f, 1.2f};
        scene.Run(60);
        Check(scene.In(0) && !game.hands[0].put_downs, "lowering the arm after a refusal keeps the case");
    }
    for (bool accepted : {false, true}) {
        g_case = "the native request does not queue";
        Shoulder scene(1);
        scene.session.game.stows = [&](Hand&, std::uint8_t) { ++scene.requests; return accepted; };
        scene.Bring();
        Check(scene.Pulse() == CargoFeel::WouldStay, "space before the native refusal");
        scene.hands[1].grip = 0;
        scene.Run(5);
        Check(scene.Pulse() == CargoFeel::Blocked && scene.requests == 1, "no confirmation from the return code alone");
        scene.hands[1].at = {.3f, .3f, 1.2f};
        scene.Run(60);
        Check(scene.In(1) && !scene.session.game.hands[1].put_downs, "no deferred drop when the request was not queued");
    }
    {
        g_case = "right on the edge";
        Shoulder scene(1);
        scene.spot.y = -.06f;
        scene.Bring();
        Check(scene.Pulse() == CargoFeel::None, "the signal leaves room for movement while the fingers open");
        scene.hands[1].grip = 0;
        scene.Run(3);
        Check(scene.requests == 1, "the same short reach can still stow without waiting for a signal");
    }
}

void OneSignalPerReach() {
    for (int side : {0, 1}) for (int fps : {30, 45, 60, 72, 90, 120, 144}) for (float lower : {0.f, .28f}) {
        g_case = "shoulder at " + std::to_string(fps) + " Hz, hand " + std::to_string(side) + ", lower " + std::to_string(lower);
        Shoulder scene(side);
        scene.session.shoulders[side]->z -= lower;
        scene.spot.z -= lower;
        int checks = 0, pulses = 0;
        scene.session.game.fits = [&](std::uint8_t kind) {
            if (kind == decima::kBackSlot) ++checks;
            return true;
        };
        const auto rest = [&] {
            const double ms = 1000. / fps;
            for (int i = 0; i < fps / 2; ++i) {
                scene.hands[side].at = scene.spot + Vec3{i % 2 ? .004f : -.004f, 0, 0};
                scene.session.Frame(ms);
                if (scene.Pulse() == ds2::CargoFeel::WouldStay) {
                    ++pulses;
                    Check((i + 1) * ms >= 100 && (i + 1) * ms <= 230, "one short pause before the signal");
                }
            }
        };
        rest();
        Check(pulses == 1 && checks == 1, "one native check and signal despite small hand movements");
        scene.session.Frame(100);  // a slow frame while still closed on the same piece
        rest();
        Check(pulses == 1 && checks == 1, "a slow frame does not start another reach");
        scene.hands[side].at.y = .20f;
        scene.session.Frame(1000. / fps);
        rest();
        Check(pulses == 2 && checks == 2 && !scene.requests, "leaving and returning gives a fresh signal");
    }
}

void LeavingTheShoulder() {
    using ds2::CargoFeel;
    {
        g_case = "behind the shoulder while the other hand also holds";
        Shoulder scene(1);
        scene.Close(0, kLeftEnd);
        Check(scene.Has("\"also\": \"77\""), "both hands on the case");
        ds2::TakeCargoFeel();
        scene.MoveBoth(scene.spot - scene.hands[1].at, 30);
        scene.Run(30);
        Check(scene.Pulse() == CargoFeel::None, "a handover must not signal a return to the backpack");
        scene.hands[1].grip = 0;
        scene.Run(10);
        Check(scene.In(0) && !scene.requests, "the other hand takes over even behind the shoulder");
    }
    for (bool swing : {false, true}) {
        g_case = swing ? "throw after a signal" : "drop after a signal";
        Shoulder scene(1);
        scene.Bring();
        Check(scene.Pulse() == CargoFeel::WouldStay, "a signal while still behind the shoulder");
        scene.Move(1, {0, .43f, .14f}, 15);
        if (!swing) scene.Run(20);
        scene.hands[1].grip = 0;
        if (swing) scene.hands[1].at.y += .03f;
        scene.Run(10);
        Check(!scene.piece.slot() && !scene.requests && scene.Has("\"thrown\": 1") == swing,
              "opening in front still drops or throws with the actual movement");
    }
    {
        g_case = "a lost grip";
        Shoulder scene(1);
        scene.Bring();
        scene.session.Lose(false, true);
        Check(scene.Pulse() == CargoFeel::None, "tracking loss cancels a signal that has not played yet");
        scene.Run(18);
        Check(scene.Pulse() == CargoFeel::None, "no signal while the returning grip has not been verified");
        scene.Run(30);
        Check(scene.Pulse() == CargoFeel::WouldStay, "the same piece is ready again after a verified grip");
    }
    {
        g_case = "a different case and the old grip";
        Shoulder scene(0);
        scene.Bring();
        auto& game = scene.session.game;
        Field<Address>(scene.piece.info.at(), 0x98) = game.truck.at();
        game.Place(game.hands[0], &game.Add(78, kNormal, scene.spot));
        scene.Run(30);
        Check(scene.Pulse() == CargoFeel::None, "the signal belongs to this grip and its original piece");
    }
    {
        g_case = "a delayed frame";
        Shoulder scene(1);
        scene.Bring();
        scene.session.game.clock += 100;
        Check(scene.Pulse() == CargoFeel::None, "an old pose cannot promise a place to release");
        scene.Run(5);
        Check(scene.Pulse() == CargoFeel::None, "the hand must settle again");
        scene.Run(16);
        Check(scene.Pulse() == CargoFeel::WouldStay, "a fresh pose can signal again");
    }
    {
        g_case = "motion across the shoulder";
        Shoulder scene(1);
        scene.hands[1].at = scene.spot;
        scene.Move(1, {0, -.25f, 0}, 20);
        Check(scene.Pulse() == CargoFeel::None, "no pulse while the controller moves quickly through the zone");
    }
    {
        g_case = "tracking lost during the native check";
        Shoulder scene(0);
        int checks = 0;
        scene.session.game.fits = [&](std::uint8_t kind) {
            if (kind == decima::kBackSlot) {
                ++checks;
                scene.session.Lose(true, false);
                scene.hands[0].tracked = false;
            }
            return true;
        };
        scene.Bring();
        Check(checks == 1 && scene.Pulse() == CargoFeel::None, "late answers cannot authorize a pulse");
    }
}

// A small piece in the right hand, someone who stands, and the slots of the limbs.
struct Dressed : Scene {
    Dressed() {
        const float half[3]{.10f, .05f, .08f};
        for (std::size_t i = 0; i < 3; ++i) {
            Field<float>(piece.entity.at(), kBoxAt + 4 * i) = -half[i];
            Field<float>(piece.entity.at(), kBoxAt + 16 + 4 * i) = half[i];
        }
        for (const int side : {0, 1}) {
            const float out = side ? 1.f : -1.f;
            session.limbs[side] = core::LimbNow{{out * .19f, 0, 1.5f}, {out * .24f, -.03f, 1.24f}, {out, 0, 0}};
        }
        Close(1, {0, 0, .08f});
        Check(In(1), "the right hand has the small piece");
        ds2::TakeCargoFeel();
    }
    std::uint8_t Kind() const { return piece.slot() ? Field<std::uint8_t>(piece.slot()) : std::uint8_t{0}; }
    // The middle of the piece goes there, slowly, and rests.
    void Bring(Vec3 to, int rest = 40) {
        for (int i = 0; i < 60; ++i) {
            const auto left = to - At({});
            hands[1].at = hands[1].at + left * (1.f / static_cast<float>(60 - i)), Run(1);
        }
        Run(rest);
    }
};

void StaysOnALimb() {
    constexpr Vec3 kLeftArm{-.38f, 0, 1.40f};
    for (const bool forward : {false, true}) {
        g_case = "a small case against the arm, palm behind the shoulder";
        Dressed scene;
        scene.session.game.Set(2, true);
        scene.session.game.fits = [](std::uint8_t kind) { return kind != decima::kBackSlot; };
        scene.session.shoulders[1] = Vec3{.19f, 0, 1.50f};
        scene.Bring({-.38f, -.10f, 1.40f});
        Check(scene.Has("\"rests\": \"left arm\"") &&
              core::BehindTheShoulder(scene.hands[1].at, *scene.session.shoulders[1], {0, 1, 0}, {0, 0, 1}),
              "both destinations are in reach: " + ds2::HandCargoReport());
        Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::None, "the arm cannot signal if opening will try a full backpack");
        if (forward) {
            scene.hands[1].at.y += .10f;
            scene.session.Feel();  // same game tick, but no longer at rest
            Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::None, "a hand in motion cannot reuse the last pose's contact");
            scene.Bring(kLeftArm);
            Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::WouldStay, "the arm can signal after the hand moves forward");
            scene.Run(30);
            Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::None, "just once after the change of destination");
        }
        scene.hands[1].grip = 0;
        scene.Run(5);
        if (forward) Check(scene.Kind() == 5 && ds2::TakeCargoFeel()[1] == ds2::CargoFeel::Stowed, "the arm takes it in front");
        else Check(scene.In(1) && ds2::TakeCargoFeel()[1] == ds2::CargoFeel::Blocked, "the backpack has priority behind");
    }
    g_case = "left arm";
    {
        Dressed scene;
        scene.Bring(kLeftArm);
        Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::WouldStay, "the hand feels that it would stay: " + ds2::HandCargoReport());
        scene.Run(20);
        Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::None, "once");
        scene.hands[1].grip = 0;
        scene.Run(5);
        Check(scene.Kind() == 5 && scene.session.game.hands[1].put_downs == 0, "the open hand leaves it there");
        Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::Stowed, "and feels that it did");
        scene.Run(100);
        Check(scene.Kind() == 5 && scene.Has("\"put_on\": 1"), "for good");
    }
    g_case = "beside a limb";
    for (const Vec3 at : {Vec3{.05f, .35f, 1.2f}, {.30f, 0, .80f}, {-.30f, 0, .80f}}) {
        Dressed scene;
        scene.Bring(at);
        scene.hands[1].grip = 0;
        scene.Run(80);
        Check(!scene.piece.slot() && ds2::TakeCargoFeel()[1] == ds2::CargoFeel::PutDown, "in front of the body and beside a thigh it goes down as always");
    }
    {
        Dressed scene;
        scene.session.game.fits = [](std::uint8_t kind) { return kind >= 8; };
        scene.Bring(kLeftArm);
        Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::None, "without a promise where the game has no room");
        scene.hands[1].grip = 0;
        scene.Run(80);
        Check(!scene.piece.slot(), "it goes down");
    }
    // No opened hand may keep a piece for good.
    {
        Dressed scene;
        scene.Bring(kLeftArm);
        Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::WouldStay, "a promise");
        scene.session.game.fits = [](std::uint8_t kind) { return kind >= 8; };
        scene.hands[1].grip = 0;
        scene.Run(80);
        Check(!scene.piece.slot() && scene.Has("\"put_on\": 0"), "that the game takes back as the hand opens still ends on the ground");
    }
    for (const bool room : {true, false}) {
        Dressed scene;
        if (!room) scene.session.game.fits = [](std::uint8_t kind) { return kind >= 8; };
        scene.Bring(kLeftArm);
        scene.session.Frame(300);  // the game stands still for a moment, and he opens the hand meanwhile
        scene.hands[1].grip = 0;
        scene.Run(80);
        Check(scene.In(1), "after a gap an open hand keeps what it has, as anywhere else");
        scene.hands[1].grip = 1;
        scene.Run(30);
        scene.hands[1].grip = 0;
        scene.Run(80);
        Check(room ? scene.Kind() == 5 : !scene.piece.slot(), "and once closed and opened it lets go");
    }
    {
        Dressed scene;
        scene.Bring({-.38f, .30f, 1.40f}, 0);
        for (int i = 0; i < 12; ++i) scene.hands[1].at = scene.hands[1].at + Vec3{0, -.05f, 0}, scene.Run(1);
        Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::None, "a hand that swings past the arm feels nothing");
    }
}

}  // namespace

int main() {
    BothLiftIt(1);
    BothLiftIt(0);
    BothCloseAtOnce();
    OnlyWhereAHandHolds();
    HandsDrawApart();
    ClosedOverAGap();
    OverByTheHandle();
    ReadyToStow();
    OneSignalPerReach();
    LeavingTheShoulder();
    StaysOnALimb();
}
