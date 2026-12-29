#include "decima/player_meshes.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <mutex>
#include <new>
#include <span>

#include "decima/arm_pose.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr Address kModel = 0x5720, kOwner = 0x48, kRender = 0xD8, kParent = 0x80;
constexpr std::size_t kMaxComponents = 128, kMaxGloveMeshes = 16;
constexpr Address kFace = 0x38, kHair = 0x40;  // of a body's art data: the models of his face and his hair over the one of his body
constexpr std::size_t kFingersInSight = 5;  // joints of one hand's fingers that a mesh must follow to be that hand, not a cuff
using PartSet = std::bitset<GloveMeshes::kCapacity>;

// One entry of the list that the game draws. The clothes over the player's model are in it too, each piece with an entity of
// its own below the player.
struct RenderPart {
    Address resource, owner, parent;
    std::int32_t children, child_capacity;
    Address child_list;
    std::int32_t geometry;
    std::uint8_t wanted, shown, shadow_wanted, shadow;
};
static_assert(sizeof(RenderPart) == 0x30 && offsetof(RenderPart, geometry) == 0x28 && offsetof(RenderPart, shown) == 0x2D);

bool HasOwner(Address component, Address player, Address table) {
    Address current = 0, owner = 0;
    return component && player && table && ReadMemory(component, current) && current == table &&
           ReadMemory(component + kOwner, owner) && owner == player;
}

bool OwnsModel(Address model, Address player, const PlayerMeshTables& tables) {
    Address actual = 0;
    return HasOwner(model, player, tables.model) && ReadMemory(player + kModel, actual) && actual == model;
}

struct GloveInfo {
    std::array<std::uint32_t, kMaxGloveMeshes> names{};
    std::size_t count = 0;
    std::uint8_t item = 0;
};

std::optional<GloveInfo> CurrentGloves(Address player, const PlayerMeshTables& tables) {
    std::uint32_t count = 0;
    Address components = 0;
    std::array<Address, kMaxComponents> owners{};
    if (!ReadMemory(player + 0xB0, count) || count > owners.size() || !ReadMemory(player + 0xA8, components) ||
        !ReadMemory(components, owners.data(), count * sizeof(Address))) return {};
    const auto list = std::span(owners).first(count);
    const auto match = std::ranges::find_if(list,
        [&](Address component) { return HasOwner(component, player, tables.glove); });
    if (match == list.end()) return {};
    const Address glove = *match;
    Address resource = 0, table = 0, items = 0;
    std::uint8_t published = 0, selected = 0, active = 0, reserved = 0;
    if (!ReadMemory(glove + 0x30, resource) || !ReadMemory(resource, table) || table != tables.glove_resource ||
        !ReadMemory(glove + 0x50, published) || !ReadMemory(glove + 0x80, selected) || published != selected ||
        !ReadMemory(glove + 0xB0, active) || active != 1 || !ReadMemory(glove + 0xB1, reserved) || reserved ||
        !ReadMemory(resource + 0x20, count) || count > 64 || !ReadMemory(resource + 0x28, items) || !items) return {};
    for (std::uint32_t i = 0; i < count; ++i) {
        const Address info = items + i * 0x18;
        std::uint8_t item = 0;
        if (!ReadMemory(info, item)) return {};
        if (item != selected) continue;
        std::uint32_t length = 0;
        Address names = 0;
        GloveInfo result;
        if (!ReadMemory(info + 8, length) || !length || length > result.names.size() ||
            !ReadMemory(info + 0x10, names) || !ReadMemory(names, result.names.data(), length * sizeof(std::uint32_t))) return {};
        result.item = item;
        result.count = length;
        return result;
    }
    return {};
}

// A counted array of the game: the count, the capacity and the elements.
struct List {
    std::uint32_t count = 0, capacity = 0;
    Address data = 0;
};

bool ReadList(Address at, std::size_t most, List& list) noexcept {
    return ReadMemory(at, list) && list.count <= most && list.capacity >= list.count && (list.data || !list.count);
}

struct MeshJoints {
    Address skeleton = 0;
    JointSet joints;
    bool rigid = false;  // some of it hangs from the joint that the part names
};

