#include "decima/melee.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "decima/memory.h"
#include "decima/ride_offer.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr std::uint64_t kNobody = ~0ull;

// The player.
constexpr std::size_t kModel = 0xC8, kLimbJoints = 0x774, kController = 0x5658, kPosing = 0x5660, kParameters = 0x56C8, kPad = 0x56E0;
// The combo's state.
constexpr std::size_t kStatePlayer = 0x98, kStateController = 0xA0, kStatePlugin = 0x190;
constexpr std::size_t kBlowChosen = 0x3760, kBlowShown = 0x3770;  // of the player: the blow that the animations are to show, and that it is new
constexpr std::uint8_t kChosen = 4;
constexpr std::size_t kCrateRight = 0x1B6;  // of the crate's state: which hand has it
// The bare-hand plugin.
constexpr std::size_t kPluginController = 0x28, kPluginPad = 0x60, kWantedStep = 0x1D0, kStep = 0x1D3, kLastStep = 0x1D2, kAttack = 0x1E0,
                      kAge = 0x208, kLimb = 0x278, kHits = 0x488, kPressed = 0x297C;
constexpr std::size_t kOn = 0x8, kBareState = 0x690, kGloveState = 0x1680;  // whether it has a move on, and its states of the bare hands and the glove
// The move that is on. What the glove does where it hits, 0xFDE8E0 does only while this is the glove's own.
constexpr std::size_t kMove = 0x118;
constexpr std::uint8_t kGloveMove = 10;
constexpr std::size_t kRow = 0x1D0, kRowPlayer = 0x480;  // the row of blows, and whose it is: written as one begins, and read for each blow without a look
constexpr std::size_t kStateOwner = 0x90, kOwnerFlags = 0x2A8, kFlags = 0x5D0;
constexpr std::uint32_t kBlowOn = 3u << 24;  // of those: a blow is on, and it can hit
constexpr float kFreshPress = .2f;  // 0xFE4070: how long the button may have been down for a blow, by the time kept there
constexpr float kLeastAge = .05f;  // the game sweeps only after this much of a blow
// The controller's bits of what the animation says now. This one is held while a blow can hit.
constexpr std::size_t kEvents = 0x7360, kMoreEvents = 0x7370, kButtonsDown = 0x288;
constexpr std::uint32_t kEnds = 1u << 27;  // of the second: set for one update, as slot 13 of both combos asks it
constexpr std::uint32_t kMelee = 1u << 29;
constexpr LONG64 kStriking = 1ll << 8;
constexpr std::uint64_t kNextWaits = 1ull << 6, kNextMay = 1ull << 11;  // as slot 14 of the combo's state asks them
constexpr std::uint8_t kNoStep = 0xFF;
constexpr std::array<std::int32_t, 2> kHands{0x27, 0x2B};  // left, right, in the player's table of joints
// A filter of the game's queries: a function that is asked about each body, and what it is given, here the filter itself.
constexpr std::size_t kFilterGiven = 0x58, kFilterAsks = 0x60;
// The enemies near the player, inside the pad operator.
constexpr std::size_t kEnemies = 0x300, kPlaces = 0x388, kCount = 0x608, kHandles = 0x618, kKinds = 0x690, kHeights = 0x6B8;
constexpr std::uint32_t kStrike = 0x400, kKick = 0x1000, kExcluded = 0x800, kOwnHeight = 0x80;
// The model's pose: two buffers, the one in use, and the joints' matrices as three rows of four.
constexpr std::size_t kActive = 0x230, kMatrices = 0x110, kPoseStride = 0xB0, kMatrixStride = 0x30;

bool Has(Address at, Address table) noexcept {
    Address found = 0;
    return at && ReadMemory(at, found) && found == table;
}

struct Fight {
    Address controller, plugin;
    bool crate, glove;
};

std::optional<Fight> Find(const void* state, Address player, const MeleeTables& tables) noexcept {
    const auto at = reinterpret_cast<Address>(state);
    Address owner = 0, controller = 0, plugin = 0, back = 0;
    const bool crate = tables.crate && Has(at, tables.crate);
    if (!player || !(crate || Has(at, tables.combo) || (tables.glove && Has(at, tables.glove))) || !ReadMemory(at + kStatePlayer, owner) || owner != player ||
        !ReadMemory(at + kStateController, controller) || !Has(controller, tables.controller) ||
        !ReadMemory(player + kController, back) || back != controller || !ReadMemory(at + kStatePlugin, plugin) ||
        !Has(plugin, tables.plugin) || !ReadMemory(plugin + kPluginController, back) || back != controller) return {};
    return Fight{controller, plugin, crate, tables.glove && Has(at, tables.glove)};
}

