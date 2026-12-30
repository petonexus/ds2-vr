// The part of the game that takes a piece of cargo into a hand and lets it go, played inside the test for the real
// src/ds2/hand_cargo.cpp and its hooks. Every step names the function of DS2.exe 1.10.89.0 that it copies. The clock is the
// test's, so a second takes no time and every frame rate is exact.
#pragma once

#include <windows.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <malloc.h>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "core/throw_motion.h"
#include "decima/cargo_hang.h"
#include "decima/cargo_physics.h"
#include "decima/hand_cargo.h"
#include "decima/load_order.h"
#include "decima/record.h"
#include "ds2/hand_cargo.h"
#include "ds2/steering.h"

namespace cargo_game {

using Address = std::uintptr_t;
using core::Vec3;

inline std::string g_case;  // what the checks of this moment are about
inline std::atomic<double> g_catch = 0;  // the live switch cargo.catch
inline std::atomic<double> g_strikes = 1;  // the live switch cargo.strikes
constexpr std::uint64_t kThrower = 0x42;   // the player's handle
inline double g_started = 100000;        // when the last game began: the mod keeps its times over a new one, and no clock goes back

inline void Check(bool ok, std::string_view why) {
    if (ok) return;
    std::fprintf(stderr, "cargo release: %s%s%.*s\n", g_case.c_str(), g_case.empty() ? "" : ": ", static_cast<int>(why.size()),
                 why.data());
    std::exit(1);
}

inline std::atomic<double> g_vehicle_mode = 0;  // the live number cargo.vehicle

// The game's own image. This program's uninitialized data covers the addresses where the mod looks for the game's types.
inline std::byte g_image[0x6240000];

inline std::byte* Image(std::size_t rva) {
    auto* at = reinterpret_cast<std::byte*>(GetModuleHandleW(nullptr)) + rva;
    Check(at >= g_image && at < g_image + sizeof g_image, "the test's image covers the game's address");
    return at;
}

template <typename T>
T& Field(Address at, std::size_t offset = 0) { return *reinterpret_cast<T*>(at + offset); }

struct Block {  // zeroed, on 16 bytes as the game's allocator gives
    explicit Block(std::size_t size) : bytes(static_cast<std::byte*>(_aligned_malloc(size, 16))) { std::memset(bytes, 0, size); }
    ~Block() { _aligned_free(bytes); }
    Block(const Block&) = delete;
    Block& operator=(const Block&) = delete;
    Address at() const { return reinterpret_cast<Address>(bytes); }
    std::byte* bytes;
};

// EDSGameBaggageListItem_BaggageCaseType
enum Case : std::uint8_t { kNormal = 0, kWeapon = 2, kMaterial = 7, kCart = 8 };

constexpr float kGravity = 9.81f;
constexpr double kAnimation = .35;  // from the start of the put-down to its frame, as filmed in the headset at 29:33 and 30:41

inline Address Table(std::size_t rva) { return reinterpret_cast<Address>(Image(rva)); }

// OrientationHelperLink: a joint by name, and an offset whose rows are the axes and the place.
struct Link {
    std::array<std::uint64_t, 2> joint{};
    std::array<std::array<float, 4>, 4> offset{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
};

// A SkinnedModel in its current pose: joints without parents, named by their number and one.
struct Model {
    Block model{0x3E0}, skeleton{0xA0}, joints{4 * 0x20}, pose{4 * 0x30};
    explicit Model(Address owner) {
        Field<Address>(model.at()) = Table(0x312F898);
        Field<Address>(model.at(), 0x48) = owner;
        Field<Address>(model.at(), 0xF0) = skeleton.at();
        Field<Address>(model.at(), 0x110) = pose.at();
        Field<Address>(model.at(), 0x118) = pose.at() + 4 * 0x30;
        Field<Address>(skeleton.at()) = Table(0x344B558);
        Field<std::int32_t>(skeleton.at(), 0x30) = Field<std::int32_t>(skeleton.at(), 0x34) = 4;
        Field<Address>(skeleton.at(), 0x38) = joints.at();
        for (int i = 0; i < 4; ++i) {
            Field<std::uint64_t>(joints.at(), i * 0x20) = static_cast<std::uint64_t>(i) + 1;
            Field<std::int16_t>(joints.at(), i * 0x20 + 0x1C) = -1;
            Put(i, {});
        }
    }
    void Put(int joint, const core::Pose& to) {
        const auto x = core::Rotate(to.orientation, {1, 0, 0}), y = core::Rotate(to.orientation, {0, 1, 0}), z = core::Rotate(to.orientation, {0, 0, 1});
        const auto& p = to.position;
        Field<std::array<float, 12>>(pose.at(), joint * 0x30) = {x.x, y.x, z.x, p.x, x.y, y.y, z.y, p.y, x.z, y.z, z.z, p.z};
    }
    core::Pose At(int joint) const {
        const auto& m = Field<std::array<float, 12>>(pose.at(), joint * 0x30);
        return {core::FromAxes({m[0], m[4], m[8]}, {m[1], m[5], m[9]}, {m[2], m[6], m[10]}), {m[3], m[7], m[11]}};
    }
};

struct Piece {
    Block info{0x140}, type{0x90}, entity{0x190}, component{0x4B0}, group{0x68}, entries{0x140}, body{0x98};
    Block mover{0x490}, bound{0x18}, resource{0x80}, links{3 * sizeof(Link)}, components{16};
    Model model{entity.at()};  // its joint 1 is the handle
    std::unique_ptr<Block> release;  // what component +0x218 points at
    int leaving = -1;                // frames since it left its slot, until 0x11BED00 has ended its clearance check
    Vec3 velocity{}, spin{};         // what the physics body does
    int placings = 0;                // by the mover
    Vec3 wanted;                     // where its call before put it, without the swing
    double freed_at = -1;            // the game's clock when it left a hand, and where that was
    Vec3 freed_from{};

