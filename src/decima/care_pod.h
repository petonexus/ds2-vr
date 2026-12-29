// The pod itself in the care action: the entity that the player's equipment has for it, how its mover hangs it from a joint of the
// player, and another place for it. The game's animation moves that joint, and nothing of the game writes the matrix in between.
#pragma once

#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "decima/care.h"

namespace decima {

struct PodHang {
    std::uintptr_t entity = 0, mover = 0;
    int joint = -1;     // of the player's model, that carries the hook
    core::Pose hook;    // in that joint
    core::Pose local;   // the pod on the hook
    bool plain = true;  // the mover takes `local` for none
};
// Nothing for a pod that another mover has, or that is on its way to another parent. `why` says it for the log.
std::optional<PodHang> ReadPodHang(std::uintptr_t player, const CareTables& tables, const char** why = nullptr) noexcept;
// Its place on the hook, from the next call of the mover on. For a hang that has just been read, on the game's thread.
void HangPod(const PodHang& hang, const core::Pose& local, bool plain) noexcept;

// The place that the mod gave the pod on its hook, and the game's own, which it gets back. Everything but Leave is for the game's
// thread: a menu, a scene or a load can end the hold on another one, while the game moves the pod or frees it.
class PodLoan {
public:
    // The hang of now. What stands there is the game's, unless it is what the mod wrote last.
    std::optional<PodHang> Read(std::uintptr_t player, const CareTables& tables, const char** why = nullptr) noexcept;
    void Put(const PodHang& hang, const core::Pose& local) noexcept;
    void Return(const PodHang& hang) noexcept;
    // Touches nothing of the game: the next Settle gives the pod back.
    void Leave() noexcept { left_ = own_.has_value(); }
    bool left() const { return left_; }
    // For the player of now. One that is gone, another pod and one that the game has moved since keep what they have.
    void Settle(std::uintptr_t player, const CareTables& tables) noexcept;
    bool out() const { return own_.has_value(); }
    const std::optional<core::Pose>& game() const { return game_; }

private:
    std::uintptr_t player_ = 0, mover_ = 0;
    std::optional<core::Pose> own_, game_;
    bool plain_ = true, left_ = false;
};

}  // namespace decima
