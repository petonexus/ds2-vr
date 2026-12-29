#pragma once

#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// Both native sites must point at one byte. Neither the menu nor the byte is changed.
inline constexpr Signature kExitConfirmed{"System menu accepted exit", "48 8B 0D ?? ?? ?? ?? BA 67 A2 B0 6D C6 05 ?? ?? ?? ?? 01 48 8B 09 E8 ?? ?? ?? ?? E9"};
inline constexpr Signature kExitTest{"Game loop exit test", "80 3D ?? ?? ?? ?? 00 48 89 15 ?? ?? ?? ?? 0F 84 85 FE FF FF 48 8B 5C 24 60"};

class ExitNotice {
public:
    ExitNotice(const void* confirmed, const void* loop);
    bool Posted() const;

private:
    std::uintptr_t byte_ = 0;
};

// What owns the foreground determines whether a native screen already includes the scene's lettering.
enum class SceneFront { Unknown, Covered, Live, Film, Room };

// The states of the game that take the picture away from the player: bits of the two words that the game's own scripts read.
struct GameStates {
    std::uint64_t low = 0, high = 0;
    // Not a cutscene, a movie, a loading screen, the end of a try, a travel, a thing in use that has a camera of its own,
    // nor the photo mode. Nor the player's room (3), in the ship, but for its places, where the game waits for a choice
    // (decima/private_room.h), and only once it is let through (LetRoom): between two of them the body walks by itself, in
    // pictures of the game.
    // Nor a player who is dead (41) or has fainted (42), nor what follows until he stands again (10, 15). That ends behind a
    // black screen, and only once the notices at the side have run out. The first person holds them still, so with it he
    // never came back.
    bool Playing(bool at_place = false) const {
        if (InRoom() && !at_place) return false;
        for (const int state : {6, 10, 12, 13, 14, 15, 19, 20, 24, 40, 41, 42, 51, 74, 77}) {
            if ((state < 64 ? low >> state : high >> (state - 64)) & 1) return false;
        }
        return true;
    }
    bool InRoom() const { return low >> 3 & 1; }
    // A scene of the game has the picture. The game draws it as it goes (6, 7), or acts it out where the player stands (20, 21, 22).
    static constexpr std::uint64_t kActs = 1ull << 6 | 1ull << 7 | 1ull << 20 | 1ull << 21 | 1ull << 22;
    bool Acts() const { return (low & kActs) != 0; }
    bool Cutscene() const { return low >> 6 & 1; }
    bool Paused() const { return low >> 30 & 1; }  // the game's pause, over a scene too (his session of 26 December 2026, three times)
    // And it alone takes the picture from the player: no film from a file (19), no loading, nor any other of those above.
    bool OnlyActs() const { return !Playing() && GameStates{low & ~kActs, high}.Playing(); }
    bool Film() const { return low >> 19 & 1; }
    SceneFront Front(std::optional<bool> idle) const {
        if (InRoom() && Cutscene() && !Paused()) return SceneFront::Room;
        if (!idle) return SceneFront::Unknown;
        if (!*idle) return SceneFront::Covered;
        if (OnlyActs()) return SceneFront::Live;
        // A file can play alone or over the scene flags. Never infer a film just because a scene lost its stereo pair.
        if (Film() && !Paused() && GameStates{low & ~(kActs | 1ull << 19), high}.Playing()) return SceneFront::Film;
        return SceneFront::Covered;
    }
    bool PhotoMode() const { return (high >> (77 - 64) & 1) != 0; }
    bool Down() const { return low & (1ull << 10 | 1ull << 15 | 1ull << 41 | 1ull << 42); }  // dead or fainted, until he stands again
    // From the end of the fade to the first light: a scene of the game that comes in between has the picture.
    bool Faints() const { return low >> 15 & 1 && !Acts(); }
    // Only the way back to the body holds the picture: no scene, no loading, and the player neither dead nor fainted.
    bool OnTheWayBack() const { return low >> 10 & 1 && GameStates{low & ~(1ull << 10), high}.Playing(); }
};
// The states now, or nothing without the object that holds them, as before the title.
std::optional<GameStates> ReadGameStates();

// Whether the player is in that room, also under a menu there, and whether nothing else has the picture: no menu and no scene.
struct InRoom {
    bool there = false, free = false;
};
InRoom ReadInRoom(const void* ui_load, const void* controller_update);
// Whether the player's room counts as exploration at its places. Not until this is said: the room then has the flat screen.
void LetRoom(bool through) noexcept;

// True only for the idle, empty root menu seen during exploration, with the player in control of the picture. A missing or
// unstable controller is unknown.
std::optional<bool> ExplorationMenuClear(const void* ui_load, const void* controller_update);

// Read the menu against the same game state already used for scene input.
SceneFront ReadSceneFront(const void* ui_load, const void* controller_update, const GameStates& states);

// The same for a player who is out of his body and chooses the way back: he looks around and moves by himself. True up to the
// choice alone, since the stage behind it ends only once the notices have gone, which first person holds still.
bool ChoosesTheWayBack(const void* ui_load, const void* controller_update);
bool ChoosesTheWayBackAt(std::uintptr_t image);
// The game keeps its picture black after a defeat: a player who fainted is brought to another place, or one who chose the way back is
// brought into his body.
bool KeepsItDarkAt(std::uintptr_t image);

}  // namespace decima
