#include "decima/player_meshes.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <string>
#include <vector>

#include "decima/arm_pose.h"
#include "made_up_suit.h"

namespace {

using namespace made_up;
using decima::GloveState;
using decima::PartReach;
using decima::PartUnread;

std::size_t Unread(const decima::GloveReport& report) { return std::accumulate(report.unread.begin(), report.unread.end(), std::size_t{0}); }

void HandsWithoutAnEquippedGlove() {
    decima::GloveReport report;
    std::uint32_t name = 1000;
    for (const int wrapped : {0, 1, 2}) {
        Suit s(name += 10);
        if (wrapped) s.Wrap(1, wrapped == 1), s.Wrap(2, wrapped == 1);
        const auto pick = s.Read(&report);
        Check(pick && report.state == GloveState::Shown, "a suit's own hands need no equipped glove");
        Check(!pick->body[1] && !pick->body[2] && pick->body[0] && pick->body[3] && pick->body.count() == 2,
              "the hands stay and the rest of the suit goes");
        Check(!pick->owned[4] && report.parts == 4 && report.body == 2 && report.hands == 2 && !report.gloves && !Unread(report) && !report.covers,
              "what hangs from him is left alone, and the report counts it all");
    }
    // An equipped glove over them: both stay, as the game decides which of the two it draws.
    Suit s(1100);
    Put(s.player, 0xB0, 1u);
    s.gloves = {1100, 0};
    const auto pick = s.Read(&report);
    Check(pick && report.gloves == 1 && report.hands == 2 && pick->body.count() == 1, "an equipped glove adds to the hands");
}

void HandsOnlyWhenTheyAreHands() {
    decima::GloveReport report;
    const auto refused = [&](Suit& s, GloveState state, const char* why) { Check(!s.Read(&report) && report.state == state, why); };
    Suit cuffs(2000);
    cuffs.Move(1, {Elbow(0), Wrist(0)});
    cuffs.Move(2, {Elbow(1), Wrist(1)});
    refused(cuffs, GloveState::NoHandParts, "a cuff on each wrist is not a hand");
    Suit joined(2020);
    auto both = Suit::Hand(0);
    for (const auto joint : Suit::Hand(1)) both.push_back(joint);
    joined.Move(1, both);
    joined.Move(2, {kChest});
    const auto pick = joined.Read(&report);
    Check(pick && !pick->body[1] && pick->body[2], "one mesh may hold both hands");
    Suit hidden(2030);
    Put(hidden.parts, 0x30 + 0x2D, std::uint8_t{0});
    const auto own = hidden.Read(&report);
    Check(own && own->bare.count() == 1 && own->bare[1] && !own->body[1] && report.bare == 1 && report.dark == 1, "a hand of his that the game does not draw is to be shown");
    Put(hidden.parts, 0x30 + 0x2D, std::uint8_t{1});
    const auto forced = decima::FindGloveMeshes(hidden.model.data(), hidden.player.data(), kTables, &report, own->bare);
    Check(forced && *forced == *own && !report.dark, "and the answer stays the same once the view shows it");
    Check(hidden.Read()->bare.none(), "one that the game draws needs nothing");
    Put(hidden.parts, 0x30 + 0x2D, std::uint8_t{0});
    Put(hidden.parts, 0x30 + 8, hidden.model.data());
    refused(hidden, GloveState::OneHand, "a hidden hand of something else is not his");
    Suit alone(2040);
    for (const std::size_t i : {0, 3}) Put(alone.parts, i * 0x30 + 0x28, std::int32_t{-1});
    refused(alone, GloveState::NoBodyParts, "with nothing to hide there is nothing to do");
    // Lists that count from the mesh's own first joint always begin at the root.
    Suit local(2050);
    for (const std::size_t i : {1, 2}) {
        std::vector<std::uint16_t> joints(17);
        for (std::uint16_t j = 0; j < joints.size(); ++j) joints[j] = j;
        local.Move(i, joints);
    }
    refused(local, GloveState::OneHand, "a list in another order never shows both hands");
}

// His suit of S026: bare hands in the player's model that the game hides, and the hands in sight brought by something else.
void TheHandsThatTheSuitBrings() {
    decima::GloveReport report;
    std::uint32_t name = 2100;
    const auto with = [](int side, std::vector<std::uint16_t> more) {
        auto joints = Suit::Hand(side);
        joints.insert(joints.end(), more.begin(), more.end());
        return joints;
    };
    const auto bare_hidden = [](Suit& s) {
        for (const std::size_t i : {1, 2}) Put(s.parts, i * 0x30 + 0x2D, std::uint8_t{0});
    };
    // Gloves with a sleeve, in the player's model.
    Suit sleeves(name += 10);
    bare_hidden(sleeves);
    Put(sleeves.parts, 4 * 0x30 + 8, sleeves.player.data());
    sleeves.Move(3, with(0, {kArm}));
    sleeves.Move(4, with(1, {kArm + kPerArm}));
    auto pick = sleeves.Read(&report);
    Check(pick && pick->body.count() == 1 && pick->body[0] && report.state == GloveState::Shown, "a glove with its sleeve is a hand when no other shows it");
    Check(report.finger_parts == 4 && report.fingers[2].part == 3 && report.fingers[2].reach == PartReach::Arm && report.fingers[2].sides == 1 &&
          report.fingers[2].shown && report.fingers[2].kept && !report.fingers[0].shown, "and the report names it");
    for (const std::size_t i : {1, 2}) Put(sleeves.parts, i * 0x30 + 0x2D, std::uint8_t{1});
    pick = sleeves.Read();
    Check(pick && pick->body.count() == 3 && !pick->body[1] && !pick->body[2], "with the bare hands in sight the sleeves go");

    // One mesh of jacket and gloves. Too much of him stays, but his hands are there, and the rest goes.
    Suit whole(name += 10);
    bare_hidden(whole);
    auto jacket = with(0, {kChest, kArm, kArm + kPerArm});
    for (const auto joint : Suit::Hand(1)) jacket.push_back(joint);
    whole.Move(0, jacket);
    pick = whole.Read(&report);
    Check(pick && pick->body[0] && pick->body[3] && pick->bare.count() == 2 && pick->bare[1] && pick->bare[2], "his own hands stand in for a jacket that has them in one piece");
    for (const std::size_t i : {1, 2}) whole.Move(i, {kChest});
    whole.names[0] = name += 10;
    pick = whole.Read(&report);
    Check(pick && !pick->body[0] && pick->body[3] && pick->bare.none(), "without hands of his own that jacket stays");
    Suit half(name += 10);
    half.Move(0, with(1, {kChest}));
    Put(half.parts, 2 * 0x30 + 0x2D, std::uint8_t{0});
    pick = half.Read();
    Check(pick && pick->body[0] && !pick->body[1] && pick->body[3] && pick->bare.count() == 1 && pick->bare[2], "each hand is found by itself");

    // An equipped glove that reaches the chest, over a jacket with hands of its own.
    Suit power(name += 10);
    bare_hidden(power);
    power.Move(0, jacket);
    power.Move(3, jacket);
    Put(power.player, 0xB0, 1u);
    power.gloves = {power.names[3], 0};
    pick = power.Read(&report);
    Check(pick && pick->body[0] && !pick->body[3], "the equipped glove shows the hands, whatever else it follows");
    power.Move(0, {kChest});
    power.names[3] = power.gloves[0] = name += 10;
    power.Move(3, {kArm});
    pick = power.Read(&report);
    Check(pick && pick->bare.count() == 2, "but not when it carries no fingers");
}

// Clothes come as models of their own over the player's, with an entity each, and all of them stand in the player's list.
void TheClothesOverHisModel() {
    decima::GloveReport report;
    std::array<std::byte, 0x100> cover{}, stranger{};
    Suit gloves(2210);
    Put(stranger, 0x80, gloves.model.data());
    gloves.Move(4, [] {
        auto both = Suit::Hand(0);
        for (const auto joint : Suit::Hand(1)) both.push_back(joint);
        return both;
    }());
    for (const std::size_t i : {1, 2}) Put(gloves.parts, i * 0x30 + 0x2D, std::uint8_t{0});
    auto pick = gloves.Read(&report);
    Check(pick && pick->bare.count() == 2 && !pick->owned[4], "a part of something else is not his glove");
    Put(gloves.parts, 4 * 0x30 + 8, stranger.data());
    pick = gloves.Read();
    Check(pick && pick->bare.count() == 2 && !pick->owned[4], "nor one below somebody else");
    Put(cover, 0x80, gloves.player.data());
    Put(gloves.parts, 4 * 0x30 + 8, cover.data());
    Put(gloves.parts, 4 * 0x30 + 0x28, std::int32_t{0});  // the first of its own entity, as part 0 is of the player's
    pick = gloves.Read(&report);
    Check(pick && pick->bare.none() && pick->owned[4] && !pick->body[4] && report.covers == 1 && report.parts == 5 && pick->body[0] && pick->body[3],
          "gloves over his model are his hands");
    Suit coat(2220);
    Put(cover, 0x80, coat.player.data());
    Put(coat.parts, 3 * 0x30 + 8, cover.data());
    pick = coat.Read();
    Check(pick && pick->body[3] && pick->Index(coat.parts.data() + 3 * 0x30) == 3, "and a coat over it goes with the body");
    Suit bones(2230);  // the clothes bring a skeleton without the joints above the wrist
    for (const std::size_t i : {Elbow(0), Elbow(1), std::uint16_t{kArm}, std::uint16_t{kArm + kPerArm}}) bones.skeleton.names[i] = "JNT_X";
    Check(bones.Read(&report) && report.hands == 2, "with fewer joints a hand is still one");
}

// For eyes that are in his head: what only the head and the neck move.
void TheHead() {
    const auto find = [](const Suit& s) { return decima::FindHeadMeshes(s.model.data(), s.player.data(), kTables); };
    constexpr std::uint16_t kNeck = Wrist(1) + 14, kHead = Wrist(1) + 15;
    const auto name = [&](Suit& s) {  // two joints of a finger stand in for them
        s.skeleton.names[kNeck] = "JNT_CB_07_neck", s.skeleton.names[kHead] = "JNT_CB_08_head";
        Put(s.skeleton.joints, kNeck * 0x20 + 0x1C, static_cast<std::int16_t>(kChest));
        Put(s.skeleton.joints, kHead * 0x20 + 0x1C, static_cast<std::int16_t>(kNeck));
        Put(s.parts, 4 * 0x30 + 8, s.player.data());
        s.Move(1, {kChest, kNeck, kHead});  // a shirt with its collar
        s.Move(3, {kHead});
        s.Move(4, {kNeck, kHead});
    };
    Suit none(2400);
    Check(!find(none), "a skeleton that names no head has none to hide");
    Suit s(2410);
    name(s);
    auto head = find(s);
    Check(head && head->body.count() == 2 && head->body[3] && head->body[4] && head->bare.none(), "hair and a face go, and the shirt stays");
    Check(head->Index(s.parts.data() + 4 * 0x30) == 4 && head->owned[0], "among all the parts that are his");
    Put(s.parts, 4 * 0x30 + 0x28, std::int32_t{0});
    head = find(s);
    Check(head && head->body.count() == 1 && head->body[3], "what shares its geometry with the jacket stays too");
    std::array<std::byte, 0x100> cover{};
    Suit hat(2420);
    name(hat);
    Put(cover, 0x80, hat.player.data());
    Put(hat.parts, 4 * 0x30 + 8, cover.data());
    head = find(hat);
    Check(head && head->body[4], "a hat of its own entity goes with the head");
    Put(cover, 0x80, hat.model.data());
    head = find(hat);
    Check(head && !head->body[4] && !head->owned[4], "but not somebody else's");
    Put(hat.model, 0x48, hat.model.data());
    Check(!find(hat), "and nothing is hidden of a model that is not the player's");
}

// The lashes of his face and the hair have models of their own, whose joints need not say that they are of a head.
void TheModelsOfHisFaceAndHair() {
    const auto find = [](const Suit& s) { return decima::FindHeadMeshes(s.model.data(), s.player.data(), kTables); };
    std::uint32_t name = 2450;
    for (int which = 0; which < 4; ++which) {
        const std::size_t of_body = which < 2 ? 0x38 : 0x40, of_model = which % 2 ? 0x38 : 0x20;
        Suit s(name += 10);
        std::array<std::byte, 0x40> setting{};
        std::array<std::byte, 0xA0> face{};
        std::array<const void*, 2> parts{s.assets[3].part.data(), s.assets[4].part.data()};
        Put(s.asset, of_body, setting.data());
        Put(setting, 0x28, face.data());
        PutList(face, of_model, parts.size(), parts.data());
        Check(!find(s), "another kind of thing is no model of his face");
        Suit again(name += 10);
        Put(again.asset, of_body, setting.data());
        Put(face, 0, kTables.art_model);
        parts = {again.assets[3].part.data(), again.assets[4].part.data()};
        const auto head = find(again);
        Check(head && head->body.count() == 1 && head->body[3], "what stands in it goes with the head, and only what is his");
        const auto hands = again.Read();
        Check(hands && !hands->body[1] && !hands->body[2], "and his hands are found as ever");
        Put(face, 0, std::uintptr_t{0});
        Check(!find(again), "a model that goes while his parts stay leaves them as any other");
        Put(face, 0, kTables.art_model);
        Check(find(again).has_value(), "and one that comes later brings them back");
    }
}

// A ring or a watch: a mesh without joints that hangs from the one its part names.
void ARigidPieceGoesWithItsJoint() {
    decima::GloveReport report;
    Suit s(2300);
    const decima::JointId wrist{77, 5}, chest{77, 6};
    Put(s.skeleton.joints, Wrist(0) * 0x20, wrist);
    Put(s.skeleton.joints, kChest * 0x20, chest);
    Put(s.body, 0x48, s.skeleton.header.data());
    Put(s.parts, 4 * 0x30 + 8, s.player.data());
    for (const std::size_t i : {3, 4}) Put(s.assets[i].mesh, 0, kTables.rigid);
    Put(s.assets[3].part, 0x58, chest);
    Put(s.assets[4].part, 0x58, wrist);
    const auto pick = s.Read(&report);
    Check(pick && pick->body[3] && !pick->body[4] && !Unread(report), "what hangs from the wrist stays with the hand");
    const auto unknown = [&](std::uint32_t name, auto&& change) {
        Suit other(name);
        Put(other.skeleton.joints, Wrist(0) * 0x20, wrist);
        Put(other.body, 0x48, other.skeleton.header.data());
        Put(other.assets[3].mesh, 0, kTables.rigid);
        Put(other.assets[3].part, 0x58, wrist);
        change(other);
        const auto found = other.Read(&report);
        Check(found && found->body[3] && report.unread[static_cast<std::size_t>(PartUnread::Joint)] == 1, "with an unknown joint it is the body");
    };
    unknown(2310, [&](Suit& o) { Put(o.assets[3].part, 0x58, chest); });
    unknown(2320, [](Suit& o) { Put(o.assets[3].part, 0x58, decima::JointId{}); });
    unknown(2330, [](Suit& o) { Put(o.body, 0, kTables.part); });
    unknown(2340, [](Suit& o) { Put(o.asset, 0, kTables.part); });
}

void UnknownAssetsChangeNothing() {
    decima::GloveReport report;
    std::uint32_t name = 3000;
    const auto refused = [&](auto&& change, std::size_t unread, PartUnread why, const char* what) {
        Suit s(name += 10);
        s.Move(0, {kChest});
        change(s);
        Check(!s.Read(&report) && report.state != GloveState::Shown && Unread(report) == unread &&
              report.unread[static_cast<std::size_t>(why)] == unread, what);
    };
    refused([](Suit& s) { Put(s.assets[1].part, 0, kTables.lod); }, 1, PartUnread::NoPart, "another kind of part is not read");
    refused([](Suit& s) { Put(s.parts, 0x30, std::uintptr_t{0}); }, 1, PartUnread::NoPart, "nor an entry without one");
    refused([](Suit& s) { Put(s.assets[1].mesh, 0, std::uintptr_t{0x1234}); }, 1, PartUnread::Mesh, "an unknown mesh is the body");
    refused([](Suit& s) { Put(s.assets[2].list, 0, std::uintptr_t{0x1234}); }, 1, PartUnread::Mesh, "and so is one with an unknown list");
    refused([](Suit& s) { Put(s.assets[2].list, 0x20, 0u); }, 1, PartUnread::Mesh, "or an empty one");
    refused([](Suit& s) { s.assets[2].joints[3] = 5000; }, 1, PartUnread::Mesh, "or an impossible joint");
    refused([](Suit& s) { s.assets[2].joints[3] = Skeleton::kCount; }, 1, PartUnread::Skeleton, "or a joint past this skeleton");
    refused([](Suit& s) { Put(s.assets[2].mesh, 0x60, s.asset.data()); }, 1, PartUnread::Mesh, "or another skeleton type");
    refused([](Suit& s) { Put(s.assets[2].part, 0x20, reinterpret_cast<void*>(std::uintptr_t{8})); }, 1, PartUnread::Mesh, "or a mesh that is gone");
    refused([](Suit& s) { s.skeleton.names[Wrist(0)] = s.skeleton.names[Wrist(1)] = "JNT_LB_XXX"; }, 4, PartUnread::Skeleton,
            "a skeleton without named hands gives none");
    Suit prefab(name += 10);
    Put(prefab.assets[1].part, 0, kTables.prefab_part);
    Check(prefab.Read(&report) && !Unread(report), "a part out of a prefab is a part");
}

void AMeshThatLoadsLater() {
    decima::GloveReport report;
    Suit s(4000);
    Put(s.assets[1].part, 0x20, static_cast<void*>(nullptr));
    Check(!s.Read(&report) && Unread(report) == 1 && report.unread[static_cast<std::size_t>(PartUnread::NoMesh)] == 1,
          "a hand still loading leaves the body");
    Put(s.assets[1].part, 0x20, s.assets[1].mesh.data());
    Sleep(1100);
    Check(s.Read(&report) && !Unread(report), "and is recognised once it is there");
    for (auto& a : s.assets) Put(a.mesh, 0, std::uintptr_t{0});
    Check(s.Read(&report) && !report.skeleton_reads, "a complete reading is kept, as the visibility runs all the time");
}

// The first jump makes the model resolver pick out the hands. In S039 it had 157 parts,
// 109 without a hand skeleton and 17 without a mesh. A different draw order must not multiply the work.
void InterleavedClothes() {
    constexpr std::uint32_t count = 157;
    Suit s(5000);
    Skeleton coat;
    for (const auto side : {0, 1}) Put(coat.joints, Wrist(side) * 0x20 + 0x10, static_cast<const char*>("coat"));
    Put(s.assets[3].mesh, 0x60, coat.header.data());
    Put(s.assets[4].part, 0x20, std::uintptr_t{0});
    std::array<std::byte, 0x30 * count> parts{};
    std::array<std::uint32_t, count> names{};
    Put(s.render, 0x50, count);
    Put(s.render, 0x58, parts.data());
    Put(s.asset, 0x88, count);
    Put(s.asset, 0x90, names.data());
    decima::GloveReport report;
    const auto read = [&](bool interleaved) {
        for (std::uint32_t i = 0; i < count; ++i) {
            const bool shirt = interleaved ? i % 4 == 0 && i < 116 : i < 29;
            const auto part = i >= 140 ? 4 : i == 138 ? 1 : i == 139 ? 2 : shirt ? 0 : 3;
            names[i] = 5000 + i;
            Put(parts, i * 0x30, s.assets[part].part.data());
            Put(parts, i * 0x30 + 8, s.player.data());
            Put(parts, i * 0x30 + 0x28, i);
            Put(parts, i * 0x30 + 0x2D, std::uint8_t{1});
        }
        const auto hands = s.Read(&report);
        Check(hands && report.parts == 157 && report.hands == 2 && !hands->body[138] && !hands->body[139] &&
              report.unread[static_cast<std::size_t>(PartUnread::Skeleton)] == 109 &&
              report.unread[static_cast<std::size_t>(PartUnread::NoMesh)] == 17, "both orders keep the hands and leave the same parts unread");
        return report.skeleton_reads;
    };
    const auto together = read(false), apart = read(true);
    std::fprintf(stderr, "skeletons read, grouped %u, interleaved %u\n", unsigned(together), unsigned(apart));
    Check(together == 2 && apart == 2, "each skeleton is read once per pass, including the one with no wrists");
    // Another suit can reuse those addresses. Neither a missing wrist nor a previous hand carries over.
    names[0] += 5000;
    for (const auto side : {0, 1}) Put(coat.joints, Wrist(side) * 0x20 + 0x10, coat.names[Wrist(side)].c_str());
    Check(s.Read(&report) && Unread(report) == 17 && report.skeleton_reads == 2, "the new coat's wrists are read");
    names[0] += 5000;
    for (const auto side : {0, 1}) Put(s.skeleton.joints, Wrist(side) * 0x20 + 0x10, static_cast<const char*>("shirt"));
    Check(!s.Read(&report) && report.state == GloveState::NoHandParts, "the new shirt cannot borrow the old hands");
}

}  // namespace

