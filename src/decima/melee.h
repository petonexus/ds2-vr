// The game's bare-hand blows: whom one can reach, and the moment of a blow in which its sphere looks for somebody to hit.
//
// The game puts a sphere of 20 cm at the striking hand, but only in the part of its animation that carries the hit. The
// tracked fist is somewhere else then. FistWindow opens that part for one update while the player's own fist travels, and
// puts the sphere on that hand. A detour of kSphereAttack can have it look in more places than one. The game's update still
// does everything itself: who may be hit, the damage, one hit per target and blow.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "decima/signatures.h"

namespace decima {

using ComboUpdate = void(void* state, float seconds);
// Slot 16 of DSPlayerComboState. Nothing calls it but the table.
inline constexpr Signature kComboUpdate{
    "Player combo update", "48 8B C4 55 53 48 8D A8 08 FF FF FF 48 81 EC E8 01 00 00 48 8B 99 90 01 00 00"};

// Slot 16 of the state that takes the combo's place while the player wears a power glove. It goes the same way with the same
// fields, only its row has no end: 0, 1, 2, 3, 2, 3. Nothing calls it but the table.
inline constexpr Signature kGloveUpdate{
    "Player glove combo update", "48 8B C4 55 53 48 8D A8 D8 FE FF FF 48 81 EC 18 02 00 00 48 8B 99 90 01 00 00 C5 78 29"};

// Slot 16 of the state of a blow with the crate in a hand. The same fields again. Its first sphere is 50 cm wide each way, the others
// 20 cm, and its animation says that the crate can hit only some 0.4 s after the button. Nothing calls it but the table.
inline constexpr Signature kCrateUpdate{
    "Player crate blow update", "48 8B C4 55 56 48 8D A8 08 FF FF FF 48 81 EC E8 01 00 00 C5 78 29 98 78 FF FF FF C5 78 29"};

// Slot 3 of the bare-hand plugin, once in every update of the player, whether he fights or not. Nothing calls it but the table.
using FightUpdate = void(void* plugin);
inline constexpr Signature kFightUpdate{"Player fight plugin update", "40 53 48 83 EC 20 C5 FA 10 81 78 01 00 00 C5 F0 57 C9 33 D2 48 8B D9"};

// Whether the next blow is one of the power glove: it is worn and works. `state` is that of the bare hands. It changes nothing.
using GloveBlow = bool(const void* state);
inline constexpr Signature kGloveBlow{"Player glove blow test", "48 89 5C 24 08 56 48 83 EC 30 48 8B B1 98 00 00 00 48 8B D9 B2 37"};

using GloveJointPose = bool(std::uintptr_t player, std::int32_t limb, void* pose);
inline constexpr Signature kGloveJointPose{"Player glove effect joint pose",
                                           "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 81 EC A0 00 00 00 48 8B B9 C8 00 00 00"};
using JointEffect = std::uintptr_t(void* parameters, std::uint8_t effect, std::int32_t joint, const float* direction, const void* pose);
inline constexpr Signature kJointEffect{"Player joint effect",
                                        "40 53 56 57 41 55 41 56 48 81 EC 80 02 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4"};
bool HasGloveEffectCalls(const void* effect, const void* joint_pose) noexcept;
bool IsGloveEffectCall(const void* parameters, std::uintptr_t player, std::uint8_t effect, std::int32_t joint) noexcept;
using JointEffectPose = std::array<std::byte, 64>;
bool ReadRightGloveEffect(std::uintptr_t player, GloveJointPose& read, std::int32_t& joint, JointEffectPose& pose, std::array<float, 4>& direction);

// The beginning of a row of blows, as the states of a blow call it when the game enters them. It writes whose row it is, where he stands,
// that nobody has been hit, and that the blow is `step`. `last` is the last one that his strength allows.
using RowBegin = void(void* row, void* player, std::uint8_t last, std::uint8_t step);
inline constexpr Signature kRowBegin{"Player row of blows begins", "48 81 EC 88 00 00 00 44 88 41 02 44 0F B6 41 05 44 88 49 01 41 80 E0 F7"};

// Hits whatever a sphere touches where it stands, at this moment only. `at` is in the world. `asked` decides about each of
// them, and gets `asker`: for a blow of the bare hands their plugin. `push` is four floats, a direction in the world times
// how hard. Gives how many it hit.
using SphereAttack = std::int32_t(void* attack, const double* at, float radius, float damage, const void* filter, const void* unused,
                                  const void* asked, void* asker, const void* source, const float* push, std::int32_t pushes,
                                  float scale, std::uint32_t layers, void* found, std::int32_t most);
inline constexpr Signature kSphereAttack{
    "Sphere attack",
    "48 8B C4 48 89 58 10 48 89 70 18 48 89 78 20 55 41 54 41 55 41 56 41 57 48 8D A8 C8 F3 FF FF"};

struct MeleeTables {
    std::uintptr_t combo, plugin, controller, pad, enemies;
    std::uintptr_t glove = 0;  // the combo of the power glove, or 0 where it is not as this build has it
    std::uintptr_t crate = 0;  // the blow with a crate, in the same way
    std::uintptr_t filter = 0, once = 0;  // for OncePerLook: the table of a filter, and the function in it. 0 as above
};
// Nothing unless `update` is the function this build has there and the combo's table still names it. `glove` is that of the glove, and
// `crate` that of the blow with a crate.
std::optional<MeleeTables> ResolveMeleeTables(const void* update, const void* glove, const void* crate) noexcept;

// The blow of the power glove makes its look with a filter that lets everybody through only once, for all the looks of that update:
// 0xACDB60 notes him, and the next look finds nobody. The mod asks twice, first who is there and then for the hit. So the filter
// takes no notes for its looks, as the one of the bare hands never does. Any other filter is left alone.
// The filter stands on the stack of 0x10A1ED0, made for each update and gone with it, and only the sphere attack gets it.
std::int32_t LookAfresh(const void* filter, const MeleeTables& tables, std::int32_t (*look)(void*), void* what);
template <typename Look>
std::int32_t LookAfresh(const void* filter, const MeleeTables& tables, const Look& look) {
    return LookAfresh(filter, tables, [](void* what) -> std::int32_t { return (*static_cast<const Look*>(what))(); }, const_cast<Look*>(&look));
}

struct MeleeTargets {
    std::array<std::array<double, 3>, 10> at;  // in the world
    std::array<std::uint64_t, 10> who;         // the game's handle of each
    std::size_t count = 0;
};
// The enemies that the game would accept as the target of a blow or a kick right now. Nothing when the list is not as this
// build has it.
std::optional<MeleeTargets> ReadMeleeTargets(std::uintptr_t player, const MeleeTables& tables) noexcept;

using BlowHits = std::array<std::uint64_t, 10>;  // whom the present blow has hit, all bits set where empty

class FistWindow {
public:
    enum class Refusal { None, State, Step, Joint, Away };  // kept in this order for "fists status"
    // The posed hand must be where the player's fist is, or the sphere would be somewhere else.
    static constexpr float kNearFist = .30f;

