// The player's own body while the game plays a scene. A scene is given the live entity of the player, the one that the mod reads in play, and
// moves it (PlayerSequenceEntityVariable). It can also bring a body of its own that looks the same, and then this one is not bound to it.
// Read in the executable of DS2 1.10.89.0 and not yet seen in the running game.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "decima/arm_pose.h"

namespace decima {

struct SceneBodyTables {
    std::uintptr_t manager_slot, manager;  // the list of the players, and its table
    std::uintptr_t parameters, control;    // tables of two components of the player: his state, and what is drawn of him
    ArmPoseTables arms;
};
// `evaluate` is the place of kSkinnedModelEvaluate.
std::optional<SceneBodyTables> ResolveSceneBodyTables(const void* evaluate) noexcept;

struct SceneBody {
    const void* player = nullptr;
    bool bound = false;   // a scene moves this very body
    bool hidden = false;  // the game draws nothing of it
    // In the world: the joint that carries the head, and the way of the chest: from shoulder to shoulder, out of the breast and up to the head.
    struct Trunk {
        std::array<double, 3> head;
        core::Vec3 right, ahead, up;
    };
    std::optional<Trunk> trunk;
    bool held = false;  // the trunk is the one of the reading before (ds2::SceneSelf)
};

// On the thread that moves the game's bodies, one call at a time.
class SceneBodyReader {
public:
    // Nothing without a player of the player's own type.
    std::optional<SceneBody> Read(const SceneBodyTables& tables) noexcept;

private:
    ArmPoses poses_;
    std::optional<ArmJointMap> map_;
    std::uintptr_t skeleton_ = 0;
    int head_ = -1;
};

}  // namespace decima
