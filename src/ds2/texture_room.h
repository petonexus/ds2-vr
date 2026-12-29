// The room of the game's textures on the card. At Very High the game fills up to 6000 MB with textures, most of them of places that are no
// longer near. It can keep fewer; the quality stays the player's own. It does so by itself on a card that is short of room (TextureReserve),
// so that Windows has nothing to push off it, or when `game set textures.cap 3500` asks for it.
#pragma once

#include <cstdint>
#include <string>

#include "core/live.h"
#include "ds2/picture_form.h"

namespace ds2 {

// Whether the game has to give textures back. For one thread, about once a frame.
class TextureReserve {
public:
    static constexpr std::int64_t kKeeps = 3500, kTakes = 6000 - kKeeps;  // MB, and the most that the game takes again after an end
    // MB. A load ends the pair, and then takes some 400 MB more for a while: it begins sooner there, and nobody sees the textures go.
    static constexpr std::int64_t kInLoad = kRoomToKeep + kRoomAhead;
    // It ends only with so much free that what the game may take again leaves more than any beginning asks for: so an end is never the cause of
    // the next beginning.
    static constexpr std::int64_t kEnough = kRoomToBegin + kOfMiddles + kOfOneEye + kTakes;
    // ms: how long there is so much, or no pair, before it ends. A terminal or a menu ends his pair for less than a minute, and the
    // textures would only come in to go out again.
    static constexpr std::uint64_t kLasts = 10000, kFlat = 60000;
    struct Now {
        std::int64_t free = 0, needs = 0;  // MB: what Windows still grants, and what the form of the picture needs of it (RoomToHave). `needs` 0: nobody can read the card
        bool pair = false;
        bool crowded = false;  // other programs keep the card busy (ds2/card_crowd.h)
    };
    bool Holds(const Now& now, std::uint64_t ms);

private:
    bool holds_ = false, rests_ = false;   // the second: it ended for want of a pair, and waits for the next one
    std::uint64_t enough_ = 0, flat_ = 0;  // ms: since when there is so much, and since when there is no pair. 0: not so
};

void StartTextureRoom(const live::Host& host);
void HoldTextureRoom();  // once a frame: the game sets its own number again whenever its options are applied
void StopTextureRoom();  // the game's own number again
void CrowdTextures(bool crowded);  // from any thread

// For `vr status`: the most that the game may keep now and what it keeps, in MB, and whether the reserve is the reason. No numbers: not known.
std::string TextureRoomJson();

}  // namespace ds2