// Every joint that moves a vertex of this mesh, by the mesh's own list. Of a chain of details the nearest one speaks for all.
bool AddJoints(Address mesh, const PlayerMeshTables& tables, MeshJoints& out, int depth = 0) noexcept {
    Address table = 0;
    if (depth > 2 || !mesh || !ReadMemory(mesh, table) || !table) return false;
    if (table == tables.skinned) {
        Address skeleton = 0, bindings = 0;
        List list;
        std::array<std::uint16_t, kMaxJoints> joints;
        if (!ReadMemory(mesh + 0x60, skeleton) || !ReadMemory(skeleton, table) || table != tables.skeleton ||
            (out.skeleton && out.skeleton != skeleton) || !ReadMemory(mesh + 0x78, bindings) || !ReadMemory(bindings, table) ||
            table != tables.joint_list || !ReadList(bindings + 0x20, joints.size(), list) || !list.count ||
            !ReadMemory(list.data, joints.data(), list.count * sizeof(std::uint16_t))) return false;
        for (const auto joint : std::span(joints).first(list.count)) {
            if (joint >= kMaxJoints) return false;
            out.joints.set(joint);
        }
        out.skeleton = skeleton;
        return true;
    }
    if (table == tables.rigid) return out.rigid = true;
    List list;
    if (table == tables.multi) {
        std::array<Address, 32> meshes{};
        return ReadList(mesh + 0x60, meshes.size(), list) && list.count &&
               ReadMemory(list.data, meshes.data(), list.count * sizeof(Address)) &&
               std::ranges::all_of(std::span(meshes).first(list.count),
                                   [&](Address one) { return AddJoints(one, tables, out, depth + 1); });
    }
    if (table != tables.lod || !ReadList(mesh + 0x68, 16, list) || !list.count) return false;
    // A step of the chain is a mesh and a distance. Its table tells which of the two words the mesh is.
    std::array<Address, 2> step{};
    if (!ReadMemory(list.data, step)) return false;
    return std::ranges::any_of(step, [&](Address one) {
        return one && one % sizeof(Address) == 0 && AddJoints(one, tables, out, depth + 1);
    });
}

// What the assets say about every part. They do not change while the game runs, so one reading lasts for a model.
struct PartHands {
    std::size_t size = 0;
    std::uint64_t parts = 0;
    PartSet read;
    std::array<PartReach, GloveMeshes::kCapacity> reach;
    std::array<PartUnread, GloveMeshes::kCapacity> unread;
    std::array<PartSet, 2> fingers;  // left, right: follows enough of that hand's fingers
    PartSet head;                    // is of the head, and of no more than the neck beside it
};

struct PartReader {
    const PlayerMeshTables& tables;
    std::uint16_t skeleton_reads = 0;
    Address main_skeleton = 0;

    // Clothes, face and body can alternate throughout the list. In S039 the jump
    // took 267 ms to show, then stalled again at 1 and 3 seconds as unread parts were retried.
    // Even a skeleton without wrists needs just one lookup per pass. Nothing survives the pass.
    struct Skeleton {
        Address address;
        std::optional<HandJoints> hands;
        std::optional<HeadJoints> head;
    };
    std::array<std::unique_ptr<Skeleton>, GloveMeshes::kCapacity> seen{};

    const Skeleton* Lookup(Address address) noexcept {
        if (!address) return nullptr;
        for (auto& entry : seen) {
            if (!entry) {
                ++skeleton_reads;
                entry.reset(new (std::nothrow) Skeleton{address, ReadHandJoints(address, tables.skeleton), ReadHeadJoints(address, tables.skeleton)});
                return entry.get();
            }
            if (entry->address == address) return entry.get();
        }
        return nullptr;
    }

    std::optional<PartUnread> Read(Address part, std::size_t index, PartHands& out) noexcept {
        Address table = 0, mesh = 0;
        if (!part || !ReadMemory(part, table) || (table != tables.part && table != tables.prefab_part) || !ReadMemory(part + 0x20, mesh))
            return PartUnread::NoPart;
        if (!mesh) return PartUnread::NoMesh;
        MeshJoints moved;
        if (!AddJoints(mesh, tables, moved)) return PartUnread::Mesh;
        const auto of = moved.skeleton ? moved.skeleton : main_skeleton;
        if (moved.rigid) {
            JointId id{};
            const auto joint = ReadMemory(part + 0x58, id) ? FindJoint(of, tables.skeleton, id) : std::nullopt;
            if (!joint) return PartUnread::Joint;
            moved.joints.set(*joint);
        }
        const auto* skeleton = Lookup(of);
        if (!skeleton) return PartUnread::Skeleton;
        const auto& head = skeleton->head;
        const auto& hands = skeleton->hands;
        out.head[index] = head && (moved.joints & head->all).any() && (moved.joints & ~head->neck).none();
        if (!hands || (moved.joints >> hands->count).any()) return PartUnread::Skeleton;
        const auto within = [&](const std::array<JointSet, 2>& sides) { return (moved.joints & ~(sides[0] | sides[1])).none(); };
        out.reach[index] = within(hands->forearm) ? PartReach::Hand : within(hands->arm) ? PartReach::Arm : PartReach::Body;
        for (std::size_t side = 0; side < 2; ++side)
            out.fingers[side][index] = (moved.joints & hands->fingers[side]).count() >= kFingersInSight;
        return {};
    }
};

