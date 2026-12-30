// What src/ds2/hand_cargo.cpp knows of both hands, for it and for its reports in src/ds2/hand_cargo_report.cpp. Everything here is
// read and written under g_lock, except what is set once before g_ready.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>

#include "core/cargo_place.h"
#include "core/hand_grab.h"
#include "core/hip_place.h"
#include "decima/hand_cargo.h"
#include "ds2/cargo_hold.h"
#include "ds2/cargo_motion_probe.h"
#include "ds2/cargo_trace_text.h"
#include "ds2/hand_cargo.h"
#include "ds2/steering.h"

namespace ds2::hand_cargo {

inline constexpr std::uint64_t kFreshMs = 50;    // a palm older than this is no longer where the hand is
inline constexpr std::uint64_t kLookMs = 100;    // how often each hand looks for the nearest free piece, and where its own is
inline constexpr std::uint64_t kNearMs = 300;    // how long what a hand saw near it holds

// Down to the ground, onto the back, over to the other hand that holds the piece too, onto a limb, or onto the vehicle beside him.
enum class Letting { No, Down, Back, Over, Limb, Load };

// A brief pause inside the shoulder release area. Only the native holding update can
// check the backpack, and only a still-current pose may use that answer for a pulse.
class StowCue {
public:
    void Feel(std::uint64_t now, std::optional<core::Vec3> position, bool inside);
    bool Check(std::uint64_t now);
    void Allow(std::uint64_t checked);
    bool Take(std::uint64_t now);

private:
    core::Vec3 start_{};
    std::uint64_t since_ = 0, last_ = 0, checked_ = 0;
    bool ready_ = false, felt_ = false;
};

struct Hand {
    core::HandGrab grab;
    core::HandGrab backpack;
    StowCue stow_cue;
    std::optional<core::Vec3> palm, glove;
    Letting letting = Letting::No;  // chosen when the hand opens, kept until it is empty
    std::optional<CargoThrow> toss;
    std::uint64_t thrown = 0;
    bool stow_asked = false, put_down_felt = false;  // the game took this opening's request
    std::optional<StowConfirmation> stow;
    std::uint64_t stow_checked = 0;
    std::uint64_t stow_requests = 0, stow_blocked = 0, stow_unconfirmed = 0;
    CargoFeel feel = CargoFeel::None;  // what the hand did since TakeCargoFeel last asked
    bool hidden_rest = false;  // an arm or vehicle could take the case, but the backpack had priority
    std::uint64_t tries = 0, asked = 0, taken = 0, refused = 0, put_down = 0, stowed = 0, from_back = 0;
    std::uint64_t nearest_id = decima::kNoPiece, asked_id = decima::kNoPiece, taken_id = decima::kNoPiece;
    std::uint64_t held_id = decima::kNoPiece, from_back_id = decima::kNoPiece;
    std::uint64_t to_swing_id = decima::kNoPiece;  // the piece last offered for a blow
    std::uint64_t down_id = decima::kNoPiece, stow_id = decima::kNoPiece, thrown_id = decima::kNoPiece;
    // The nearest free piece, from the palm, as the hand saw it last; and where the game has the piece this hand holds.
    bool close = false;
    float nearest = std::numeric_limits<float>::infinity();
    std::optional<core::Vec3> nearest_at, held_at;
    std::uint64_t tried_at = 0, looked_at = 0, held_looked_at = 0, held_id_at = 0;
    // The last opening, until the game let the piece go, and how the last squeeze near cargo failed.
    std::uint64_t opened_at = 0, hastened = 0;
    std::optional<std::uint64_t> release_ms;
    float open_speed = 0, gap = std::numeric_limits<float>::infinity();
    std::optional<core::Vec3> box;  // the size of the nearest piece
    const char* refusal = nullptr;
    // The piece of the other hand that this one closed on too, for as long as it stays closed.
    std::uint64_t also = decima::kNoPiece;
    bool slapped = false;                    // its gun goes onto the back to be drawn (gun_slap.h)
    core::LimbRest rest;                     // where the held piece rests against the body
    std::optional<core::Limb> fits;          // the limb whose slot takes the held piece, as the game says
    std::optional<core::Limb> stays, goes;   // where it would stay if the hand opened now, and where it goes since it did
    std::uint64_t stays_at = 0;
    std::uint64_t handed_over = 0, put_on = 0;
    std::uint64_t off_body = 0, off_body_id = decima::kNoPiece;  // taken from an arm or the waist
    std::optional<core::HipPlace> closed_at;  // what else the hand was at as it closed, until it opens
    bool passed = false;                      // and this closing left the piece at the waist alone
    std::uint64_t left_on = 0;                // how many did

    void ClearPlacementHints() {
        stow_cue = {};
        hidden_rest = false;
        if (feel == CargoFeel::WouldStay) feel = CargoFeel::None;
    }
};

void StowHeld(void* holding, std::uintptr_t player, int side, std::uint64_t id);
void ConfirmStow(Hand& hand, std::uint64_t now, bool holding);

inline bool g_hooked = false;  // commands and mod stop are serialized by the host
inline std::atomic<bool> g_ready = false;
inline std::mutex g_lock;
inline std::optional<decima::HandTables> g_hand_tables;
inline std::optional<decima::CargoTables> g_cargo_tables;
inline std::optional<decima::CargoLookup> g_cargo_lookup;
inline std::optional<PieceTrace> g_piece_trace;
inline std::uint64_t g_trace_serial = 0;
inline void ClearPieceTrace() {
    if (g_piece_trace) StopCargoMotionProbe();
    g_piece_trace.reset();
}
inline decima::HandFree* g_free = nullptr;
inline decima::PieceFits* g_fits = nullptr;
inline decima::PutDownRequest* g_put_down = nullptr;
inline decima::StowRequest* g_stow = nullptr;
inline decima::ReleaseHeld* g_release = nullptr;
inline decima::MoveToSlot* g_move = nullptr;
inline std::atomic<bool> g_drop = false;  // a trial wants a piece from the back in the right hand
inline std::uintptr_t g_player = 0;
inline std::optional<decima::BodyFrame> g_body;
inline std::uint64_t g_felt_at = 0;
inline std::array<bool, 2> g_holding{};
inline std::array<Hand, 2> g_hands;
inline std::optional<core::Pose> g_head;  // of the last hands, in OpenXR's axes, y up
inline decltype(live::Host::log) g_log = nullptr;

inline bool CurrentLocked(std::uint64_t now) {
    return CargoPose{g_player, g_felt_at}.Current(now, reinterpret_cast<std::uintptr_t>(PlayerEntity()), AnotherCamera());
}

// Both hands share one backpack. The hand can be empty before the destination has been confirmed.
inline bool StowingLocked() {
    return g_hands[0].stow_asked || g_hands[0].stow || g_hands[1].stow_asked || g_hands[1].stow;
}

inline bool NearLocked(const Hand& hand, std::uint64_t now) {
    return hand.close && now >= hand.looked_at && now - hand.looked_at <= kNearMs;
}

}  // namespace ds2::hand_cargo