    Piece(std::uint64_t id, Case kind, Vec3 at) {
        Field<std::uint64_t>(info.at(), 0x18) = id;
        Field<Address>(info.at(), 0x38) = type.at();
        Field<std::uint8_t>(info.at(), 0x83) = 4;
        Field<Address>(info.at(), 0xF8) = entity.at() + 0x20;
        Field<std::uint8_t>(type.at(), 0x49) = kind;
        Field<std::array<Vec3, 3>>(entity.at(), 0x100) = {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
        Field<std::array<float, 8>>(entity.at(), 0x170) = {-.25f, -.2f, -.15f, 0, .25f, .2f, .15f, 0};
        Field<Address>(entity.at(), 0xC8) = group.at();
        Field<std::int32_t>(group.at(), 0x58) = 1;
        Field<Address>(group.at(), 0x60) = entries.at();
        Field<Address>(entries.at(), 0xC0) = body.at();
        Field<std::uint8_t>(entries.at(), 0x138) = 4;
        Field<Address>(body.at(), 0x58) = 1;
        Field<Address>(component.at(), 0x48) = entity.at();
        Field<Address>(component.at(), 0x58) = info.at();
        Field<Address>(component.at()) = Table(0x327CF28);
        Field<Address>(component.at(), 0x30) = resource.at();
        Field<Address>(resource.at()) = Table(0x327D068);
        Field<std::int32_t>(resource.at(), 0x50) = 3;
        Field<Address>(resource.at(), 0x58) = links.at();
        for (int i = 0; i < 3; ++i) Field<Link>(links.at(), i * sizeof(Link)) = {{2, 0}};
        Field<std::int32_t>(entity.at(), 0xA0) = 2;
        Field<Address>(entity.at(), 0xA8) = components.at();
        Field<Address>(components.at()) = component.at();
        Field<Address>(components.at(), 8) = model.model.at();
        Field<Address>(mover.at()) = Table(0x337CA58);
        Field<Address>(mover.at(), 0x48) = entity.at();
        Move(at);
    }
    std::uint64_t id() const { return Field<std::uint64_t>(info.at(), 0x18); }
    Address slot() const { return Field<Address>(info.at(), 0x98); }
    float& hold() const { return Field<float>(component.at(), 0x484); }
    std::int32_t& gate() const { return Field<std::int32_t>(component.at(), 0x128); }
    Vec3 at() const {
        const auto& p = Field<std::array<double, 3>>(entity.at(), 0xE8);
        return {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])};
    }
    core::Pose pose() const {
        const auto& axes = Field<std::array<Vec3, 3>>(entity.at(), 0x100);
        return {core::FromAxes(axes[0], axes[1], axes[2]), at()};
    }
    void Turn(core::Quat to) {
        Field<std::array<Vec3, 3>>(entity.at(), 0x100) = {core::Rotate(to, {1, 0, 0}), core::Rotate(to, {0, 1, 0}), core::Rotate(to, {0, 0, 1})};
    }
    void Move(Vec3 to) {
        for (const auto place : {entity.at() + 0xE8, info.at() + 0x40}) Field<std::array<double, 3>>(place) = {to.x, to.y, to.z};
    }
};

struct Hand {
    Block plugin{0x150 + 0x160}, holding{0x140}, entry{0x118}, list{8}, row{8};
    Address slot = 0;
    int arriving = 0;    // frames until the piece it is taking is in the hand
    bool event = false;  // the put-down animation has shown its frame
    int releases = 0;
    bool catching = false;  // the game's holding state runs, flags 207 and 208
    int put_downs = 0;      // the times that the game began one, with its animation
    Address pickup() const { return plugin.at() + 0x150; }
    std::uint64_t held() const { return Field<std::uint64_t>(holding.at(), 0xD0); }
    bool going_down() const { return Field<std::uint8_t>(holding.at()) & 1; }
};

struct Game {
    Block player{0x57C0};
    Model body{player.at()};  // joints 1 and 2 are the wrists, 3 is on the back
    Link hook;                // of either hand, in its wrist
    bool hangs = false;       // held pieces go where their mover puts them, instead of to the controller
    Block pad{0x25120}, parameters{0x7080}, controller{0x7550}, carrier{0x60}, carried{0x60}, slots{7 * 0x1D0}, manager{16}, truck{0x1D0};
    std::array<Hand, 2> hands;
    struct Shelf { Block entry{0x118}, list{8}, row{8}; };
    std::array<Shelf, 4> limbs;  // the slots after the first three: left arm, right arm, left waist, right waist
    Block bed_entry{0x118}, bed_list{8}, bed_row{16 * 8};  // the truck's
    std::uint64_t lost = 0;      // a piece that the truck drops out of its load while it is laid out anew
    std::function<bool(std::uint8_t kind)> fits;
    std::function<bool(Address slot, bool only_ask)> sorts;  // the pieces of a slot, for load_settle_tests.cpp
    std::function<bool(Hand&, std::uint8_t kind)> stows;     // the request to put a held piece on the back, for gun_slap_tests.cpp
    std::atomic<double> settle = 0;                          // the live switch cargo.settle
    std::vector<std::unique_ptr<Piece>> pieces;
    double clock = g_started += 1'000'000;  // milliseconds
    int free_after = 0, hold_after = 0;  // frames from the release to the first free tick, and to the carrier's hold
    bool steered = true, other_camera = false;
    const void* camera_player = nullptr;
    std::map<void*, void*> detours;
    std::map<std::string, void*, std::less<>> places;
    std::string log;
    // The game's list of blows with the one of a thrown piece, and the instruction that reads it.
    Block blow{0x28}, blows{8}, blow_list{0x30}, blow_read{16};
    std::optional<Vec3> foe{};     // somebody who can be struck
    std::vector<std::uint64_t> struck{};  // the pieces that struck him, and whose throw each was
    std::vector<std::uint64_t> throwers{};