// The parts of the face's and the hair's own models are of the head, whatever joints of theirs move them: lashes, brows, teeth. Read anew
// each time, since such a model can come or go while the parts that are drawn stay the same.
void AddFace(Address resource, std::span<const RenderPart> parts, const PlayerMeshTables& tables, PartSet& head) noexcept {
    for (const auto which : {kFace, kHair}) {
        Address setting = 0, model = 0, table = 0;
        if (!ReadMemory(resource + which, setting) || !setting || !ReadMemory(setting + 0x28, model) || !model || !ReadMemory(model, table) ||
            table != tables.art_model) continue;
        for (const auto at : {Address{0x20}, Address{0x38}}) {
            List list;
            std::array<Address, GloveMeshes::kCapacity> all;
            if (!ReadList(model + at, all.size(), list) || !list.count || !ReadMemory(list.data, all.data(), list.count * sizeof(Address))) continue;
            const auto of_it = std::span<const Address>(all).first(list.count);
            for (std::size_t i = 0; i < parts.size(); ++i)
                if (parts[i].resource && std::ranges::find(of_it, parts[i].resource) != of_it.end()) head.set(i);
        }
    }
}

PartHands HandsOf(Address resource, std::span<const RenderPart> parts, std::span<const std::uint32_t> names,
                  const PlayerMeshTables& tables, std::uint16_t* skeleton_reads = nullptr) noexcept {
    // A mesh that is still loading is read again, ever more rarely, as some parts may never be readable.
    constexpr std::uint64_t kAgainMs = 1000;
    constexpr unsigned kRarest = 6;
    static std::mutex lock;
    static PartHands last;
    static std::uint64_t read_at = 0;
    static unsigned again = 0;
    std::uint64_t key = 14695981039346656037ull;
    const auto add = [&](std::uint64_t value) { key = (key ^ value) * 1099511628211ull; };
    add(resource);
    for (const auto& part : parts) add(part.resource);
    for (const auto name : names) add(name);  // after a load another part can stand at the same address
    const std::lock_guard guard(lock);
    const auto now = GetTickCount64();
    const bool same = last.size == parts.size() && last.parts == key;
    if (same && (last.read.count() == parts.size() || now - read_at < kAgainMs << again)) return last;
    again = same ? std::min(again + 1, kRarest) : 0;
    read_at = now;
    last = {parts.size(), key, {}, {}, {}, {}, {}};
    PartReader reader{tables};
    Address table = 0, model = 0;
    const bool art = ReadMemory(resource, table) && table == tables.art_parts && ReadMemory(resource + 0x20, model) && ReadMemory(model, table) &&
                     table == tables.art_model;
    if (art) ReadMemory(model + 0x48, reader.main_skeleton);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto unread = reader.Read(parts[i].resource, i, last);
        if (unread) last.unread[i] = *unread, last.reach[i] = PartReach::Body;
        else last.read.set(i);
    }
    if (skeleton_reads) *skeleton_reads = reader.skeleton_reads;
    return last;
}

// The list that the game draws of the player, with the name of each part.
struct DrawnParts {
    Address resource = 0, parts = 0;
    std::uint32_t count = 0;
    std::array<std::uint32_t, GloveMeshes::kCapacity> names{};
    std::array<RenderPart, GloveMeshes::kCapacity> copy;
};

bool ReadDrawnParts(Address owner, DrawnParts& out) noexcept {
    Address render = 0, names = 0;
    std::uint32_t named = 0;
    return ReadMemory(owner + kRender, render) && render && ReadMemory(render + 0x30, out.resource) && out.resource &&
           ReadMemory(render + 0x50, out.count) && out.count && out.count <= out.names.size() && ReadMemory(out.resource + 0x88, named) &&
           named == out.count && ReadMemory(out.resource + 0x90, names) &&
           ReadMemory(names, out.names.data(), out.count * sizeof(std::uint32_t)) && ReadMemory(render + 0x58, out.parts) && out.parts &&
           ReadMemory(out.parts, out.copy.data(), out.count * sizeof(RenderPart));
}