std::optional<core::Vec3> Joint(Address player, std::int32_t limb, bool previous = false) noexcept {
    Address model = 0, posing = 0;
    std::uint32_t active = 0;
    std::int32_t joint = -1;
    std::array<Address, 2> matrices{};
    std::array<float, 12> m{};
    // While the pose is being made the game takes the joint from another place.
    if (!ReadMemory(player + kPosing, posing) || posing || !ReadMemory(player + kModel, model) || !model ||
        !ReadMemory(model + kActive, active) || active > 1 || !ReadMemory(player + kLimbJoints + limb * 4, joint) || joint < 0 ||
        !ReadMemory(model + kMatrices + kPoseStride * (active ^ static_cast<unsigned>(previous)), matrices) || !matrices[0] || matrices[1] < matrices[0] ||
        (matrices[1] - matrices[0]) / kMatrixStride <= static_cast<Address>(joint) ||
        !ReadMemory(matrices[0] + joint * kMatrixStride, m)) return {};
    const core::Vec3 at{m[3], m[7], m[11]};
    return std::isfinite(core::Length(at)) ? std::optional(at) : std::nullopt;
}

template <class T>
T& In(Address at) noexcept {
    return *reinterpret_cast<T*>(at);
}

}  // namespace

bool HasGloveEffectCalls(const void* effect, const void* joint_pose) noexcept {
    const auto module = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    constexpr std::array<std::uint8_t, 5> pose_call{0xE8, 0x35, 0xD6, 0xD1, 0xFF}, effect_call{0xE8, 0x7E, 0x8D, 0xDA, 0xFF};
    std::array<std::uint8_t, 5> call{};
    return module && reinterpret_cast<Address>(effect) == module + 0xE4B060 && reinterpret_cast<Address>(joint_pose) == module + 0xDBF8B0 &&
           ReadMemory(module + 0x10A2276, call) && call == pose_call && ReadMemory(module + 0x10A22DD, call) && call == effect_call;
}

bool IsGloveEffectCall(const void* parameters, Address player, std::uint8_t effect, std::int32_t joint) noexcept {
    Address own = 0;
    std::int32_t left = -1;
    if (!player || effect != 0x13 || joint < 0 || !ReadMemory(player + kParameters, own) || own != reinterpret_cast<Address>(parameters) ||
        !ReadMemory(player + kLimbJoints + kHands[0] * 4, left) || left != joint) return false;
    const auto module = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (!module) return false;
    void* stack[24]{};
    const auto depth = CaptureStackBackTrace(0, static_cast<DWORD>(std::size(stack)), stack, nullptr);
    for (unsigned i = 0; i < depth; ++i) {
        const auto at = reinterpret_cast<Address>(stack[i]);
        if (at >= module + 0x1000 && at < module + 0x2C15E33) return at == module + 0x10A22E2;
    }
    return false;
}

bool ReadRightGloveEffect(Address player, GloveJointPose& read, std::int32_t& joint, JointEffectPose& pose, std::array<float, 4>& direction) {
    const auto limb = kHands[1];
    if (!Joint(player, limb, true) || !ReadMemory(player + kLimbJoints + limb * 4, joint) || joint < 0 || !read(player, limb, pose.data())) return false;
    // The native effect uses the right joint's third axis, with Z copied into W. The left glove uses its mirrored axis.
    std::memcpy(direction.data(), pose.data() + 0x24, 3 * sizeof(float));
    direction[3] = direction[2];
    return std::ranges::all_of(direction, [](float part) { return std::isfinite(part); });
}