    // EDSPlayerActionFlag. The left hand has the number after the right one's.
    static constexpr int kPutDown = 205, kCatch = 207, kSwap = 211;
    std::uint32_t& Word(int flag) const { return Field<std::uint32_t>(parameters.at(), 0x5D0 + 4 * static_cast<std::size_t>(flag / 32)); }
    void Set(int flag, bool on) { Word(flag) = (Word(flag) & ~(1u << flag % 32)) | static_cast<std::uint32_t>(on) << flag % 32; }
    bool Has(int flag) const { return Word(flag) >> flag % 32 & 1; }
    int Left(const Hand& hand) const { return &hand == &hands[0]; }

    Piece* Find(std::uint64_t id) {
        for (auto& piece : pieces) if (piece->id() == id) return piece.get();
        return nullptr;
    }
    Piece* In(Address slot) {
        for (auto& piece : pieces) if (piece->slot() == slot) return piece.get();
        return nullptr;
    }
    Piece& Add(std::uint64_t id, Case kind, Vec3 at) {
        auto& piece = *pieces.emplace_back(std::make_unique<Piece>(id, kind, at));
        List();
        return piece;
    }
    void List() {  // 0x11DA360
        Field<std::int32_t>(pad.at(), 0x12D98) = static_cast<std::int32_t>(pieces.size());
        for (std::size_t i = 0; i < pieces.size(); ++i) Field<Address>(pad.at(), 0xD98 + 8 * i) = pieces[i]->info.at();
    }
    void Place(Hand& hand, Piece* piece) {
        Field<std::int32_t>(hand.slot, 0x10) = piece != nullptr;
        Field<Address>(hand.slot, 0x18) = hand.row.at();
        Field<Address>(hand.row.at()) = hand.entry.at();
        Field<std::uint16_t>(hand.slot, 0x20) = piece ? 4 : 0;
        Field<std::uint16_t>(hand.slot, 0x24) = piece != nullptr;
        Field<std::int32_t>(hand.entry.at(), 0x108) = piece != nullptr;
        Field<Address>(hand.entry.at(), 0x110) = hand.list.at();
        Field<Address>(hand.list.at()) = piece ? piece->info.at() : 0;
        if (!piece) return;
        Field<Address>(piece->info.at(), 0x98) = hand.slot;
        Field<std::uint64_t>(hand.holding.at(), 0xD0) = piece->id();
        hand.catching = true;
        Set(kCatch + Left(hand), true);
        piece->gate() = 1;
        piece->velocity = piece->spin = {};
        Hang(*piece, 1 + static_cast<int>(&hand - hands.data()), hook);
    }
    void LayOut() {  // 0x1191E30: the truck's load, one stack of all that names its bed
        std::int32_t count = 0;
        for (auto& piece : pieces)
            if (piece->slot() == truck.at() && piece->id() != lost) Field<Address>(bed_row.at(), 8 * static_cast<std::size_t>(count++)) = piece->info.at();
        Field<std::int32_t>(truck.at(), 0x10) = count != 0;
        Field<Address>(truck.at(), 0x18) = bed_list.at();
        Field<Address>(bed_list.at()) = bed_entry.at();
        Field<std::uint16_t>(truck.at(), 0x20) = Field<std::uint16_t>(truck.at(), 0x24) = static_cast<std::uint16_t>(count);
        Field<std::int32_t>(bed_entry.at(), 0x108) = count;
        Field<Address>(bed_entry.at(), 0x110) = bed_row.at();
    }
    void Hang(Piece& piece, int joint, const Link& from);  // 0x11B9220, as a piece enters a slot: the hook and the handle
    void Stack(Piece& piece);                              // 0x11B9220 in every frame: the matrix, and never the handle