// Of his own, or a piece of the clothes over him.
enum class PartOwner : std::uint8_t { Other, Player, Cover };
PartOwner OwnerOfPart(const RenderPart& part, Address player) noexcept {
    Address parent = 0;
    if (part.geometry < 0 || !part.owner) return PartOwner::Other;
    if (part.owner == player) return PartOwner::Player;
    return ReadMemory(part.owner + kParent, parent) && parent == player ? PartOwner::Cover : PartOwner::Other;
}

}  // namespace

std::optional<PlayerMeshTables> PlayerMeshTablesAt(const void* site) noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (!base || reinterpret_cast<Address>(site) != base + 0x347BA0) return {};
    return PlayerMeshTables{base + 0x324B8D8, base + 0x3256250, base + 0x3256870, base + 0x313CCB0, base + 0x313D5B0, base + 0x3128830,
                            base + 0x344B488, base + 0x33FC2A8, base + 0x312EC28, base + 0x344B758, base + 0x344B558, base + 0x312EE38,
                            base + 0x33FC2D8};
}

void* GloveMeshes::Part(std::size_t index) const noexcept {
    return reinterpret_cast<void*>(parts + index * sizeof(RenderPart));
}

std::optional<std::size_t> GloveMeshes::Index(const void* part) const noexcept {
    const auto at = reinterpret_cast<Address>(part);
    if (at < parts || (at - parts) % sizeof(RenderPart)) return {};
    const auto index = (at - parts) / sizeof(RenderPart);
    return index < size && owned[index] ? std::optional(index) : std::nullopt;
}

std::optional<GloveMeshes> FindGloveMeshes(const void* model, const void* entity, const PlayerMeshTables& tables, GloveReport* report,
                                           const std::bitset<GloveMeshes::kCapacity>& forced) noexcept {
    GloveReport unused;
    auto& told = report ? *report : unused;
    told = {};
    const auto owner = reinterpret_cast<Address>(entity), control = reinterpret_cast<Address>(model);
    if (!OwnsModel(control, owner, tables)) return {};
    const auto gloves = CurrentGloves(owner, tables);
    if (gloves) told.item = gloves->item;
    told.state = GloveState::NoPartList;
    DrawnParts list;
    if (!ReadDrawnParts(owner, list)) return {};
    const auto count = list.count;
    const auto& mesh_names = list.names;
    const auto drawn = std::span<const RenderPart>(list.copy).first(count);
    GloveMeshes result{control, list.parts, list.resource, count, told.item, {}, {}, {}};
    // The game shows the names of the equipped glove that this body has and passes over the rest.
    const auto keep = gloves ? std::span(gloves->names).first(gloves->count) : std::span<const std::uint32_t>{};
    const auto named_glove = [&](std::size_t i) { return std::ranges::find(keep, mesh_names[i]) != keep.end(); };
    const auto assets = HandsOf(list.resource, drawn, std::span(mesh_names).first(count), tables, &told.skeleton_reads);
    std::array<bool, 2> present{};
    std::array<std::optional<PartReach>, 2> in_sight{};  // the least that shows this hand
    std::array<std::bitset<GloveMeshes::kCapacity>, 2> own{};  // his own hands that the game hides
    bool glove_in_sight = false;
    const auto in_view = [&](std::size_t i) { return drawn[i].shown && !forced[i]; };
    for (std::size_t i = 0; i < count; ++i) {
        const auto& part = drawn[i];
        const auto of = OwnerOfPart(part, owner);
        if (of == PartOwner::Other) continue;
        told.covers += of == PartOwner::Cover;
        result.owned.set(i);
        ++told.parts;
        if (!assets.read[i]) ++told.unread[static_cast<std::size_t>(assets.unread[i])];
        const bool glove = named_glove(i);
        glove_in_sight = glove_in_sight || (glove && in_view(i) && !assets.read[i]);  // its name has to do
        for (std::size_t side = 0; side < 2; ++side) {
            if (!assets.fingers[side][i]) continue;
            present[side] = true;
            if (!in_view(i) && part.owner == owner && assets.reach[i] == PartReach::Hand) own[side].set(i);
            if (in_view(i)) in_sight[side] = std::min(in_sight[side].value_or(PartReach::Body), glove ? PartReach::Hand : assets.reach[i]);
        }
    }
    for (std::size_t side = 0; side < 2 && !glove_in_sight; ++side) {
        if (in_sight[side].value_or(PartReach::Body) != PartReach::Body || own[side].none()) continue;
        in_sight[side] = PartReach::Hand;
        result.bare |= own[side];
    }
    for (std::size_t i = 0; i < count; ++i) told.bare += result.bare[i], told.dark += result.bare[i] && !drawn[i].shown;
    for (std::size_t i = 0; i < count; ++i) {
        if (!result.owned[i]) continue;
        const bool glove = named_glove(i);
        const auto carries = [&](std::size_t side) {
            return assets.fingers[side][i] && !glove_in_sight && in_sight[side] && assets.reach[i] == *in_sight[side];
        };
        const bool kept = glove || (assets.read[i] && assets.reach[i] == PartReach::Hand) || carries(0) || carries(1);
        if (kept) ++(glove ? told.gloves : told.hands);
        else result.body.set(i), ++told.body;
        const int sides = assets.fingers[0][i] + 2 * assets.fingers[1][i];
        if (sides && told.finger_parts < told.fingers.size())
            told.fingers[told.finger_parts++] = {static_cast<std::uint16_t>(i), assets.reach[i], static_cast<std::uint8_t>(sides),
                                                 drawn[i].shown != 0, drawn[i].shadow_wanted != 0, kept};
    }
    // Hiding the body must leave hands to look at.
    if (!glove_in_sight && (!in_sight[0] || !in_sight[1])) {
        told.state = told.gloves || (present[0] && present[1]) ? GloveState::HandsHidden
            : present[0] || present[1] ? GloveState::OneHand : GloveState::NoHandParts;
        return {};
    }
    told.state = GloveState::NoBodyParts;
    if (!result.body.any()) return {};
    told.state = GloveState::SharedGeometry;
    for (std::size_t i = 0; i < count; ++i) {
        if (!result.owned[i] || result.body[i]) continue;
        for (std::size_t j = 0; j < count; ++j) {
            if (result.body[j] && drawn[j].geometry == drawn[i].geometry && drawn[j].owner == drawn[i].owner) return {};
        }
    }
    told.state = GloveState::Shown;
    return result;
}