std::optional<MeleeTables> ResolveMeleeTables(const void* update, const void* glove, const void* crate) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto ride = ResolveRideTables();  // the same two types, already proven by their own methods
    MeleeTables tables{base + 0x3263228, base + 0x323E4D0, ride ? ride->controller : 0, ride ? ride->pad : 0, base + 0x324B6F8};
    Address slot = 0, adds = 0;
    if (!base || !ride || !tables.controller || !tables.pad || reinterpret_cast<Address>(update) != base + 0x10A4390 ||
        !ReadMemory(tables.combo + 16 * sizeof(Address), slot) || slot != base + 0x10A4390 ||
        !ReadMemory(tables.enemies + 3 * sizeof(Address), adds) || adds != base + 0xEE5CE0) return {};
    const auto named = [&](const void* found, Address table, Address moves) {
        return reinterpret_cast<Address>(found) == base + moves && ReadMemory(base + table + 16 * sizeof(Address), slot) && slot == base + moves ? base + table : 0;
    };
    tables.glove = named(glove, 0x32635C8, 0x10A1ED0);
    tables.crate = named(crate, 0x3263B38, 0x109DDB0);
    // Its slot 3 is the one that asks the function, and goes on without one.
    if (ReadMemory(base + 0x31DE638 + 3 * sizeof(Address), slot) && slot == base + 0xACDD10) tables.filter = base + 0x31DE638, tables.once = base + 0xACDB60;
    return tables;
}

std::int32_t LookAfresh(const void* filter, const MeleeTables& tables, std::int32_t (*look)(void*), void* what) {
    const auto at = reinterpret_cast<Address>(filter), once = tables.once;
    if (!tables.filter || !once || !Has(at, tables.filter) || !Has(at + kFilterGiven, at) || !Has(at + kFilterAsks, once)) return look(what);
    std::int32_t found = 0;
    In<Address>(at + kFilterAsks) = 0;
    // The host's fault fence can skip C++ destructors, and then lets the game make its own look with this same filter.
    __try {
        found = look(what);
    } __finally {
        if (!In<Address>(at + kFilterAsks)) In<Address>(at + kFilterAsks) = once;
    }
    return found;
}

std::optional<MeleeTargets> ReadMeleeTargets(std::uintptr_t player, const MeleeTables& tables) noexcept {
    Address pad = 0;
    std::uint32_t count = 0;
    if (!player || !ReadMemory(player + kPad, pad) || !Has(pad, tables.pad) || !Has(pad + kEnemies, tables.enemies) ||
        !ReadMemory(pad + kCount, count)) return {};
    MeleeTargets targets;
    if (count > targets.at.size()) return {};
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint64_t handle = kNobody;
        std::uint32_t flags = 0;
        float height = 0;
        std::array<double, 3> place{};
        if (!ReadMemory(pad + kHandles + i * 8, handle) || !ReadMemory(pad + kKinds + i * 4, flags) ||
            !ReadMemory(pad + kPlaces + i * 0x40, place) || !ReadMemory(pad + kHeights + i * 4, height)) return {};
        if (handle == kNobody || !(flags & (kStrike | kKick)) || (flags & kExcluded)) continue;
        if (flags & kOwnHeight) place[2] = height;
        if (std::ranges::all_of(place, [](double v) { return std::isfinite(v); })) {
            targets.who[targets.count] = handle;
            targets.at[targets.count++] = place;
        }
    }
    return targets;
}

bool FistWindow::Posed(std::uintptr_t player, std::size_t side, core::Vec3 fist) noexcept {
    const auto joint = side < kHands.size() ? Joint(player, kHands[side]) : std::nullopt;
    return joint && core::Length(*joint - fist) <= kNearFist;
}

std::optional<FistWindow> FistWindow::Open(void* state, std::uintptr_t player, std::size_t side, core::Vec3 fist,
                                           const MeleeTables& tables, Refusal& why) noexcept {
    const auto refuse = [&](Refusal reason) {
        why = reason;
        return std::nullopt;
    };
    const auto fight = Find(state, player, tables);
    std::uint8_t right = 0;
    if (!fight || side > 1 || (fight->crate && (!ReadMemory(reinterpret_cast<Address>(state) + kCrateRight, right) || (right != 0) != (side == 1))))
        return refuse(Refusal::State);
    std::uint8_t step = 0, wanted = 0;
    std::uint64_t events = 0;
    Address attack = 0;
    FistWindow window;
    // Before the animation of this blow is on, the list of who was hit is still that of the last one.
    if (!ReadMemory(fight->plugin + kStep, step) || !ReadMemory(fight->plugin + kWantedStep, wanted) || step != wanted || step > 4 ||
        !ReadMemory(fight->plugin + kAge, window.age_) || !(window.age_ >= 0 && window.age_ < 30) ||
        !ReadMemory(fight->controller + kEvents, events) || !ReadMemory(fight->plugin + kAttack, attack) ||
        !ReadMemory(fight->plugin + kLimb, window.limb_)) return refuse(Refusal::Step);
    const auto joint = Joint(player, kHands[side]);
    if (!joint) return refuse(Refusal::Joint);
    if (!(core::Length(*joint - fist) <= kNearFist)) return refuse(Refusal::Away);
    window.events_ = fight->controller + kEvents;
    window.plugin_ = fight->plugin;
    if (!(events & kStriking)) {
        InterlockedOr64(&In<LONG64>(window.events_), kStriking);
        window.opened_ = true;
    }
    if (window.age_ <= kLeastAge) {
        In<float>(window.plugin_ + kAge) = std::nextafter(kLeastAge, 1.f);
        window.aged_ = true;
    }
    // The game names the limb itself as it makes the attack, in the first sweep of a blow.
    if (attack && window.limb_ != kHands[side]) {
        In<std::int32_t>(window.plugin_ + kLimb) = window.ours_ = kHands[side];
        window.moved_ = true;
    }
    why = Refusal::None;
    return window;
}

