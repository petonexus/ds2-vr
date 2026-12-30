// When the player's room in the ship is seen through the player's eyes: at each of its places, while the game waits there for a
// choice. From the moment that something is chosen the body gets up and walks by itself, which the flat screen shows, until it has
// been at the next place for a moment. A setting of the player's asks for it, and the mod has a way back by itself (ds2/room_way.h).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "core/panel_place.h"
#include "decima/menu.h"
#include "decima/private_room.h"
#include "decima/view_source.h"

namespace render { enum class Interaction; }
namespace xr { struct Overlay; struct StereoFrame; }

namespace ds2 {

// Centre and width on the same plane as the room marks, in tangents of the game's view.
struct RoomCaption {
    render::Interaction guide;
    float x, y;
    std::uint8_t place;
    bool quiet_focus = false;
    float focus_y = 0;  // the mark itself, before the caption is offset
    std::optional<std::array<float, 2>> other_time{};  // the other bed mark in the same tangents
    enum class Rows { Single, Either, AboveOnly };
    Rows rows = Rows::Single;  // space left by the native marks before checking each eye
    static constexpr float kWidth = .42f;
    core::PanelPlane Plane(core::Pose centre, float away) const noexcept;
    std::optional<core::PanelPlane> Place(const xr::Overlay& marks, float away, bool band, const xr::StereoFrame& frame,
                                          const xr::Overlay& corner, std::optional<core::Pose> turn = {}) const noexcept;
};
std::optional<RoomCaption> FindRoomCaption(const decima::RoomMarks& marks, const decima::ViewFrustum& lens) noexcept;
std::optional<RoomCaption> ReadRoomCaption(const decima::ViewFrustum& lens) noexcept;
void RoomCaptionShown(render::Interaction guide) noexcept;

struct RoomNow {
    std::optional<std::uint8_t> shown;
    bool waits = false;  // at a place that is not to be shown yet
};

class RoomStay {
public:
    // The game's camera still travels to the place as it begins.
    static constexpr std::uint64_t kSettleMs = 350;
    std::optional<std::uint8_t> Follow(std::optional<std::uint8_t> place, std::uint64_t now);
    // `drawing`: the headset's session runs. One that ended by itself, as with the headset gone, lets the room go like a Stop:
    // nobody sees the marks through the eyes then, and the game needs its own prompt back (TakesRoomPrompt). The mod's panel ends
    // nothing. `clear`: no menu or scene has the picture.
    RoomNow Look(bool drawing, bool clear, std::optional<std::uint8_t> place, std::uint64_t now);

private:
    std::optional<std::uint8_t> place_;
    std::uint64_t since_ = 0;
};

// Once per frame of the game, before anything asks whether it is in exploration: whether the room's places are let through.
bool FollowRoomWay(bool wanted, decima::InRoom room, std::uint64_t now) noexcept;
// Why the flat screen has the room although first person is wanted there, or nothing. Under a menu or a scene it is that.
const char* RoomFlat() noexcept;
// A line for the log, once each time that first person gave a place back by itself, or nothing. From the thread of FollowRoomWay.
std::string TakeRoomLoss();

// Reads the room, once per frame of the game, for RoomStay::Look.
RoomNow SampleRoom(bool drawing, bool clear, std::uint64_t now) noexcept;
// What RoomShown says from now on. It stays through a frame that takes long, as nothing in the room changes in it, so whoever stops
// sampling takes it back. End the exploration before a place, or a thread that asks for both finds the open world in between.
void PublishRoom(std::optional<std::uint8_t> shown) noexcept;
// The place that is shown now, or nothing. From any thread.
std::optional<std::uint8_t> RoomShown() noexcept;
// How high the shoulder joints of the body are there as the game poses it, in metres over its root. It is forgotten with the place.
void NoteRoomShoulders(float height) noexcept;
std::optional<float> RoomShoulders() noexcept;
// The hands that the animation has there, on top of those that are taken anyway.
std::array<bool, 2> RoomHands(std::array<bool, 2> taken) noexcept;
// At one place the right stick turns what lies on the table, so it does not turn the view.
bool RoomTurnsThing() noexcept;
// The place, whether it is shown, and what the game marks there and says that the player looks at. `marks_read`: no marks because
// there are none, or because they could not be read. The first keeps a place that has marks waiting, the second opens it after 4 s.
std::string RoomReport(bool interface_shown, std::uint64_t frames);

}  // namespace ds2
