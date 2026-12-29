// The arm that carries the Odradek: whether its root hangs from the game's camera or stays on the player's back, and what it
// turns to.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/pose.h"
#include "decima/signatures.h"

namespace decima {

// Once per frame for the arm. While the local player looks in first person it takes the arm off the back and hangs it from the
// game's camera, at an offset of its own resource; otherwise it leaves the arm where its mover puts it. A copy of the flag of
// first person, which another function of the arm renews, is the first thing it asks.
using OdradekArmPlace = void(void* arm);
inline constexpr Signature kOdradekArmPlace{
    "Odradek arm, camera or back", "48 89 5C 24 18 48 89 6C 24 20 57 48 83 EC 20 80 B9 17 04 00 00 00"};

// Turns the whole arm about the joint it hangs from, once per update and after a teleport. As a rule it goes with that joint.
// While bit 5 of its state is up, as at the end of a scan of a crouched player, it goes to where its parent faces, with a
// rotation of its own on top. The parent is the player's entity. Every new direction starts the turn again, and bit 6 says that
// it has ended, which a scan waits for.
using OdradekArmTurn = void(void* arm, float seconds);
inline constexpr Signature kOdradekArmTurn{
    "Odradek arm, turn", "40 57 41 56 48 81 EC 38 02 00 00 C5 78 29 AC 24 A0 01 00 00"};

// The table an arm begins with and the record of its type, as addresses of the process. And the record of the mover that hangs it
// from a joint of the back.
struct OdradekArmType {
    std::uintptr_t table, record, mover = 0;
};
OdradekArmType GameOdradekArm() noexcept;

// Keeps the copy of the flag down for the call above, and puts it back. Does nothing to an object of another type.
class FirstPersonAside {
public:
    FirstPersonAside(void* arm, const OdradekArmType& type) noexcept;
    ~FirstPersonAside();
    FirstPersonAside(const FirstPersonAside&) = delete;
    FirstPersonAside& operator=(const FirstPersonAside&) = delete;
    explicit operator bool() const noexcept { return flag_ != nullptr; }

private:
    std::uint8_t* flag_ = nullptr;
    std::uint8_t value_ = 0;
};

// Turns the direction the arm takes from its parent, so many radians to the left, for one call of OdradekArmTurn. Does nothing
// to an object of another type, to the arm of another parent, and while the arm goes with its joint.
class ParentTurned {
public:
    ParentTurned(void* arm, const OdradekArmType& type, const void* parent, float left) noexcept;
    ~ParentTurned();
    ParentTurned(const ParentTurned&) = delete;
    ParentTurned& operator=(const ParentTurned&) = delete;

private:
    void* own_ = nullptr;
    core::Quat value_;
};

// How the arm hangs from its joint: by an offset of its mover, which OdradekArmTurn writes anew every time as a turn without a
// shift. Read it before that call, and it belongs to the place where the arm and its sensor stand now.
class OdradekHang {
public:
    static std::optional<OdradekHang> Read(const void* arm, const OdradekArmType& type) noexcept;
    const std::array<double, 3>& sensor() const noexcept { return sensor_; }  // the entity at the end of the arm, in the world
    core::Vec3 shift() const noexcept;                                         // that the offset has, in the world
    void Shift(core::Vec3 world) const noexcept;                               // after the call: the whole arm, for one update

private:
    std::uintptr_t offset_ = 0;
    std::array<core::Vec3, 3> joint_{};  // its axes in the world
    core::Vec3 place_;                   // along these axes
    std::array<double, 3> sensor_{};
};

// Whether the body of the player is drawn, and not hidden or there only as a shadow. The game hides the arm by the same two
// values. False when it cannot be read.
bool BodyDrawn(const void* player) noexcept;

struct OdradekArmState {
    bool at_camera = false;     // its root hangs from the game's camera
    bool first_person = false;  // the copy of the flag
    bool to_parent = false;     // it turns to where its parent faces, and
    bool turned = false;        // has arrived there
    bool aims = false;          // the sensor is to look at a place in the world, and
    std::optional<float> off;   // looks this many degrees past it
    std::int32_t animation = 0;
    const void* arm = nullptr;     // the entities of the arm and of the sensor at its end
    const void* sensor = nullptr;  // null when there is none
};
std::optional<OdradekArmState> ReadOdradekArm(const void* arm, const OdradekArmType& type) noexcept;

}  // namespace decima
