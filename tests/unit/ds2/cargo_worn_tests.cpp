// A piece that hangs on an upper arm or at the waist, taken off by a hand that closes at it, through the real src/ds2/hand_cargo.cpp
// and src/ds2/worn_cargo.cpp.
#include <initializer_list>

#include "cargo_game.h"

using namespace cargo_game;

namespace {

constexpr float kFrame = 1000.f / 72;
constexpr std::size_t kBoxAt = 0x170;  // of a piece, in its entity
constexpr Vec3 kOnArm{-.36f, .02f, 1.40f};

// A small case on the left upper arm, or in another slot.
struct Worn {
    Session session;
    Piece& piece;
    std::array<Controller, 2>& hands;

    explicit Worn(std::uint8_t kind = decima::kLeftArmSlot, Vec3 at = kOnArm) : piece(session.game.Add(77, kNormal, at)), hands(session.controllers) {
        session.game.hangs = true;
        const float half[3]{.06f, .13f, .13f};
        for (std::size_t i = 0; i < 3; ++i) {
            Field<float>(piece.entity.at(), kBoxAt + 4 * i) = -half[i];
            Field<float>(piece.entity.at(), kBoxAt + 16 + 4 * i) = half[i];
        }
        MoveToSlot(0, piece.info.at(), kind, 1);
        Check(Kind() == kind, "it hangs there");
        Run(20);
        ds2::TakeCargoFeel();
    }
    void Run(int frames) { for (int i = 0; i < frames; ++i) session.Frame(kFrame); }
    std::uint8_t Kind() const { return piece.slot() ? Field<std::uint8_t>(piece.slot()) : std::uint8_t{0}; }
    bool In(int side) const { return piece.slot() == session.game.hands[side].slot; }
    bool Has(std::string_view what) const { return ds2::HandCargoReport().find(what) != std::string::npos; }
    // The hand comes there open, and closes.
    void Close(int side, Vec3 at) {
        hands[side].at = at;
        Run(5);
        hands[side].grip = 1;
        Run(3);
    }
};

void OffTheArm() {
    g_case = "off the arm";
    for (const float away : {.02f, .10f, .17f}) {
        Worn scene;
        scene.Close(1, kOnArm + Vec3{0, .13f + away, 0});  // in front of the case, on the middle of a face
        Check(scene.In(1), "the other hand takes it, from " + std::to_string(away) + ": " + ds2::HandCargoReport());
        Check(ds2::TakeCargoFeel()[1] == ds2::CargoFeel::Taken && scene.Has("\"off_body\": 1"), "and feels it");
        scene.Run(60);
        Check(scene.In(1), "and keeps it while it is closed");
        for (int i = 0; i < 20; ++i) scene.hands[1].at = scene.hands[1].at + Vec3{.02f, .01f, -.02f}, scene.Run(1);
        const float beside = core::Length(scene.piece.at() - scene.hands[1].at);
        Check(beside < .30f, "it goes with the hand: " + std::to_string(beside));
        scene.hands[1].grip = 0;
        scene.Run(80);
        Check(!scene.piece.slot(), "an open hand puts it down");
    }
    {
        Worn scene;
        scene.piece.model.Put(1, {{}, {0, -.15f, -.15f}});    // its handle on the other side
        scene.Close(1, kOnArm + Vec3{0, .14f, .12f});  // at the front upper edge
        Check(scene.In(1) && scene.Has("\"by_edge\": 1"), "by the edge that the hand is at");
        // And back on the arm, as before.
        scene.session.limbs[0] = core::LimbNow{{-.19f, 0, 1.5f}, {-.24f, -.03f, 1.24f}, {-1, 0, 0}};
        scene.Run(40);
        scene.hands[1].grip = 0;
        scene.Run(10);
        Check(scene.Kind() == decima::kLeftArmSlot, "opened there it stays there: " + ds2::HandCargoReport());
    }
}

void OnlyWhereItIsMeant() {
    g_case = "it stays on the body";
    const auto stays = [](std::uint8_t kind, Vec3 at, int side, Vec3 hand, const char* why) {
        Worn scene(kind, at);
        scene.Close(side, hand);
        scene.Run(30);
        Check(scene.Kind() == kind && scene.Has("\"off_body\": 0"), why);
    };
    stays(decima::kLeftArmSlot, kOnArm, 0, kOnArm + Vec3{0, .14f, 0}, "no hand takes it off its own arm");
    stays(decima::kLeftArmSlot, kOnArm, 1, kOnArm + Vec3{.30f, .14f, 0}, "nor one in front of the chest");
    constexpr Vec3 kHip{.24f, 0, .95f};
    stays(decima::kRightWaistSlot, kHip, 1, kHip + Vec3{.14f, 0, 0}, "nor one that closes beside the hip");
    {
        Worn scene;
        scene.hands[1].grip = 1;  // elsewhere, and only then to the case
        scene.Run(40);
        scene.hands[1].at = kOnArm + Vec3{0, .14f, 0};
        scene.Run(30);
        Check(scene.Kind() == decima::kLeftArmSlot, "nor one that comes closed");
    }
    {
        Worn scene;
        scene.session.game.fits = [](std::uint8_t kind) { return kind < 8; };
        scene.Close(1, kOnArm + Vec3{0, .14f, 0});
        Check(scene.Kind() == decima::kLeftArmSlot, "nor where the game says that it does not fit the hand");
    }
    {
        Worn scene;
        auto& loose = scene.session.game.Add(78, kNormal, kOnArm + Vec3{0, .42f, -.15f});
        scene.Close(1, kOnArm + Vec3{0, .19f, 0});  // six centimetres from one, in the edge of the other
        scene.Run(10);
        Check(loose.slot() == scene.session.game.hands[1].slot && scene.Kind() == decima::kLeftArmSlot, "a free piece in the hand comes first");
    }
    {
        Worn scene;
        scene.hands[1].elsewhere = true;
        scene.Close(1, kOnArm + Vec3{0, .14f, 0});
        Check(scene.Kind() == decima::kLeftArmSlot, "nor a hand that holds an edge of the scenery");
    }
}

void OffTheWaist() {
    g_case = "off the waist";
    constexpr Vec3 kHip{.24f, 0, .95f};
    for (const int side : {0, 1}) {
        Worn scene(decima::kRightWaistSlot, kHip);
        scene.Close(side, kHip + Vec3{side ? .09f : -.09f, 0, 0});
        Check(scene.In(side), "either hand takes it: " + ds2::HandCargoReport());
    }
}

// Eyes 1.7 m over the ground that look this way, in model space.
core::Pose Eyes(Vec3 way) {
    way = way * (1 / core::Length(way));
    auto right = core::Cross(way, {0, 0, 1});
    right = right * (1 / core::Length(right));
    return {core::FromAxes(right, core::Cross(right, way), way * -1.f), {0, 0, 1.7f}};
}

// The canteen hangs at the left hip and the gun at the right one. The hand that closes there may want them, and not the piece.
void WhereTheCanteenAndTheGunAre() {
    g_case = "at the canteen or the holster";
    constexpr Vec3 kAhead{0, 1, 0};
    for (const int side : {0, 1}) {
        const auto kind = side ? decima::kRightWaistSlot : decima::kLeftWaistSlot;
        const Vec3 hip = side ? Vec3{.28f, -.02f, 1.02f} : Vec3{-.20f, -.08f, 1.04f};
        const Vec3 down = hip - Vec3{0, 0, 1.7f};
        {
            Worn scene(kind, hip);
            scene.session.head = Eyes(kAhead);
            scene.Close(side, hip);
            Check(scene.Kind() == kind, "without a look the piece stays: " + ds2::HandCargoReport());
            Check(scene.Has(side ? "\"closed_at\": \"holster\"" : "\"closed_at\": \"canteen\""), "and the report has the place");
            Check(scene.Has("\"left_on\": 1") && scene.Has(side ? "at the holster" : "at the canteen"), "and the report says why");
            // The closed hand lifts what it came for, past the piece and out of that place, and he looks down after it.
            scene.session.head = Eyes(down);
            for (int i = 0; i < 20; ++i) scene.hands[side].at = scene.hands[side].at + Vec3{0, .004f, .012f}, scene.Run(1);
            Check(scene.Kind() == kind && scene.Has("\"left_on\": 1"), "and stays until that hand has opened");
            scene.hands[side].grip = 0;
            scene.Run(10);
            scene.Close(side, hip);
            Check(scene.In(side) && scene.Has("\"off_body\": 1"), "a new closing with a look has it: " + ds2::HandCargoReport());
        }
        {
            Worn scene(kind, hip);
            scene.session.head = Eyes(kAhead);
            scene.Close(1 - side, hip);
            Check(scene.In(1 - side), "the other hand has nothing else there");
        }
        {
            Worn scene(side ? decima::kLeftArmSlot : decima::kRightArmSlot, side ? kOnArm : Vec3{-kOnArm.x, kOnArm.y, kOnArm.z});
            scene.session.head = Eyes(kAhead);
            scene.Close(side, scene.piece.at() + Vec3{0, .20f, 0});
            Check(scene.In(side), "and off an arm it comes without a look, as before");
        }
    }
}

}  // namespace

int main() {
    OffTheArm();
    OnlyWhereItIsMeant();
    OffTheWaist();
    WhereTheCanteenAndTheGunAre();
}