void FistWindow::Close() noexcept {
    if (opened_) InterlockedAnd64(&In<LONG64>(events_), ~kStriking);
    if (aged_ && In<float>(plugin_ + kAge) == std::nextafter(kLeastAge, 1.f)) In<float>(plugin_ + kAge) = age_;
    if (moved_ && In<std::int32_t>(plugin_ + kLimb) == ours_) In<std::int32_t>(plugin_ + kLimb) = limb_;
    opened_ = aged_ = moved_ = false;
}

std::optional<Blow> ReadBlow(const void* state, std::uintptr_t player, const MeleeTables& tables) noexcept {
    const auto fight = Find(state, player, tables);
    Blow blow{};
    std::int32_t limb = 0;
    std::uint64_t events = 0;
    if (!fight || !ReadMemory(fight->controller + kEvents, events) || !ReadMemory(fight->plugin + kHits, blow.hits) || !ReadMemory(fight->plugin + kLimb, limb) ||
        !ReadMemory(fight->plugin + kWantedStep, blow.wanted) || !ReadMemory(fight->plugin + kStep, blow.step) ||
        !ReadMemory(fight->plugin + kAge, blow.age) || !ReadMemory(fight->plugin + kLastStep, blow.last)) return {};
    if (limb == kHands[0]) blow.hand = 0;
    if (limb == kHands[1]) blow.hand = 1;
    blow.crate = fight->crate, blow.glove = fight->glove, blow.plugin = fight->plugin;
    std::uint32_t buttons = 0;
    float pressed = 0;
    if (ReadMemory(fight->controller + kButtonsDown, buttons) && (buttons & kMelee) && ReadMemory(fight->plugin + kPressed, pressed)) blow.button = pressed;
    blow.waits = (events & kNextWaits) && !(events & kNextMay);
    std::uint32_t more = 0;
    blow.ends = ReadMemory(fight->controller + kMoreEvents, more) && (more & kEnds);
    return blow;
}

void SetBlowAge(const void* state, std::uintptr_t player, const MeleeTables& tables, float seconds) noexcept {
    if (const auto fight = Find(state, player, tables); fight && seconds >= 0) In<float>(fight->plugin + kAge) = seconds;
}

void RowTo(const void* state, std::uintptr_t player, const MeleeTables& tables, std::uint8_t step) noexcept {
    const auto fight = Find(state, player, tables);
    if (!fight || fight->crate || step > 4) return;
    In<std::uint8_t>(fight->plugin + kWantedStep) = step;
    auto& shown = In<float>(player + kBlowShown);
    if (shown == static_cast<float>(step)) return;
    In<std::uint8_t>(player + kBlowChosen) |= kChosen;
    shown = static_cast<float>(step);
}

std::optional<BlowAgain> BlowAgain::Begin(const void* state, std::uintptr_t player, const MeleeTables& tables, bool always) noexcept {
    const auto fight = Find(state, player, tables);
    const auto blow = ReadBlow(state, player, tables);
    if (!fight || !blow || !(blow->waits || always) || blow->step != blow->wanted || blow->step > 4) return {};
    BlowAgain again;
    again.plugin_ = fight->plugin, again.step_ = blow->step;
    In<std::uint8_t>(again.plugin_ + kStep) = kNoStep;
    return again;
}

bool BlowAgain::End() noexcept {
    auto& step = In<std::uint8_t>(plugin_ + kStep);
    const bool agreed = In<std::uint8_t>(plugin_ + kWantedStep) == step_;
    if (step == step_) return agreed;
    if (agreed || step == kNoStep) step = step_;  // else the update went on to another blow by itself, and what it wrote stands
    return false;
}

