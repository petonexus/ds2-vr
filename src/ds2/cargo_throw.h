// A piece of cargo that a hand throws strikes whoever it flies into. The game has a blow for that (`BaggageThrow`): it looks along
// the piece's flight at every step, hits one person or machine at most and never the one who threw it. But it does so only for a
// piece that was let go as a throw of somebody, and the hand's own release is a mere putting down. So a throw says who threw it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace live { struct Host; }

namespace ds2 {

void StartThrows(const live::Host& host);
void StopThrows();
// Of `cargo.strikes`: 1, or what DS2VR_THROW_STRIKES says. At 0 a thrown piece touches nobody, as before R40.
double ThrowStrikesAtFirst();

// The steps of one throw, on whichever thread of the game they happen. Each throw gives one line in the log, `throw: ...`.
void ThrowOpens(std::uint64_t now, std::size_t side, float speed);  // the hand opened in a swing
std::optional<std::uint64_t> Thrower(std::uintptr_t player);        // who throws, or nothing when the piece is to strike nobody
void ThrowGone(std::uint64_t now, std::size_t side, std::uint64_t id, bool strikes);
void FollowThrow(const void* component);                            // after the free physics tick of any piece
void WatchThrows(std::uint64_t now);                                // often, for a throw that never came about
// How far the nearest enemy is from a place in the world, from the side that knows them, or null.
using EnemyGapAt = std::optional<float>(const std::array<double, 3>& at);
void ThrowsHearEnemies(EnemyGapAt* gap);
std::string ThrowReport();  // how many throws the log has told, and the last of them

}  // namespace ds2