    template <typename R, typename... A>
    R Call(R (*function)(A...), A... arguments) {
        const auto detour = detours.find(reinterpret_cast<void*>(function));
        if (detour != detours.end()) function = reinterpret_cast<R (*)(A...)>(detour->second);
        return function(arguments...);
    }
};
inline Game* g_game = nullptr;

inline void Game::Hang(Piece& piece, int joint, const Link& from) {
    Field<Address>(piece.entity.at(), 0xC0) = piece.mover.at();
    Field<Address>(piece.mover.at(), 0x1A0) = 0;  // 0x285CF0 forgets the joint, and the mover finds it as it runs
    Field<std::int32_t>(piece.bound.at(), 0x10) = joint;
    Field<Link>(piece.mover.at(), 0xD0) = from;
    Field<Link>(piece.mover.at(), 0x280) = Field<Link>(piece.links.at());
    Stack(piece);
}
inline void Game::Stack(Piece& piece) {
    Field<decltype(Link::offset)>(piece.mover.at(), 0x60) = Link{}.offset;
    Field<std::uint8_t>(piece.mover.at(), 0xA0) = 1;
}
inline core::Pose PoseOf(const decltype(Link::offset)& m) {
    return {core::FromAxes({m[0][0], m[0][1], m[0][2]}, {m[1][0], m[1][1], m[1][2]}, {m[2][0], m[2][1], m[2][2]}), {m[3][0], m[3][1], m[3][2]}};
}
inline void HangPiece(void* mover, bool) {  // 0x1C8F570, for a player whose body stands at the origin without a turn
    const auto at = reinterpret_cast<Address>(mover);
    for (auto& piece : g_game->pieces) {
        if (piece->mover.at() != at) continue;
        Field<Address>(at, 0x1A0) = piece->bound.at();
        const auto& handle = Field<Link>(at, 0x280);
        const auto grip = handle.joint[0] ? core::Placed(piece->model.At(static_cast<int>(handle.joint[0]) - 1), PoseOf(handle.offset)) : core::Pose{};
        const auto back = core::Conjugate(grip.orientation);
        const auto hook = core::Placed(g_game->body.At(Field<std::int32_t>(piece->bound.at(), 0x10)), PoseOf(Field<Link>(at, 0xD0).offset));
        const auto stacked = Field<std::uint8_t>(at, 0xA0) ? core::Pose{} : PoseOf(Field<decltype(Link::offset)>(at, 0x60));
        const auto to = core::Placed(core::Placed(hook, {back, core::Rotate(back, grip.position) * -1}), stacked);
        // A piece that swings comes half the way from where the call before wanted it.
        const auto from = std::exchange(piece->wanted, to.position);
        piece->Turn(to.orientation);
        piece->Move(Field<std::uint8_t>(at, 0x485) ? (to.position + from) * .5f : to.position);
        ++piece->placings;
    }
}

inline Hand* OfHolding(void* holding) {
    for (auto& hand : g_game->hands) if (hand.holding.at() == reinterpret_cast<Address>(holding)) return &hand;
    return nullptr;
}

inline bool HandFree(Address pickup, bool) {  // 0x1087370: neither the holding state nor a request may be left over
    for (auto& hand : g_game->hands)
        if (hand.pickup() == pickup) return !hand.catching && !hand.going_down() && !(Field<std::uint8_t>(hand.holding.at(), 0xCC) & 0xE);
    return false;
}
inline std::uint8_t PieceFits(Address, Address slot) {  // 0x12384F0
    const auto kind = Field<std::uint8_t>(slot);
    return (g_game->fits && !g_game->fits(kind)) || (kind > 1 && g_game->In(slot)) ? 1 : 0;  // the back and a bed hold many
}
inline std::uint8_t MoveToSlot(Address, Address info, std::uint8_t kind, std::uint8_t) {  // 0x1239AD0, for the hands and the limbs
    for (std::size_t i = 0; i < 7; ++i) {
        const auto slot = g_game->slots.at() + i * 0x1D0;
        if (Field<std::uint8_t>(slot) != kind || kind == 1 || PieceFits(info, slot)) continue;
        for (auto& piece : g_game->pieces) {
            if (piece->info.at() != info) continue;
            for (auto& hand : g_game->hands) if (piece->slot() == hand.slot) g_game->Place(hand, nullptr);
            for (std::size_t k = 0; k < g_game->limbs.size(); ++k) {  // and off the limb where it hangs
                const auto worn = g_game->slots.at() + (k + 3) * 0x1D0;
                if (piece->slot() != worn) continue;
                Field<std::int32_t>(worn, 0x10) = 0;
                Field<std::uint16_t>(worn, 0x20) = Field<std::uint16_t>(worn, 0x24) = 0;
            }
            if (i < 2) {
                g_game->Place(g_game->hands[i], piece.get());
                g_game->LayOut();  // it can come off the truck
                continue;
            }
            auto& shelf = g_game->limbs[i - 3];
            Field<std::int32_t>(slot, 0x10) = 1;
            Field<Address>(slot, 0x18) = shelf.row.at();
            Field<Address>(shelf.row.at()) = shelf.entry.at();
            Field<std::uint16_t>(slot, 0x20) = Field<std::uint16_t>(slot, 0x24) = 1;
            Field<std::int32_t>(shelf.entry.at(), 0x108) = 1;
            Field<Address>(shelf.entry.at(), 0x110) = shelf.list.at();
            Field<Address>(shelf.list.at()) = info;
            Field<Address>(piece->info.at(), 0x98) = slot;
        }
    }
    return 1;  // also for a piece that was refused
}
inline bool StowRequest(void* holding, std::uint8_t kind) {
    auto* hand = OfHolding(holding);
    return hand && g_game->stows && g_game->stows(*hand, kind);
}
inline bool SortSlot(Address slot, bool only_ask, bool) { return g_game->sorts && g_game->sorts(slot, only_ask); }  // 0x1197D10

inline bool PutDownRequest(void* holding, const std::uint64_t* id) {  // 0x10DBAB0
    auto& asked = Field<std::uint8_t>(reinterpret_cast<Address>(holding), 0xCC);
    if (OfHolding(holding)->held() != *id || *id == decima::kNoPiece || (asked & 6)) return false;
    asked |= 4;
    return true;
}

template <int Side>
bool PickupTry(void*) {  // 0x1083EE0
    auto& hand = g_game->hands[Side];
    auto& request = Field<std::uint64_t>(hand.pickup(), 0x138);
    if (request == decima::kNoPiece || g_game->In(hand.slot)) return false;
    Field<std::uint64_t>(hand.pickup(), 0x78) = std::exchange(request, decima::kNoPiece);
    hand.arriving = 3;
    return true;
}

inline void HoldingUpdate(void* holding, float) {  // 0x10D9450: an empty hand that puts nothing down starts afresh
    auto& hand = *OfHolding(holding);
    if (g_game->In(hand.slot) || hand.going_down()) return;
    Field<std::uint8_t>(hand.holding.at()) = 0;
    Field<std::uint8_t>(hand.holding.at(), 0xCC) &= 0xFC;  // 0x10D88A0 leaves the put-down request to the end of the state
    Field<std::uint64_t>(hand.holding.at(), 0xD0) = decima::kNoPiece;
}

inline bool ReleaseSlot(Address slot, const void* block) {  // 0x1193490, 0x1192D80 and the clone at 0x1183FA0
    auto* piece = g_game->In(slot);
    for (auto& hand : g_game->hands) if (hand.slot == slot) g_game->Place(hand, nullptr);
    if (!piece) return true;
    Field<Address>(piece->info.at(), 0x98) = 0;
    piece->leaving = 0;
    piece->freed_at = g_game->clock;
    piece->freed_from = piece->at();
    if (!block) return true;
    piece->release = std::make_unique<Block>(0x60);
    std::memcpy(piece->release->bytes, block, 0x30);
    std::memcpy(piece->release->bytes + 0x40, static_cast<const std::byte*>(block) + 0x40, 0x14);
    Field<Address>(piece->component.at(), 0x218) = piece->release->at();
    auto& flags = Field<std::uint32_t>(piece->component.at(), 0x4A8);  // 0x11BE418
    flags &= ~0x800u;
    if (Field<std::uint8_t>(piece->release->at(), 0x44)) flags = (flags | 0x800) & ~0x1000u;
    return true;
}

inline void ReleaseHeld(void* holding) {  // 0x10DC9B0: the same block whether the animation or the time limit asked
    auto& hand = *OfHolding(holding);
    ++hand.releases;
    auto* piece = g_game->In(hand.slot);
    if (Field<Address>(hand.holding.at(), 0x130)) {
        g_game->Call(&ReleaseSlot, hand.slot, static_cast<const void*>(nullptr));
        if (piece) Field<Address>(piece->info.at(), 0x98) = g_game->truck.at();
        g_game->LayOut();
        Field<Address>(hand.holding.at(), 0x130) = 0;
    } else {
        alignas(16) std::array<std::byte, 0x60> block{};
        const auto at = reinterpret_cast<Address>(block.data());
        Field<std::uint64_t>(at) = decima::kNoPiece;
        Field<std::uint32_t>(at, 0x44) = 0x100;
        Field<float>(at, 0x48) = Field<float>(at, 0x50) = 1;
        g_game->Call(&ReleaseSlot, hand.slot, static_cast<const void*>(block.data()));
    }
    Field<std::uint64_t>(hand.holding.at(), 0xD0) = decima::kNoPiece;
}

// The address that the mod finds for that release. Whoever calls it meets the mod's hook, the mod too.
inline void ReleaseEntry(void* holding) { g_game->Call(&ReleaseHeld, holding); }

inline void PutDownState(Hand& hand, float seconds) {  // 0x10D8620, 0x10D91A0, 0x10DBD10 and 0x10DCED0
    auto& flags = Field<std::uint8_t>(hand.holding.at());
    if (hand.held() == decima::kNoPiece && !(flags & 1)) {  // nothing held or going down: the plugin ends, 0x102AD50 and 0x10D89D0
        Field<std::uint8_t>(hand.holding.at(), 0xCC) &= 0xE1;
        hand.catching = false;
        g_game->Set(Game::kCatch + g_game->Left(hand), false);
        return;
    }
    auto& passed = Field<float>(hand.holding.at(), 0x20);
    if (!(flags & 1)) {
        if (!(Field<std::uint8_t>(hand.holding.at(), 0xCC) & 4) || g_game->Has(Game::kSwap)) return;
        g_game->Set(Game::kPutDown + g_game->Left(hand), true);
        flags = 1;
        ++hand.put_downs;
        passed = 0;
        hand.event = false;
        return;
    }
    passed += seconds;
    const float limit = flags & 2 ? 5.f : 2.f;
    const bool shown = passed >= static_cast<float>(kAnimation);
    if ((shown && !std::exchange(hand.event, true)) || (passed > limit && g_game->In(hand.slot)))
        g_game->Call(&ReleaseHeld, reinterpret_cast<void*>(hand.holding.at()));
    if (passed > limit || passed > 2 * static_cast<float>(kAnimation)) {
        flags = 0;
        g_game->Set(Game::kPutDown + g_game->Left(hand), false);
    }
}

inline void PhysicsTick(void* component, float seconds) {  // 0x11B5BD0
    for (auto& piece : g_game->pieces) {
        if (piece->component.at() != reinterpret_cast<Address>(component)) continue;
        if (piece->gate()) {
            piece->hold() = 0;
            return;
        }
        if (auto* release = piece->release.get()) {
            auto& linear = Field<Vec3>(release->at(), 0x20);
            auto& angular = Field<Vec3>(release->at(), 0x30);
            if (core::Dot(linear, linear) >= 1e-12f) {
                piece->velocity = std::exchange(linear, Vec3{});
                if (core::Dot(angular, angular) >= 1e-12f) piece->spin = std::exchange(angular, Vec3{});
            }
        }
        auto& flags = Field<std::uint32_t>(piece->component.at(), 0x4A8);
        if (piece->release && (flags & 0x1800) == 0x800 && g_game->foe && core::Length(piece->at() - *g_game->foe) < .5f) {  // 0x11B6A00
            flags |= 0x1000;
            g_game->struck.push_back(piece->id());
            g_game->throwers.push_back(Field<std::uint64_t>(piece->release->at()));
        }
        if (piece->freed_at >= 0 && piece->at().z <= .15f) flags &= ~0x800u;  // it has come down
        if (piece->hold() > 0) {
            piece->hold() -= seconds;
            piece->velocity = piece->spin = {};
        }
        return;
    }
}

inline void AfterLeaving(Piece& piece) {  // 0x11B9220 and 0x11BED00, whose check is good for four frames
    if (piece.leaving < 0 || piece.slot()) return;
    const int passed = piece.leaving++;
    if (passed == g_game->free_after) piece.gate() = 0;
    if (passed < g_game->hold_after) return;
    const bool placed = piece.release && Field<std::uint8_t>(piece.release->at(), 0x45);
    if (placed && Field<std::uint8_t>(piece.type.at(), 0x49) == kCart) piece.hold() = 2;
    piece.leaving = -1;
}

inline void* FindPlace(const char* name, const char*) {
    const auto found = g_game->places.find(name);
    return found == g_game->places.end() ? nullptr : found->second;
}
inline std::uintptr_t FindPiece(Address, const std::uint64_t* id) {
    auto* piece = g_game->Find(*id);
    return piece ? piece->info.at() : 0;
}

// One player's body: at the world's origin, turned by `yaw` about the vertical.
struct Body {
    float yaw = 0;
    decima::BodyFrame Frame() const {
        const float c = std::cos(yaw), s = std::sin(yaw);
        return {{0, 0, 0}, {c, s, 0}, {-s, c, 0}, {0, 0, 1}};
    }
    Vec3 World(Vec3 model) const {
        const auto body = Frame();
        return body.right * model.x + body.forward * model.y + body.up * model.z;
    }
};

struct Controller {
    Vec3 at;  // model space: right, forward, up
    float grip = 0, trigger = 0;
    core::Quat turn{};  // of the wrist
    Vec3 short_by{};    // from the controller to the glove that is drawn, where the arm does not reach
    bool tracked = true;
    bool elsewhere = false;  // closed on an edge of the scenery
    std::optional<Vec3> glove;
    core::ThrowMotion motion;
};

inline void PutType(std::size_t table, std::size_t record, std::uint32_t size) {
    static std::size_t used = 0;
    auto* method = Image(0x2000000) + 16 * used++;
    const auto displacement = static_cast<std::int32_t>(Image(record) - (method + 7));
    method[0] = std::byte{0x48}, method[1] = std::byte{0x8D}, method[2] = std::byte{0x05}, method[7] = std::byte{0xC3};
    std::memcpy(method + 3, &displacement, sizeof displacement);
    std::memcpy(Image(table), &method, sizeof method);
    Image(record)[offsetof(decima::Record, kind)] = std::byte{4};
    std::memcpy(Image(record) + offsetof(decima::Record, size), &size, sizeof size);
}

// A player with both controllers in front of the game above.
class Session {
public:
    Game game;
    std::array<Controller, 2> controllers;
    Body body;
    std::array<std::optional<Vec3>, 2> shoulders{};
    core::Limbs limbs{};
    std::optional<core::Pose> head;  // of the player, in model space, or nothing that the mod knows of it