bool IsFightUpdate(const void* update, const MeleeTables& tables) noexcept {
    return update && Has(tables.plugin + 3 * sizeof(Address), reinterpret_cast<Address>(update));
}

std::optional<LentBlow> LentBlow::Begin(void* plugin, std::uintptr_t player, const MeleeTables& tables, GloveBlow* glove, RowBegin* row) noexcept {
    const auto at = reinterpret_cast<Address>(plugin);
    std::uint8_t on = 1;
    Address whose = 0;
    if (!at || !Has(at, tables.plugin) || !ReadMemory(at + kOn, on) || on || !ReadMemory(at + kRowPlayer, whose) || (whose != player && !row)) return {};
    auto state = at + kBareState;
    auto* const bare = reinterpret_cast<void*>(state);
    if (!Find(bare, player, tables) || !glove) return {};
    LentBlow lent;
    if (glove(bare)) {
        state = at + kGloveState, lent.move_ = at + kMove;
        if (!tables.glove || !Has(state, tables.glove) || !Find(reinterpret_cast<void*>(state), player, tables)) return {};
    }
    Address table = 0, update = 0, owner = 0, holder = 0;
    std::uint32_t flags = 0;
    if (!ReadMemory(state, table) || !ReadMemory(table + 16 * sizeof(Address), update) || !update || !ReadMemory(state + kStateOwner, owner) || !owner ||
        !ReadMemory(owner + kOwnerFlags, holder) || !holder || !ReadMemory(holder + kFlags, flags)) return {};
    lent.state_ = reinterpret_cast<void*>(state), lent.update_ = reinterpret_cast<ComboUpdate*>(update), lent.flags_ = holder + kFlags;
    if (whose != player) {
        row(reinterpret_cast<void*>(at + kRow), reinterpret_cast<void*>(player), 0, 0);
        if (!ReadMemory(at + kRowPlayer, whose) || whose != player) return {};
    }
    // The first of the row, which needs no animation. As the game begins a row it writes both itself.
    In<std::uint8_t>(at + kWantedStep) = In<std::uint8_t>(at + kStep) = 0;
    return lent;
}

void LentBlow::Run() {
    const auto before = In<std::uint32_t>(flags_) & kBlowOn;
    const auto move = move_ ? std::exchange(In<std::uint8_t>(move_), kGloveMove) : kGloveMove;
    update_(state_, 0);
    if (move_ && In<std::uint8_t>(move_) == kGloveMove) In<std::uint8_t>(move_) = move;
    In<std::uint32_t>(flags_) = (In<std::uint32_t>(flags_) & ~kBlowOn) | before;
}

std::uintptr_t LentBlow::Made(const void* plugin) noexcept {
    Address attack = 0;
    return plugin && ReadMemory(reinterpret_cast<Address>(plugin) + kAttack, attack) ? attack : 0;
}

bool LentBlow::End(void* plugin, std::uintptr_t player, const MeleeTables& tables, RowBegin* row, std::uintptr_t made) noexcept {
    const auto at = reinterpret_cast<Address>(plugin);
    std::uint8_t on = 1;
    Address whose = 0;
    if (!row || !at || !Has(at, tables.plugin) || !Find(reinterpret_cast<void*>(at + kBareState), player, tables) || !ReadMemory(at + kOn, on) || on) return false;
    // Another player's row is as good as none, and so is one without an attack or with a later one.
    if (ReadMemory(at + kRowPlayer, whose) && whose == player && made && Made(plugin) == made)
        row(reinterpret_cast<void*>(at + kRow), reinterpret_cast<void*>(player), 0, 0);
    return true;
}

void SpendPress(const void* state, std::uintptr_t player, const MeleeTables& tables) noexcept {
    const auto fight = Find(state, player, tables);
    std::uint32_t buttons = 0;
    float pressed = 0;
    // Down for no time at all is down too: the game may count it only after it has agreed to the blow.
    if (fight && ReadMemory(fight->controller + kButtonsDown, buttons) && (buttons & kMelee) && ReadMemory(fight->plugin + kPressed, pressed) &&
        pressed >= 0 && pressed < kFreshPress) In<float>(fight->plugin + kPressed) = kFreshPress;
}

std::size_t NewHits(const BlowHits& before, const BlowHits& after) noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(after, [&](std::uint64_t handle) {
        return handle != kNobody && std::ranges::find(before, handle) == before.end();
    }));
}

}  // namespace decima
