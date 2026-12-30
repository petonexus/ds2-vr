#include "ds2/ride_pickup.h"

#include <atomic>
#include <cmath>
#include <cstddef>
#include <optional>

#include "core/ideas.h"
#include "core/json.h"
#include "core/ride_piece.h"
#include "decima/arm_pose.h"
#include "decima/ride_offer.h"
#include "decima/rider_flags.h"
#include "ds2/steering.h"

namespace ds2 {
namespace {

constexpr unsigned kMotorcycle = 181;    // of RideCamera. In a truck the game takes nothing from the ground
constexpr std::uint64_t kLookMs = 40;    // as the count of the game's other offers
constexpr core::Tick kPieceBeside = core::kWouldStay;

std::atomic<std::uint64_t> g_set_aside = 0;
std::array<std::atomic<std::uint64_t>, 2> g_told{};  // left, right
std::atomic<std::uint64_t> g_beside_at = 0;          // when the last look had one that he can take

struct Rider {
    const void* player = nullptr;
    bool board = false;
};
Rider RiderNow() {
    const auto* player = PlayerEntity();
    if (!player || AnotherCamera()) return {};
    if (RidingBoard(reinterpret_cast<std::uintptr_t>(player))) return {player, true};
    return RideCamera() == kMotorcycle ? Rider{player, false} : Rider{};
}

struct Beside {
    decima::RidePickup piece;
    float right;  // metres from the rider
};
std::optional<Beside> BesideRider(const void* player, bool exclusive = false) {
    static const auto tables = decima::ResolveRideTables();
    if (!player || !tables) return {};
    const auto piece = decima::ReadRidePickup(reinterpret_cast<std::uintptr_t>(player), *tables);
    if (!piece) return {};
    if (exclusive) {
        const auto flags = decima::ReadRiderFlags(player);
        if (!flags || !flags->slow || flags->board_on_back || piece->refused) return {};
        const auto offers = decima::ReadMechanicsOffers(reinterpret_cast<std::uintptr_t>(player), *tables);
        if (!offers || !decima::OnlyRidePickup(*offers, *piece)) return {};
    }
    const auto body = decima::ReadEntityFrame(player);
    if (!body) return {};
    // The game chooses the hand in the same way (0x1009E10): by the rider's own right.
    return Beside{*piece, body->Point(std::array<double, 3>{piece->at.x, piece->at.y, piece->at.z}).x};
}

}  // namespace

std::optional<core::BoardPiece> BoardPieceNow() {
    const auto visit = CurrentBoardVisit();
    if (!visit || RideCamera() || !core::Ideas::On(core::Idea::Beside)) return {};
    const auto* player = PlayerEntity();
    const auto beside = BesideRider(player, true);
    if (!beside || !std::isfinite(beside->right) || player != PlayerEntity() || visit != CurrentBoardVisit()) return {};
    return core::BoardPiece{visit, beside->piece.ticket, beside->piece.at, beside->right > 0 ? 1u : 0u};
}

decima::ActionFlags* RidePickupFlags(decima::ActionFlags* asked) {
    if (!asked || !core::Ideas::On(core::Idea::Beside)) return nullptr;
    const auto rider = RiderNow();
    if (!rider.player) return nullptr;
    const auto flags = decima::ReadRiderFlags(rider.player);
    if (!flags || flags->word != asked || !flags->slow || !flags->looking_around) return nullptr;
    ++g_set_aside;
    return asked;
}

std::array<core::Tick, 2> TakeRidePickupTicks(std::uint64_t now) {
    static core::RidePiece feel;
    static std::uint64_t looked = 0;
    if (now - looked < kLookMs || !core::Ideas::On(core::Idea::Beside)) return {};
    looked = now;
    const auto rider = RiderNow();
    const auto beside = BesideRider(rider.player, rider.board);
    if (!beside || beside->piece.refused) return {};
    g_beside_at = now;
    std::array<core::Tick, 2> ticks{};
    if (const auto side = feel.Follow(now, beside->piece.at, beside->right)) {
        ticks[*side] = kPieceBeside;
        ++g_told[*side];
    }
    return ticks;
}

bool RidePieceBeside(std::uint64_t now) {
    const auto at = g_beside_at.load();
    return at && (now < at || now - at <= 500);
}

std::string RidePickupReport() {
    const auto rider = RiderNow();
    core::Json json;
    if (rider.player) json.Add("on", rider.board ? "board" : "motorcycle"); else json.Raw("on", "null");
    if (rider.board) json.Add("board_grip_offered", BoardPieceNow().has_value());
    if (const auto flags = decima::ReadRiderFlags(PlayerEntity()))
        json.Add("first_person", flags->looking_around).Add("slow", flags->slow).Add("board_on_back", flags->board_on_back);
    if (const auto beside = BesideRider(rider.player))
        json.Raw("piece", core::Json().Add("right", beside->right).Add("refused", beside->piece.refused).Text());
    else json.Raw("piece", "null");
    return json.Add("set_aside", g_set_aside.load()).Add("told_left", g_told[0].load()).Add("told_right", g_told[1].load()).Text();
}

}  // namespace ds2