int main() {
    Fixture f;
    for (std::size_t i = 0; i < f.names.size(); ++i) Put(f.parts, i * 0x30 + 0x2D, std::uint8_t{1});
    const auto pick = f.Read();
    Check(pick && pick->size == 5, "the equipped glove part names must resolve in the player's actual art-part list");
    Check(pick->body[0] && pick->body[3] && pick->body.count() == 2, "only the body requests shadow-only drawing");
    Check(pick->Index(f.parts.data() + 0x30) == 1 && !pick->body[1] && !pick->body[2], "both gloves retain native visibility");
    Check(!pick->Index(f.parts.data() + 4 * 0x30) && !pick->Index(f.parts.data() + 1),
          "external attachments and an inexact part pointer have no effect");
    Put(f.glove, 0x80, std::uint8_t{1});
    f.names[1] = 601;
    f.names[2] = 602;
    Check(!f.Read(), "an item changing before its native update cannot use the previous glove meshes");
    Put(f.glove, 0x80, std::uint8_t{2});
    f.names[1] = 502;
    f.names[2] = 999;
    const auto partial = f.Read();
    Check(partial && !partial->body[1] && partial->body[2], "a glove name that this body lacks is passed over, as the game does");
    f.names[1] = 998;
    decima::GloveReport report;
    Check(!f.Read(&report) && report.state == GloveState::NoHandParts && report.item == 2, "with none of them the full body stays");
    f.names[1] = 502;
    f.names[2] = 503;
    for (const std::size_t i : {1, 2}) Put(f.parts, i * 0x30 + 0x2D, std::uint8_t{0});
    Check(!f.Read(&report) && report.state == GloveState::HandsHidden, "gloves that the game hides cannot replace the body");
    for (const std::size_t i : {1, 2}) Put(f.parts, i * 0x30 + 0x2D, std::uint8_t{1});
    Put(f.parts, 3 * 0x30 + 0x28, std::int32_t{1});
    Check(!f.Read(), "a body part sharing a glove's actual renderer index cannot shadow the glove");
    Check(decima::RefreshPlayerMeshes(f.model.data(), f.player.data(), kTables) &&
          f.model[0x2CED] == std::byte{1}, "turning off the fit requests a native visibility refresh");
    Check(!decima::RefreshPlayerMeshes(f.model.data(), f.asset.data(), kTables), "another player cannot refresh this model");
    HandsWithoutAnEquippedGlove();
    HandsOnlyWhenTheyAreHands();
    TheHandsThatTheSuitBrings();
    TheClothesOverHisModel();
    TheHead();
    TheModelsOfHisFaceAndHair();
    ARigidPieceGoesWithItsJoint();
    UnknownAssetsChangeNothing();
    AMeshThatLoadsLater();
    InterleavedClothes();
}
