// The game's own like for a structure of another player, as its step looks for one, offers it and gives it (issue 157).
//
// That step looks for the nearest thing that can be liked before the player, asks the pad for a prompt of function 167 and, once the
// prompt is answered, gives the like. It does not look at all while SUBJECT_CAMERA is up, so in the game's first person nothing is
// ever on offer, and the button that the like shares with the shout only shouts. Its prompt goes to the pad straight and has no
// record among the candidates (`pad + 0x48870`), so ReadMechanicsOffers never shows it.
#pragma once

#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// Once per update of the player's own core plugin, on the thread of his actions.
using LikeStep = void(void* plugin, float seconds);
inline constexpr Signature kLikeStep{"Like of a structure", "40 55 56 41 57 48 8D AC 24 60 FE FF FF 48 81 EC A0 02 00 00"};

// As the step's last run left it.
struct LikeOffer {
    std::uint32_t thing = 0;  // the game's number of what is on offer, zero for nothing
    bool refused = false;     // it is there and may not be liked: he gave one already, or a player's limit
    bool open = false;        // the pad shows this very prompt, and an answer gives the like
};
// Whether this plugin is this player's.
bool LikesFor(std::uintptr_t plugin, std::uintptr_t player) noexcept;
LikeOffer ReadLikeOffer(std::uintptr_t plugin) noexcept;

// The pad's word that the prompt was answered, up while this lives. The step takes it only for the same prompt: another thing, another
// text or a refusal in the same run wipes it. No button is pressed, so nothing can shout.
class LikeAnswer {
public:
    explicit LikeAnswer(std::uintptr_t plugin) noexcept;  // zero does nothing
    ~LikeAnswer();
    LikeAnswer(const LikeAnswer&) = delete;
    LikeAnswer& operator=(const LikeAnswer&) = delete;

private:
    volatile char* answered_ = nullptr;
};
// Right after the step: whether it gave a like to this thing in that very run.
bool LikeGiven(std::uintptr_t plugin, std::uint32_t thing) noexcept;

// All that could be liked in the loaded world, for a trial that needs one: how many, and how far the nearest is. On the game's thread.
struct LikeThings {
    int count = 0;
    std::optional<float> nearest = {};  // metres
};
std::optional<LikeThings> ReadLikeThings(const void* step, std::uintptr_t player) noexcept;

}  // namespace decima
