#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

using SetMeshShadowOnly = void(void* part, bool shadow_only);
inline constexpr Signature kSetMeshShadowOnly{
    "Model part shadow-only", "4C 63 41 28 88 51 2F 45 85 C0 78 4F 48 8B 41 08 4D 8B C8 4B 8D 0C 80 48 C1 E1 06 4C"};

// Shows or hides one part and what hangs from it. The game's resolver of the player's model gives every group of parts its
// answer through it, under the model's own lock.
using SetMeshShown = void(void* part, bool shown);
inline constexpr Signature kSetMeshShown{
    "Model part shown", "48 89 74 24 10 57 48 83 EC 20 88 51 2C 0F B6 FA 48 8B F1 84 D2 74 18 48 8B 49 10 48 85 C9 74 0F"};

struct PlayerMeshTables {
    std::uintptr_t model, glove, glove_resource;
    // Of the assets that say which joints move each part.
    std::uintptr_t art_parts, art_model, part, skinned, lod, multi, joint_list, skeleton, prefab_part, rigid;
};
std::optional<PlayerMeshTables> PlayerMeshTablesAt(const void* site) noexcept;

struct GloveMeshes {
    static constexpr std::size_t kCapacity = 256, kPartBytes = 0x30;
    std::uintptr_t model, parts, resource;
    std::size_t size;
    std::uint8_t item;  // the equipped glove, or 0
    std::bitset<kCapacity> owned, body;
    std::bitset<kCapacity> bare;  // his own hands, which the game hides under a suit: to be shown in place of it

    bool operator==(const GloveMeshes&) const = default;
    void* Part(std::size_t index) const noexcept;
    std::optional<std::size_t> Index(const void* part) const noexcept;
};

// What was found, and what kept the body in sight.
enum class GloveState : std::uint8_t { Shown, OtherModel, NoPartList, NoHandParts, OneHand, HandsHidden, NoBodyParts, SharedGeometry };
// How much of the player a part follows: only what lies below an elbow, only the arms, or more than that.
enum class PartReach : std::uint8_t { Hand, Arm, Body };
enum class PartUnread : std::uint8_t { NoPart, NoMesh, Mesh, Skeleton, Joint, Count };
struct GloveReport {
    GloveState state = GloveState::OtherModel;
    std::uint8_t item = 0;  // the equipped glove, or 0
    std::uint16_t parts = 0, body = 0;  // the player's own parts, and those of them to hide
    std::uint16_t skeleton_reads = 0;  // fresh skeleton lookups in this pass, including those without wrists
    std::uint16_t covers = 0;  // of those parts, the ones of the clothes over his model
    std::uint16_t gloves = 0, hands = 0;  // kept by the glove's names, and by the joints that move them
    std::uint16_t bare = 0, dark = 0;     // of the hands, his own under a suit, and how many of these are not shown yet
    std::array<std::uint16_t, static_cast<std::size_t>(PartUnread::Count)> unread{};  // these count as the body
    struct Fingers {
        std::uint16_t part = 0;
        PartReach reach = PartReach::Body;
        std::uint8_t sides = 0;  // 1 left, 2 right
        bool shown = false, shadow = false, kept = false;  // drawn by the game, but only its shadow, and left so by the fit
    };
    std::array<Fingers, 8> fingers{};  // the first parts that carry fingers
    std::uint8_t finger_parts = 0;
};

// Which of the player's meshes are hands: those the equipped glove names, as the game itself picks them, those that no joint
// above the elbows moves, and for a hand that has none of these in sight the part with its fingers that brings the least else:
// a glove with its sleeve before a whole suit. For a hand that only the suit as a whole shows, his own under it.
// Nothing when there is none of these either, so the body then stays as it is. `forced`: parts in sight only by the view's doing.
std::optional<GloveMeshes> FindGloveMeshes(const void* model, const void* player, const PlayerMeshTables& tables, GloveReport* report = nullptr,
                                           const std::bitset<GloveMeshes::kCapacity>& forced = {}) noexcept;
// Which of the player's meshes are his head, to be left out for eyes that are in it: those that nothing but the head and the neck moves, and
// something of the head does, and all of the models that the game has for his face and his hair. Hair, face, beard and what he wears there.
// They are the `body` of the answer. Nothing when there is none. Hair of single strands is no mesh of this list (strand_hair.h).
std::optional<GloveMeshes> FindHeadMeshes(const void* model, const void* player, const PlayerMeshTables& tables) noexcept;
// Whether these are still the player's parts.
bool OwnsParts(const void* player, std::uintptr_t parts) noexcept;
// Whether something hides the whole player.
bool ModelHidden(const void* model) noexcept;
bool RefreshPlayerMeshes(const void* model, const void* player, const PlayerMeshTables& tables) noexcept;

}  // namespace decima