std::optional<GloveMeshes> FindHeadMeshes(const void* model, const void* entity, const PlayerMeshTables& tables) noexcept {
    const auto owner = reinterpret_cast<Address>(entity), control = reinterpret_cast<Address>(model);
    DrawnParts list;
    if (!OwnsModel(control, owner, tables) || !ReadDrawnParts(owner, list)) return {};
    const auto drawn = std::span<const RenderPart>(list.copy).first(list.count);
    auto assets = HandsOf(list.resource, drawn, std::span(list.names).first(list.count), tables);
    if (Address table = 0; ReadMemory(list.resource, table) && table == tables.art_parts) AddFace(list.resource, drawn, tables, assets.head);
    GloveMeshes result{control, list.parts, list.resource, list.count, 0, {}, {}, {}};
    for (std::size_t i = 0; i < list.count; ++i) {
        if (OwnerOfPart(drawn[i], owner) == PartOwner::Other) continue;
        result.owned.set(i);
        if (assets.head[i]) result.body.set(i);
    }
    // One geometry has one answer. Where the head shares it with something else of him, that stays.
    for (std::size_t i = 0; i < list.count; ++i)
        for (std::size_t j = 0; result.body[i] && j < list.count; ++j)
            if (result.owned[j] && !assets.head[j] && drawn[j].geometry == drawn[i].geometry && drawn[j].owner == drawn[i].owner) result.body.reset(i);
    return result.body.any() ? std::optional(result) : std::nullopt;
}

bool OwnsParts(const void* player, std::uintptr_t parts) noexcept {
    Address render = 0, now = 0;
    return player && parts && ReadMemory(reinterpret_cast<Address>(player) + kRender, render) && render &&
           ReadMemory(render + 0x58, now) && now == parts;
}

bool ModelHidden(const void* model) noexcept {
    std::uint64_t reasons = 0;
    return !ReadMemory(reinterpret_cast<Address>(model) + 0x598, reasons) || reasons;
}

bool RefreshPlayerMeshes(const void* model, const void* player, const PlayerMeshTables& tables) noexcept {
    const auto at = reinterpret_cast<Address>(model);
    if (!OwnsModel(at, reinterpret_cast<Address>(player), tables)) return false;
    // The game's art-parts-created handler marks this byte to rerun the whole model resolver.
    InterlockedExchange8(reinterpret_cast<volatile char*>(at + 0x2CED), 1);
    return true;
}

}  // namespace decima