    Session() {
        g_game = &game;
        for (const auto& [table, record, size] : {std::tuple{0x324B550u, 0x43541B0u, 0xB6C40u}, {0x327DB30u, 0x436E080u, 0x1B0u},
                                                  {0x3245590u, 0x43515B0u, 0x7080u}, {0x325A130u, 0x435EAD0u, 0xA530u},
                                                  {0x327CA78u, 0x436CC00u, 0x36CE0u}, {0x337CA58u, 0x44826A0u, 0x490u},
                                                  {0x327CF28u, 0x436C5D0u, 0x4B0u}, {0x327D068u, 0x436C940u, 0x80u},
                                                  {0x312F898u, 0x41F01D0u, 0x3E0u}, {0x344B558u, 0x60562D0u, 0xA0u},
                                                  {0x33AF800u, 0x44BDC10u, 0x14A0u}, {0x33AB6B8u, 0x44BAE20u, 0x13E0u}})
            PutType(table, record, size);
        const auto table = &Table;
        Field<Address>(table(0x337CA58), 43 * 8) = reinterpret_cast<Address>(&HangPiece);
        Field<Address>(game.player.at(), 0xC8) = game.body.model.at();
        Field<std::array<Vec3, 3>>(game.player.at(), 0x100) = {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
        Field<Address>(game.player.at(), 0x56E0) = game.pad.at();
        Field<Address>(game.player.at(), 0x5658) = game.controller.at();
        Field<Address>(game.player.at(), 0x56C8) = game.parameters.at();
        Field<Address>(game.parameters.at()) = table(0x3245590);
        Field<std::int32_t>(game.controller.at(), 0x7548) = 1;  // the player's basic action state
        Field<Address>(game.player.at(), 0x56D8) = game.carrier.at();
        Field<Address>(game.pad.at()) = table(0x324B550);
        Field<Address>(game.controller.at()) = table(0x325A130);
        Field<Address>(game.carrier.at()) = table(0x327DB30);
        Field<Address>(game.carrier.at(), 0x50) = game.carried.at();
        Field<std::int32_t>(game.carried.at(), 0x28) = 7;
        Field<Address>(game.carried.at(), 0x30) = game.slots.at();
        for (std::size_t i = 0; i < 7; ++i) Field<std::uint8_t>(game.slots.at(), i * 0x1D0) = std::array<std::uint8_t, 7>{9, 8, 1, 5, 4, 7, 6}[i];
        for (int side : {0, 1}) {
            auto& hand = game.hands[side];
            hand.slot = game.slots.at() + side * 0x1D0;
            Field<Address>(hand.pickup(), 0x18) = game.player.at();
            Field<Address>(hand.pickup(), 0x60) = game.hands[1 - side].pickup();
            Field<std::uint8_t>(hand.pickup(), 0x68) = static_cast<std::uint8_t>(side);
            for (const std::size_t request : {0x78, 0x80, 0x128, 0x138}) Field<std::uint64_t>(hand.pickup(), request) = decima::kNoPiece;
            Field<Address>(hand.holding.at(), 0x28) = game.player.at();
            Field<std::uint8_t>(hand.holding.at(), 0x70) = static_cast<std::uint8_t>(side);
            Field<std::uint64_t>(hand.holding.at(), 0xD0) = decima::kNoPiece;
            controllers[side].at = {side ? .3f : -.3f, .3f, 1.2f};
        }
        // mov rax, [rip + the manager's global]
        auto* load = Image(0x2100000);
        const auto global = static_cast<std::int32_t>(Image(0x623EA48) - (load + 7));
        load[0] = std::byte{0x48}, load[1] = std::byte{0x8B}, load[2] = std::byte{0x05};
        std::memcpy(load + 3, &global, sizeof global);
        Field<Address>(game.manager.at()) = table(0x327CA78);
        Field<Address>(table(0x623EA48)) = game.manager.at();
        // The mod takes the free tick only at its own address: mov rax, PhysicsTick; jmp rax
        auto* tick = Image(decima::kCargoPhysicsTickRva);
        DWORD before = 0;
        Check(VirtualProtect(tick, 16, PAGE_EXECUTE_READWRITE, &before), "the free tick can run at the game's address");
        const auto code = reinterpret_cast<Address>(&PhysicsTick);
        tick[0] = std::byte{0x48}, tick[1] = std::byte{0xB8}, tick[10] = std::byte{0xFF}, tick[11] = std::byte{0xE0};
        std::memcpy(tick + 2, &code, sizeof code);

        const auto at = [&](const decima::Signature& signature, auto* function) {
            game.places[std::string(signature.name)] = reinterpret_cast<void*>(function);
        };
        at(decima::kCargoManagerLoad, load);
        at(decima::kFindCargoPiece, &FindPiece);
        at(decima::kHandFree, &HandFree);
        at(decima::kPieceFits, &PieceFits);
        at(decima::kPutDownRequest, &PutDownRequest);
        at(decima::kStowRequest, &StowRequest);
        at(decima::kMoveToSlot, &MoveToSlot);
        at(decima::kSortSlot, &SortSlot);
        at(decima::kLeftPickupTry, &PickupTry<0>);
        at(decima::kRightPickupTry, &PickupTry<1>);
        at(decima::kHoldingUpdate, &HoldingUpdate);
        at(decima::kReleaseHeld, &ReleaseEntry);
        at(decima::kReleaseSlot, &ReleaseSlot);
        at(decima::kCargoPhysicsTick, tick);
        at(decima::kHangPiece, &HangPiece);
        Field<std::uint16_t>(game.blow.at(), 0x20) = 0x292;
        Field<Address>(game.blows.at()) = game.blow.at();
        Field<std::int32_t>(game.blow_list.at(), 0x20) = 1;
        Field<Address>(game.blow_list.at(), 0x28) = game.blows.at();
        Field<std::int32_t>(game.blow_read.at(), 3) = 1;  // mov r10, [rip + 1]: eight bytes in
        Field<Address>(game.blow_read.at(), 8) = game.blow_list.at();
        at(decima::kAttackList, reinterpret_cast<void*>(game.blow_read.at()));
        Field<std::uint64_t>(game.player.at(), 0x320) = kThrower;
        game.camera_player = reinterpret_cast<const void*>(game.player.at());

        host_.log = [](const char* line) { g_game->log += line; };
        host_.hook = [](void* target, void* detour, void** original) {
            if (target == reinterpret_cast<void*>(&ReleaseEntry)) target = reinterpret_cast<void*>(&ReleaseHeld);
            *original = target;
            g_game->detours[target] = detour;
            return true;
        };
        host_.guard = [](void (*run)(void*), void* context) { return run(context), true; };
        host_.inside = &inside_;
        host_.value = [](const char* name, double) -> const std::atomic<double>* {
            const std::string_view asked(name);
            return asked == "cargo.catch" ? &g_catch : asked == "cargo.vehicle" ? &g_vehicle_mode : asked == "cargo.settle" ? &g_game->settle : asked == "cargo.strikes" ? &g_strikes : nullptr;
        };
        host_.find = &FindPlace;
        ds2::StartHandCargo(host_);
        Check(game.log.empty() && game.detours.size() == 7, "the mod hooks the hands, the release, the free tick and the mover");
        Feel();
    }
    ~Session() {
        ds2::StopHandCargo();
        g_game = nullptr;
    }

    // One frame: the game first, with what the mod left it, and then the pose of the player's model.
    void Frame(double ms) {
        game.clock += ms;
        const auto seconds = static_cast<float>(ms / 1000);
        TryPickup<0>();
        TryPickup<1>();
        for (int side : {0, 1}) {
            auto& hand = game.hands[side];
            if (auto* piece = game.In(hand.slot)) {
                if (game.hangs) game.Stack(*piece), game.Call(&HangPiece, reinterpret_cast<void*>(piece->mover.at()), true);
                else piece->Move(body.World(controllers[side].at));
            }
            game.Call(&HoldingUpdate, reinterpret_cast<void*>(hand.holding.at()), seconds);
        }
        for (auto& hand : game.hands) PutDownState(hand, seconds);
        if (between) between();
        for (auto& piece : game.pieces) {
            AfterLeaving(*piece);
            if (piece->slot()) continue;
            game.Call(reinterpret_cast<decima::CargoPhysicsTick*>(Image(decima::kCargoPhysicsTickRva)),
                      reinterpret_cast<void*>(piece->component.at()), seconds);
            if (piece->freed_at < 0 || piece->gate()) continue;  // it still lies where it was, or is not free yet
            piece->velocity.z -= kGravity * seconds;
            auto to = piece->at() + piece->velocity * seconds;
            if (to.z < .15f) to.z = .15f, piece->velocity = {};
            piece->Move(to);
        }
        if (loaded_) Feel();
    }
    // The mod is out, and the game goes on with what it finds.
    void Unload() {
        ds2::StopHandCargo();
        game.detours.clear();
        loaded_ = false;
    }
    bool misread = false;           // the hands' slots read as empty
    std::function<void()> between;  // after a hand let go and before the pieces' free tick

    void Lose(bool left, bool right) { ds2::LoseCargoHands(left, right); }  // the packet's own word for lost tracking

    void Feel() {
        const auto now = GetTickCount64();
        ds2::HandsNow hands{game.player.at(), body.Frame()};
        hands.held.emplace();
        hands.held->action = 1;
        hands.held->flags[0] = 4;
        hands.wrist_joints = {1, 2};
        hands.shoulders = shoulders;
        hands.limbs = limbs;
        hands.head = head;
        for (int side : {0, 1}) {
            auto& controller = controllers[side];
            game.body.Put(1 + side, {controller.turn, controller.at + controller.short_by});
            hands.held->cargo[side] = !misread && game.In(game.hands[side].slot) != nullptr;
            hands.curls[side].grip = hands.grip_input[side].grip = controller.grip;
            hands.curls[side].index = hands.grip_input[side].index = controller.trigger;
            if (!controller.tracked) {
                controller.motion = {};
                Lose(side == 0, side == 1);
                continue;
            }
            hands.palms[side] = controller.at;
            hands.elsewhere |= controller.elsewhere ? 1u << side : 0u;
            hands.drawn_palms[side] = core::PalmNow{controller.at + controller.short_by, core::Rotate(controller.turn, {0, 1, 0}),
                                                    core::Rotate(controller.turn, {0, 0, 1}), core::Rotate(controller.turn, {side ? -1.f : 1.f, 0, 0})};
            hands.glove_knuckles[side] = controller.glove;
            // The swing is measured in OpenXR's axes (y up, -z forward) and arrives in the model's.
            const auto& p = controller.at;
            controller.motion.Sample(now, core::Pose{{}, {p.x, p.z, -p.y}}, controller.motion.Closed(std::max(controller.grip, controller.trigger)),
                                     static_cast<std::uint64_t>(game.clock), Vec3{0, 1.6f, 0}, core::ThrowMotion::Velocity::AtOpening);
            if (auto swing = controller.motion.Pending(now)) {
                swing->velocity = {swing->velocity.x, -swing->velocity.z, swing->velocity.y};
                swing->spin = {swing->spin.x, -swing->spin.z, swing->spin.y};
                hands.swings[side] = swing;
            }
        }
        ds2::FeelHandCargo(now, hands);
    }

private:
    template <int Side>
    void TryPickup() {
        auto& hand = game.hands[Side];
        game.Call(&PickupTry<Side>, reinterpret_cast<void*>(hand.plugin.at()));
        if (!hand.arriving || --hand.arriving) return;
        auto& taking = Field<std::uint64_t>(hand.pickup(), 0x78);
        if (auto* piece = game.Find(std::exchange(taking, decima::kNoPiece))) game.Place(hand, piece);
    }

    live::Host host_{};
    bool loaded_ = true;
    std::atomic<std::int32_t> inside_ = 0;
};

}  // namespace cargo_game

// The mod asks these of the running game's camera. This test has no other user of src/ds2/steering.cpp, so it answers for it.
namespace ds2 {
bool Steered(std::uint64_t) { return cargo_game::g_game->steered; }
bool SteeredLately(std::uint64_t) { return cargo_game::g_game->steered; }
bool AnotherCamera() { return cargo_game::g_game->other_camera; }
const void* PlayerEntity() { return cargo_game::g_game->camera_player; }
}  // namespace ds2

// Windows counts these milliseconds in steps of a sixty-fourth of a second. The linker takes this one before kernel32's.
inline ULONGLONG WINAPI TicksOfTheTest() {
    return cargo_game::g_game ? static_cast<ULONGLONG>(std::floor(cargo_game::g_game->clock / 15.625) * 15.625) : 0;
}
extern "C" ULONGLONG(WINAPI* __imp_GetTickCount64)();
ULONGLONG(WINAPI* __imp_GetTickCount64)() = &TicksOfTheTest;
