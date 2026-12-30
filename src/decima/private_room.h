// The player's room in the ship. The game runs it as a row of places (EDSPrivateRoomPlayerState): at each the body stays put, and
// the game marks what can be done there and shows the words of the one that the player looks at. Between two places the body gets
// up and walks by itself.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace decima {

inline constexpr std::uint8_t kTurnPlace = 8;  // OnWeaponCheck: PrivateRoom_TurnWeapon has a stick there
inline constexpr std::uint8_t kPodPlace = 9;   // OnBBPod: the game's animation has both hands

// Empty when this is not the build that was read.
struct RoomTables {
    std::uintptr_t data;           // a global of the game, whose object points to the place
    std::uintptr_t parts, marks;   // the interface, and the table of the part with the room's marks
    std::uintptr_t speech = 0, talks = 0;  // globals too: who speaks, and the talk that runs
};
std::optional<RoomTables> ResolveRoomTables() noexcept;

// The place where the player is, while the game waits there for a choice. Empty outside the room, from the moment that something is
// chosen until the next place begins, and at the two places that only play a scene.
std::optional<std::uint8_t> ReadRoomPlace(const RoomTables& tables) noexcept;
// Only the camera may stay during a choice, and only while the caller confirms a stationary body
// at the same place. Interaction readers above and below still require fresh, unchosen offers.
void AllowRoomAction(std::optional<std::uint8_t> place) noexcept;
std::optional<std::uint8_t> RoomPlace(bool* acting = nullptr) noexcept;

// The fields that decide it, as they are, for the report. Empty when there is no place at all.
struct RoomFields {
    std::uint8_t state = 0, waiting = 0;
    std::int32_t offers = 0;
    bool first = false, chosen = false;
    std::optional<std::uint8_t> Place(std::optional<std::uint8_t> action = {}) const noexcept;
};
std::optional<RoomFields> ReadRoomFields(const RoomTables& tables) noexcept;

enum class RoomWord : std::uint8_t { None, Sleep, Pack, SleepMorning, SleepNight };

// The marks of the place: how many the game shows, how many the player looks at, and what the first of those does (EDSFunction).
// `at` has the places in the world of the first `shown` of them, with their actions.
struct RoomMarks {
    std::uint8_t shown = 0, looked_at = 0;
    std::int32_t action = -1;
    struct At {
        std::int32_t action;
        std::array<double, 3> place;
    };
    std::array<At, 32> at{};
    std::uint32_t focus = 0;  // one bit per visible mark, in the same order
    std::array<RoomWord, 32> words{};
    std::uint8_t named = 0;
    bool quiet = false;  // ReadRoomOffers verified no current or pending speech
};
std::optional<RoomMarks> ReadRoomMarks(const RoomTables& tables, std::uintptr_t text_table = 0) noexcept;
// Only for optional captions. Require a waiting place and fresh offers before relying on the words of a mark.
std::optional<RoomMarks> ReadRoomOffers(const RoomTables& tables, std::uint8_t place, std::uintptr_t text_table) noexcept;

// What the game goes by when it takes the marks of a place away. A part that cannot be read holds nothing.
struct RoomHold {
    std::uint32_t speech = 0;  // who speaks, by bit, and eight bits up who waits to
    bool talk = false;
    bool busy = false, kept = false;  // the marks stay as they are: one of them still moves, or the game wants it so
    bool quiet = false;  // a missing read does not establish silence
    bool held() const { return talk || (speech & 0x1515) != 0; }
};
RoomHold ReadRoomHold(const RoomTables& tables) noexcept;

// The action (EDSFunction) that the game asks a prompt for (kPromptRequest), or nothing.
std::optional<int> PromptAction(const void* request) noexcept;
inline constexpr int kMenuAction = 158;  // on the pad's menu button, which opens the terminal at most places of the room

}  // namespace decima