    std::uintptr_t plugin() const { return plugin_; }
    // The player's posed hand is where his fist is, and can be read at this moment.
    static bool Posed(std::uintptr_t player, std::size_t side, core::Vec3 fist) noexcept;

    // `fist` is a point of the player's posed glove in the model's space. Changes nothing when refused.
    static std::optional<FistWindow> Open(void* state, std::uintptr_t player, std::size_t side, core::Vec3 fist,
                                          const MeleeTables& tables, Refusal& why) noexcept;
    // Straight after the game's update. Gives back what was changed, unless the game has written there since.
    void Close() noexcept;

private:
    std::uintptr_t events_ = 0, plugin_ = 0;
    float age_ = 0;
    std::int32_t limb_ = 0, ours_ = 0;
    bool opened_ = false, aged_ = false, moved_ = false;
};

// The hits of the player's present blow, and the hand that gives it: 0 left, 1 right, or nothing for a foot.
struct Blow {
    BlowHits hits;
    std::optional<std::size_t> hand;
    std::uint8_t wanted, step;  // the blow of the row that the game has agreed to, and the one its animation is in
    float age;
    bool waits;  // the game would not take the button for the next one yet
    bool ends;   // its animation is over in this very update
    bool crate;  // with the crate in a hand
    bool glove;  // of the power glove, whose row has no kick
    std::uint8_t last;       // of the row, as far as his strength goes
    std::uintptr_t plugin;   // whose blow it is
    std::optional<float> button;  // seconds that Melee has been down, as the game counts them, while it is
};
std::optional<Blow> ReadBlow(const void* state, std::uintptr_t player, const MeleeTables& tables) noexcept;
std::size_t NewHits(const BlowHits& before, const BlowHits& after) noexcept;

bool IsFightUpdate(const void* update, const MeleeTables& tables) noexcept;  // it is in that place of the plugin's table

// The update of a blow, lent to a fist while the game is in none. The game's own begins with a move of the player: its animation takes his
// arms, turns him to his target and carries him there, and while a hit holds him none can begin at all. But the update makes the attack,
// looks for somebody and hits him all by itself, from what the plugin keeps, and the plugin has the states of the bare hands and of the
// power glove at hand all the time. So it runs once from there, for no time at all, and neither his body nor his camera moves.
class LentBlow {
public:
    // On the game's thread, within its update of the player. Nothing while the plugin has a move of its own on, or where it is not as this
    // build has it. With a power glove that works it is a blow of the glove.
    // The player's first own blow tells the plugin whose they are. Before that, after each load, `row` does, and without it
    // there is none, and none without `glove`, which says whether he wears one.
    static std::optional<LentBlow> Begin(void* plugin, std::uintptr_t player, const MeleeTables& tables, GloveBlow* glove, RowBegin* row) noexcept;
    // Once. Gives back what tells the rest of the game that a blow is on.
    void Run();
    // The fist has had its time. The attack and the effect at the hand, which the update has made, go as they do when the game begins its
    // next row. Never while it is in a move of its own, whose they may be. True when nothing of a lent blow is left.
    // `made` is what Made said after the last Run: another attack is not its, and stays.
    static bool End(void* plugin, std::uintptr_t player, const MeleeTables& tables, RowBegin* row, std::uintptr_t made) noexcept;
    static std::uintptr_t Made(const void* plugin) noexcept;  // the attack that the plugin has now, or 0

private:
    void* state_ = nullptr;
    ComboUpdate* update_ = nullptr;
    std::uintptr_t flags_ = 0, move_ = 0;  // the second only with a glove
};

// The game takes a button that is down for a blow while it has been so for less than 0.2 s, and does not ask whether it has already
// given one: as the animation of that blow comes on with the button still down, there can be one more. This makes it older than that.
void SpendPress(const void* state, std::uintptr_t player, const MeleeTables& tables) noexcept;

// The game leaves its row of blows as the animation ends, but only when the blow is older than 0.5 s then, and otherwise after 5 s. One
// that has begun afresh is younger. This says how old it is.
inline constexpr float kBlowOver = 5.1f;  // the game leaves in its next update
void SetBlowAge(const void* state, std::uintptr_t player, const MeleeTables& tables, float seconds) noexcept;

// The row goes on to its blow `step`, as the game's own slot 14 has it do for a button: that blow is agreed to, and the number is set by
// which the animations are chosen. The rest is the game's: the animation comes on, turns him to his target and carries him there, and its
// own limb hits. In the row of the bare hands, 0 and 1 are the two hands and the later ones are kicks (0x10A4FE0), in that of the power
// glove all are hands. Only while the blow agreed to is on, or to take back one that has not come.
inline constexpr std::uint8_t kKickStep = 2;
void RowTo(const void* state, std::uintptr_t player, const MeleeTables& tables, std::uint8_t step) noexcept;

// The blow that is on, once more, for a fist that comes before the game would go on in its row. The game itself begins a blow afresh
// as it finds that the animation of the one it agreed to has come on: another age, another attack, and nobody hit yet. So its update
// is made to look for that again, and does all of it.
class BlowAgain {
public:
    // Right before the game's update. Nothing is changed unless the animation of the agreed blow is on, and the next has to wait or
    // `always` is set.
    static std::optional<BlowAgain> Begin(const void* state, std::uintptr_t player, const MeleeTables& tables, bool always = false) noexcept;
    // Straight after it. True when the blow has begun afresh. If its animation is over, the blow goes on as it was.
    bool End() noexcept;

private:
    std::uintptr_t plugin_ = 0;
    std::uint8_t step_ = 0;
};

}  // namespace decima
