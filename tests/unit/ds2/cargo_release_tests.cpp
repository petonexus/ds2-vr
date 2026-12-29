// A piece leaves the hand when the grip opens and flies with the hand's speed, whatever its case, frame rate and hand.
#include "cargo_game.h"

namespace {
using namespace cargo_game;

constexpr std::uint64_t kId = 16923682974734257;  // the carrier of simulator run S091, trial 002
// What the hand did there, and in S092, trial 003, whose weapon case flew. World axes, Z up.
constexpr Vec3 kCartThrow{2.91348243f, .886805058f, 1.22727048f}, kCaseThrow{-.00923785102f, 2.00997877f, .809999704f};

long long Reported(std::string_view key) {  // the first number under this name: the left hand's, if it is a hand's
    const auto report = ds2::HandCargoReport();
    const auto at = report.find("\"" + std::string(key) + "\": ");
    Check(at != std::string::npos, "the report has the number");
    return std::atoll(report.c_str() + at + key.size() + 4);
}

float Flat(Vec3 v) { return std::hypot(v.x, v.y); }

// The same way over the ground and the same speed. The mod dates poses in whole milliseconds and measures the opening over
// 16 ms or more, so its speed can be a sixteenth off.
bool Follows(Vec3 way, Vec3 wanted) {
    const float along = (way.x * wanted.x + way.y * wanted.y) / Flat(wanted), across = (way.x * wanted.y - way.y * wanted.x) / Flat(wanted);
    return std::abs(along / Flat(wanted) - 1) < 1 / 16.f && std::abs(across) < .02f * Flat(wanted);
}

std::string About(Case kind, int side, double fps) {
    char text[96];
    std::snprintf(text, sizeof text, "case %d, %s hand, %.0f frames a second", kind, side ? "right" : "left", fps);
    return text;
}

// Squeezes the grip at the piece until the game has it in the hand.
bool Take(Session& play, int side, Piece& piece, double ms) {
    auto& controller = play.controllers[side];
    controller.grip = 0;
    play.Frame(ms);
    play.Frame(ms);
    controller.grip = 1;
    for (int i = 0; i < 12 && !piece.slot(); ++i) play.Frame(ms);
    return piece.slot() == play.game.hands[side].slot;
}

// Moves the hand in a straight line for a while with the grip closed, then opens it on the way.
void Swing(Session& play, int side, Vec3 speed, double ms, double how_long = 200, float opened = 0) {
    auto& controller = play.controllers[side];
    for (double done = 0; done < how_long; done += ms) {
        controller.at = controller.at + speed * static_cast<float>(ms / 1000);
        play.Frame(ms);
    }
    controller.grip = opened;
    controller.at = controller.at + speed * static_cast<float>(ms / 1000);
    play.Frame(ms);
}

// How many frames after the one that opened the hand the piece is free; stops at `most`.
int FramesUntilFree(Session& play, const Piece& piece, double ms, int most = 60) {
    int frames = 0;
    while (piece.slot() && frames < most) play.Frame(ms), ++frames;
    return frames;
}

struct Holding {  // a session with one piece already in one hand
    Session play;
    Piece& piece;
    Holding(Case kind, int side, double ms, float yaw = 0)
        : piece(play.game.Add(kId, kind, {side ? .3f : -.3f, .3f, 1.2f})) {
        play.body.yaw = yaw;
        piece.Move(play.body.World(play.controllers[side].at));
        Check(Take(play, side, piece, ms), "the grip takes the piece at the palm");
        Check(piece.hold() == 0 && piece.freed_at < 0, "and nothing lets it go");
    }
};

void Throws() {
    for (const auto kind : {kCart, kWeapon, kMaterial, kNormal}) for (const int side : {0, 1}) for (const double fps : {30., 45., 60., 72., 90., 120.}) {
        g_case = About(kind, side, fps);
        const double ms = 1000 / fps;
        const float yaw = side ? .7f : -2.1f;
        Holding test(kind, side, ms, yaw);
        const auto holds = Reported("holds_ended");
        const auto speed = kind == kCart ? kCartThrow : kCaseThrow;
        Swing(test.play, side, speed, ms);
        const auto opened = test.play.game.clock;
        const int frames = FramesUntilFree(test.play, test.piece, ms);
        Check(frames == 1, "the piece is free in the frame after the one that saw the grip open");
        while (test.play.game.clock < test.piece.freed_at + 300) test.play.Frame(ms);
        const auto way = test.piece.at() - test.piece.freed_from;
        const auto seconds = static_cast<float>((test.play.game.clock - test.piece.freed_at + ms) / 1000);
        const auto thrown = core::CargoFlight::Of(speed);
        const auto wanted = test.play.body.World(thrown) * seconds;
        Check(Follows(way, wanted), "it flies along the hand's way with the hand's speed and its factor");
        Check(std::abs(way.z - (thrown.z * seconds - .5f * kGravity * seconds * (seconds + static_cast<float>(ms / 1000)))) < .06f, "and falls as anything thrown does");
        Check(test.play.game.clock - opened < 500 && test.play.game.hands[side].releases == 1 && test.play.game.hands[side].put_downs == 0,
              "the game let it go once, and no put-down begins after it");
        Check(ds2::HandCargoReport().find("\"thrown\": 1") != std::string::npos, "the report counts the throw");
        Check(Reported("holds_ended") - holds == (kind == kCart), "and a hold ended for the carrier only");
    }
}

// Cover moderate swings and the fastest swing that still counts.
void FastThrows() {
    for (const auto kind : {kCart, kWeapon}) for (const int side : {0, 1}) for (const double fps : {30., 72., 120.}) for (const float speed : {8.2f, 11.5f}) {
        g_case = About(kind, side, fps) + ", " + std::to_string(speed) + " m/s";
        const double ms = 1000 / fps;
        Holding test(kind, side, ms);
        const Vec3 way = Vec3{-.3f, .8f, .52f} * speed;
        Swing(test.play, side, way, ms);
        Check(FramesUntilFree(test.play, test.piece, ms) == 1, "the hand is empty at once");
        for (int i = 0; i < 2; ++i) test.play.Frame(ms);
        Check(Follows(test.piece.velocity, core::CargoFlight::Of(way)), "the piece has the arm's whole speed and more");
    }
}

// The hand opens without a swing, or with one too slow to be a throw.
void Drops() {
    for (const auto kind : {kCart, kWeapon, kNormal}) for (const int side : {0, 1}) for (const double fps : {30., 60., 120.}) for (const float speed : {0.f, .6f}) {
        g_case = About(kind, side, fps) + (speed > 0 ? ", slow hand" : ", still hand");
        const double ms = 1000 / fps;
        Holding test(kind, side, ms);
        Swing(test.play, side, {speed, 0, 0}, ms);
        Check(FramesUntilFree(test.play, test.piece, ms) <= 2, "an opened hand keeps nothing");
        Check(test.play.game.hands[side].put_downs == 1, "the game puts down what was not thrown, with its own care for the place");
        while (test.play.game.clock < test.piece.freed_at + 400) test.play.Frame(ms);
        const auto way = test.piece.at() - test.piece.freed_from;
        Check(way.z < -.6f, "a piece let go in the air falls at once instead of floating down");
        Check(Flat(way) < .001f, "straight down: no throw was meant");
        Check(ds2::HandCargoReport().find("\"thrown\": 1") == std::string::npos, "and none is counted");
    }
}

// What the game puts down by itself keeps the game's own timing and its hold of a carrier.
void GamesOwnPutDown() {
    for (const double fps : {30., 60., 90.}) for (const bool other_throws : {false, true}) {
        g_case = About(kCart, 1, fps) + (other_throws ? ", while the left hand throws" : "");
        const double ms = 1000 / fps;
        Holding test(kCart, 1, ms);
        auto& game = test.play.game;
        auto& other = game.Add(kId + 1, kWeapon, test.play.controllers[0].at);
        Check(Take(test.play, 0, other, ms), "the left hand has a piece too");
        const auto began = game.clock;
        Field<std::uint8_t>(game.hands[1].holding.at(), 0xCC) = 4;  // a scene asks for the right one
        if (other_throws) Swing(test.play, 0, kCaseThrow, ms, 120);
        FramesUntilFree(test.play, test.piece, ms);
        const double after = test.piece.freed_at - began;
        Check(after >= 1000 * kAnimation && after < 1000 * kAnimation + 4 * ms, "a closed hand leaves the put-down to its animation");
        Check(test.piece.hold() > 1.9f, "and the carrier stands still for the game's two seconds");
        test.play.Frame(ms);
        Check(test.piece.hold() > 1.8f && Flat(test.piece.velocity) == 0, "for as long as the game wants");
        Check(other_throws ? Flat(other.velocity) > 1.5f : other.slot() != 0, "the other hand does what its own grip says");
    }
}

// What keeps a thrown piece from leaving at once: the game is busy with the hands. It then goes the way of a put-down, as fast
// as that allows, and is still a throw.
void NotAtOnce() {
    for (const int side : {0, 1}) for (const double fps : {30., 72., 120.}) for (const int why : {0, 1, 2}) {
        g_case = About(kCart, side, fps) + std::array{", the other hand puts down", ", a swap for two frames", ", the wrists' terminal for two frames"}[why];
        const double ms = 1000 / fps;
        Holding test(kCart, side, ms);
        auto& game = test.play.game;
        const int flag = std::array{Game::kPutDown + side, Game::kSwap, 168}[why];
        game.Set(flag, true);
        Swing(test.play, side, kCartThrow, ms);
        test.play.Frame(ms);
        test.play.Frame(ms);
        Check(why != 1 || test.piece.slot(), "a swap goes first");
        game.Set(flag, false);
        Check(FramesUntilFree(test.play, test.piece, ms) <= 2, "and then it leaves");
        for (int i = 0; i < 2; ++i) test.play.Frame(ms);
        Check(Follows(test.piece.velocity, core::CargoFlight::Of(kCartThrow)) && test.piece.hold() == 0 && game.hands[side].releases == 1, "thrown, and once");
    }
}

// The scene was already putting the piece down when the hand opened, so it was not the hand that let it go.
void OpenedDuringTheGamesPutDown() {
    for (const double fps : {30., 60., 120.}) for (const bool swing : {false, true}) {
        g_case = About(kCart, 1, fps) + (swing ? ", swung" : ", opened") + " during the game's own put-down";
        const double ms = 1000 / fps;
        Holding test(kCart, 1, ms);
        auto& game = test.play.game;
        for (double t = 0; t < 120; t += ms) test.play.Frame(ms);
        const auto began = game.clock;
        Field<std::uint8_t>(game.hands[1].holding.at(), 0xCC) = 4;
        Swing(test.play, 1, swing ? kCartThrow : Vec3{}, ms, 60);
        FramesUntilFree(test.play, test.piece, ms);
        Check(test.piece.freed_at - began >= 1000 * kAnimation, "the game's timing stays");
        Check(test.piece.hold() > 1.9f && Flat(test.piece.velocity) == 0, "with its hold and without a throw");
        Check(ds2::HandCargoReport().find("\"hastened\": 1") == std::string::npos, "and the mod did nothing");
    }
}

// The request to put down stays in the hand until the game's holding state ends, and refuses the next pick-up until then.
void NextPiece() {
    const auto busy = [](Session& play, double ms) {  // frames from the release until the game calls the hand free
        int frames = 0;
        while (!HandFree(play.game.hands[1].pickup(), true) && frames < 200) play.Frame(ms), ++frames;
        return frames;
    };
    for (const auto kind : {kCart, kWeapon, kNormal}) for (const double fps : {30., 60., 72., 90., 120.}) {
        g_case = About(kind, 1, fps) + ", the next piece";
        const double ms = 1000 / fps;
        int natural = 0;
        {
            Holding own(kind, 1, ms);
            Field<std::uint8_t>(own.play.game.hands[1].holding.at(), 0xCC) = 4;
            FramesUntilFree(own.play, own.piece, ms);
            natural = busy(own.play, ms);
        }
        Holding test(kind, 1, ms);
        Swing(test.play, 1, kCaseThrow, ms);
        FramesUntilFree(test.play, test.piece, ms);
        const int early = busy(test.play, ms);
        Check(early <= 2 && early <= natural, "a hastened release frees the hand no later than the game's own");
        test.play.controllers[1].at = {.3f, .3f, 1.2f};
        auto& next = test.play.game.Add(kId + 1, kNormal, test.play.body.World(test.play.controllers[1].at));
        Check(Take(test.play, 1, next, ms), "and the hand takes the next piece at once");
    }
}

void VehicleKeepsItsTiming() {
    g_case = "into a vehicle";
    for (const double fps : {30., 60.}) {
        const double ms = 1000 / fps;
        Holding test(kWeapon, 1, ms);
        auto& hand = test.play.game.hands[1];
        const auto began = test.play.game.clock;
        Field<std::uint8_t>(hand.holding.at(), 0xCC) = 4;
        test.play.Frame(ms);
        Field<Address>(hand.holding.at(), 0x130) = test.play.game.truck.at();
        Swing(test.play, 1, kCaseThrow, ms, 100);
        FramesUntilFree(test.play, test.piece, ms, 6);
        Check(test.play.game.hands[1].releases == 0, "opening the hand does not cut a transfer short");
        for (int i = 0; i < 120 && !hand.releases; ++i) test.play.Frame(ms);
        Check(test.play.game.clock - began >= 1000 * kAnimation && test.piece.slot() == test.play.game.truck.at() && !test.piece.release,
              "the piece reaches the vehicle with nothing thrown");
    }
}

// The tracking goes in each frame around the opening. It never leaves a piece in a hand or a throw waiting for the next one.
void TrackingLost() {
    for (const auto kind : {kWeapon, kCart}) for (const double fps : {30., 60., 120.}) for (int lost_after = 0; lost_after <= 2; ++lost_after) {
        g_case = About(kind, 1, fps) + ", tracking lost " + std::to_string(lost_after) + " frames after the opening";
        const double ms = 1000 / fps;
        Holding test(kind, 1, ms);
        auto& hand = test.play.controllers[1];
        Swing(test.play, 1, kCartThrow, ms);
        for (int i = 0; i < lost_after; ++i) test.play.Frame(ms);
        const bool already_free = !test.piece.slot();
        Check(already_free == (lost_after >= 1), "the first frame frees it");
        hand.tracked = false;
        for (double t = 0; t < 700; t += ms) {
            const bool held = test.piece.slot() != 0;
            test.play.Frame(ms);
            if (held && !test.piece.slot()) Check(Follows(test.piece.velocity, core::CargoFlight::Of(kCartThrow)), "the opening was seen, so its throw goes on");
        }
        if (already_free) Check(Flat(test.piece.at()) > 1.2f, "a throw that has left the hand goes on");
        const bool still_held = test.piece.slot() != 0;
        Check(!still_held || lost_after == 0, "a put-down that has begun ends");
        hand.tracked = true;
        test.play.Frame(ms);
        test.play.Frame(ms);
        Check((test.piece.slot() != 0) == still_held, "finding the hand again drops nothing");
        if (still_held) {
            hand.grip = 1;
            test.play.Frame(ms);
            hand.grip = 0;
            test.play.Frame(ms);
            Check(FramesUntilFree(test.play, test.piece, ms) <= 2 && Flat(test.piece.velocity) == 0, "a new squeeze and opening do");
        }
        auto& next = test.play.game.Add(kId + 7, kWeapon, hand.at);
        Check(Take(test.play, 1, next, ms), "and the hand takes the next piece");
        for (int i = 0; i < 20; ++i) test.play.Frame(ms);
        Check(next.slot() != 0, "which stays in it");
    }
}

// Between the release and the first free tick the hand can lose its tracking, or the piece can be gone.
void BeforeTheTick() {
    const double ms = 1000 / 60.;
    for (const int lost : {0, 1, 2}) {
        g_case = "lost before the free tick: " + std::to_string(lost);
        Holding test(kCart, 1, ms);
        test.play.between = [&] {
            if (test.piece.slot() || test.piece.leaving < 0) return;
            if (lost) test.play.Lose(lost == 2, lost == 1);
        };
        Swing(test.play, 1, kCartThrow, ms);
        FramesUntilFree(test.play, test.piece, ms);
        Check(test.piece.hold() <= 0 && Flat(test.piece.velocity) > 2.5f, "the piece had left the hand, so it flies");
    }
    g_case = "piece destroyed before the free tick";
    Holding test(kCart, 1, ms);
    auto& game = test.play.game;
    auto& stranger = game.Add(kId + 2, kCart, {5, 5, .15f});
    bool gone = false;
    test.play.between = [&] {
        if (gone || test.piece.slot() || test.piece.leaving < 0) return;
        gone = true;
        // Its component now serves another carrier that the game has just put down.
        Field<std::uint64_t>(test.piece.info.at(), 0x18) = kId + 3;
        stranger.leaving = 0;
        stranger.freed_at = game.clock;
        stranger.release = std::make_unique<Block>(0x60);
        Field<std::uint32_t>(stranger.release->at(), 0x44) = 0x100;
    };
    Swing(test.play, 1, kCartThrow, ms);
    for (int i = 0; i < 6; ++i) test.play.Frame(ms);
    Check(gone && test.piece.hold() > 1.8f && stranger.hold() > 1.8f, "no other piece loses the game's hold");
}

// The game may need up to four of its frames to free a piece, and may hold it only after it has begun to fly.
void SlowToFree() {
    for (const double fps : {30., 60., 120.}) for (int free = 0; free <= 4; ++free) for (int hold = free; hold <= 4; ++hold) {
        g_case = About(kCart, 1, fps) + ", free after " + std::to_string(free) + " and held after " + std::to_string(hold);
        const double ms = 1000 / fps;
        Holding test(kCart, 1, ms);
        test.play.game.free_after = free;
        test.play.game.hold_after = hold;
        Swing(test.play, 1, kCartThrow, ms);
        Check(FramesUntilFree(test.play, test.piece, ms) <= 2, "the hand is empty at once");
        for (int i = 0; i <= 5; ++i) test.play.Frame(ms);
        Check(test.piece.hold() == 0 && Follows(test.piece.velocity, core::CargoFlight::Of(kCartThrow)), "the throw is not lost on the way");
    }
    g_case = "held long after the hand opened";
    const double ms = 1000 / 60.;
    Holding test(kCart, 1, ms);
    test.play.game.free_after = test.play.game.hold_after = 1000;
    Swing(test.play, 1, kCartThrow, ms);
    Check(FramesUntilFree(test.play, test.piece, ms) <= 2, "the hand is empty at once");
    while (test.play.game.clock < test.piece.freed_at + 400) test.play.Frame(ms);
    test.play.game.free_after = test.play.game.hold_after = test.piece.leaving;  // something else puts it down
    for (int i = 0; i < 4; ++i) test.play.Frame(ms);
    Check(test.piece.gate() == 0 && test.piece.hold() > 1.8f, "that hold is not the hand's to end");
}

void PieceReplaced() {
    const double ms = 1000 / 60.;
    g_case = "piece replaced after the opening";
    Holding test(kWeapon, 1, ms);
    auto& game = test.play.game;
    auto& other = game.Add(kId + 4, kWeapon, {4, 4, .15f});
    Swing(test.play, 1, kCaseThrow, ms);
    Field<Address>(test.piece.info.at(), 0x98) = game.truck.at();
    game.Place(game.hands[1], &other);  // a transfer of the game's
    for (int i = 0; i < 30; ++i) test.play.Frame(ms);
    Check(other.slot() == game.hands[1].slot && game.hands[1].releases == 0, "the opening was not meant for the new piece");
}

void PieceReplacedLate() {
    const double ms = 1000 / 60.;
    g_case = "piece replaced after its put-down began";
    Holding late(kWeapon, 1, ms);
    auto& second = late.play.game.Add(kId + 6, kCart, {4, 4, .15f});
    late.play.game.Set(Game::kPutDown + 1, true);  // the game has the left hand put something down, so this one goes the long way too
    Swing(late.play, 1, kCaseThrow, ms);
    late.play.Frame(ms);
    Check(late.play.game.hands[1].going_down(), "the game is putting it down");
    Field<Address>(late.piece.info.at(), 0x98) = late.play.game.truck.at();
    late.play.game.Place(late.play.game.hands[1], &second);
    for (int i = 0; i < 60 && second.slot(); ++i) late.play.Frame(ms);
    Check(!second.slot() && Flat(second.velocity) == 0 && second.hold() > 1.9f,
          "the game puts the new one down its own way, without the throw of the first");
}

// One hand's tracking is gone for good while the other throws.
void OtherHandLost() {
    for (const int side : {0, 1}) for (const double fps : {30., 60., 120.}) {
        g_case = About(kCart, side, fps) + ", the other hand lost";
        const double ms = 1000 / fps;
        Holding test(kCart, side, ms);
        auto& kept = test.play.game.Add(kId + 8, kWeapon, test.play.controllers[1 - side].at);
        Check(Take(test.play, 1 - side, kept, ms), "a piece in each hand");
        test.play.controllers[1 - side].tracked = false;
        Swing(test.play, side, kCartThrow, ms);
        Check(FramesUntilFree(test.play, test.piece, ms) <= 2, "the hand that is seen lets go at once");
        test.play.Frame(ms);
        Check(Follows(test.piece.velocity, core::CargoFlight::Of(kCartThrow)) && test.piece.hold() == 0, "and throws");
        Check(kept.slot() != 0, "the other keeps its piece");
    }
}

void OtherContexts() {
    const double ms = 1000 / 60.;
    for (const int which : {0, 1, 2}) {
        g_case = std::array{"another camera", "not steered", "another player"}[which];
        Holding test(kCart, 1, ms);
        auto& game = test.play.game;
        game.Set(Game::kPutDown + 1, true);  // the left hand's put-down keeps this one from leaving at once
        Swing(test.play, 1, kCartThrow, ms);
        test.play.Frame(ms);  // the put-down has begun
        Check(test.piece.slot() != 0, "still in the hand");
        if (which == 0) game.other_camera = true;
        if (which == 1) game.steered = false;
        if (which == 2) game.camera_player = &game;
        FramesUntilFree(test.play, test.piece, ms);
        Check(!test.piece.slot() && Flat(test.piece.velocity) == 0 && test.piece.hold() > 1.8f,
              "a scene that starts in the middle gets the game's own release, with no throw");
        Check(game.hands[1].releases == 1, "once");
    }
}

void BothHands() {
    for (const double fps : {30., 60., 120.}) {
        g_case = "both hands at once";
        const double ms = 1000 / fps;
        Holding test(kCart, 1, ms);
        auto& play = test.play;
        auto& left = play.game.Add(kId + 5, kWeapon, play.controllers[0].at);
        Check(Take(play, 0, left, ms), "a piece in each hand");
        for (double t = 0; t <= 200; t += ms) {
            const bool open = t + ms > 200;
            for (int side : {0, 1}) {
                auto& hand = play.controllers[side];
                hand.at = hand.at + (side ? kCartThrow : kCaseThrow) * static_cast<float>(ms / 1000);
                hand.grip = open ? 0.f : 1.f;
            }
            play.Frame(ms);
        }
        play.Frame(ms);
        play.Frame(ms);
        Check(!left.slot() && !test.piece.slot(), "both are free two frames later");
        Check(Follows(test.piece.velocity, core::CargoFlight::Of(kCartThrow)) && Follows(left.velocity, core::CargoFlight::Of(kCaseThrow)), "each with the throw of its own hand");
    }
}

void HalfClosedGrip() {
    const double ms = 1000 / 60.;
    g_case = "half closed grip";
    Holding test(kWeapon, 1, ms);
    auto& hand = test.play.controllers[1];
    for (const float grip : {.65f, .5f, .41f, .6f, .45f}) {
        hand.grip = grip;
        hand.at = hand.at + kCaseThrow * static_cast<float>(ms / 1000);
        for (int i = 0; i < 4; ++i) test.play.Frame(ms);
        Check(test.piece.slot() != 0 && !test.play.game.hands[1].going_down(), "a loose grip is not an open hand");
    }
    hand.grip = .4f;
    test.play.Frame(ms);
    Check(FramesUntilFree(test.play, test.piece, ms) <= 2, "an open one is");
}

// Fingers that open slowly, on a sensor that is never quite still: the pressure crosses the edge more than once.
void HoveringGrip() {
    for (const auto kind : {kCart, kWeapon}) for (const double fps : {30., 60., 90., 120.}) for (const int hovering : {1, 2, 4}) {
        g_case = About(kind, 1, fps) + ", the pressure hovers for " + std::to_string(hovering) + " frames";
        const double ms = 1000 / fps;
        const auto speed = kind == kCart ? kCartThrow : kCaseThrow;
        Holding test(kind, 1, ms);
        auto& hand = test.play.controllers[1];
        Swing(test.play, 1, speed, ms, 200, .38f);
        int frames = 0;
        for (; frames < 40 && test.piece.slot(); ++frames) {
            hand.grip = frames >= hovering ? 0 : frames % 2 ? .38f : .43f;
            hand.at = hand.at + speed * static_cast<float>(ms / 1000);
            test.play.Frame(ms);
        }
        Check(frames <= 2, "the first opening lets go");
        for (int i = 0; i < 3; ++i) test.play.Frame(ms);
        Check(Follows(test.piece.velocity, core::CargoFlight::Of(speed)), "and the piece keeps the hand's throw");
    }
}

// #70: the palm outside the box, at the middle of each face, and no farther than a glove reaches.
void AnyFace() {
    const double ms = 1000 / 60.;
    const Vec3 axes[]{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (const int side : {0, 1}) for (const auto& axis : axes) for (const float to : {-1.f, 1.f}) for (const float gap : {.08f, .14f}) {
        g_case = About(kWeapon, side, 60) + (gap < .1f ? ", touching" : ", a hand away from") + " a face";
        Session play;
        const Vec3 middle{side ? .4f : -.4f, .6f, 1.3f};
        auto& piece = play.game.Add(kId, kWeapon, middle);
        Field<std::int32_t>(piece.resource.at(), 0x50) = 0;  // #133: where the game gives it a handle, the middle of a face holds nothing
        // Longer than an arm's reach from its middle, so only the face counts.
        Field<std::array<float, 8>>(piece.entity.at(), 0x170) = {-.6f, -.6f, -.6f, 0, .6f, .6f, .6f, 0};
        play.controllers[side].at = middle + axis * (to * (.6f + gap));
        Check(Take(play, side, piece, ms) == (gap < .1f), "the glove takes what it touches and nothing else");
        if (gap > .1f) {
            play.controllers[side].glove = middle + axis * (to * .65f);
            Check(Take(play, side, piece, ms), "the drawn fingers count as the hand");
        }
    }
}

}  // namespace

int main() {
    Throws();
    FastThrows();
    Drops();
    GamesOwnPutDown();
    NotAtOnce();
    OpenedDuringTheGamesPutDown();
    NextPiece();
    VehicleKeepsItsTiming();
    TrackingLost();
    BeforeTheTick();
    SlowToFree();
    PieceReplaced();
    PieceReplacedLate();
    OtherContexts();
    BothHands();
    OtherHandLost();
    HalfClosedGrip();
    HoveringGrip();
    AnyFace();
    return 0;
}
