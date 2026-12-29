// What the game says of the player's run, in a stand-in for the game's memory.
#include "decima/player_run.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "player run: %s\n", why);
    std::exit(1);
}

struct Player {
    std::vector<std::byte> entity = std::vector<std::byte>(0x5800), parameters = std::vector<std::byte>(0x7000);
    std::vector<std::byte> boost = std::vector<std::byte>(0x80), state = boost;
    static constexpr std::uintptr_t kTable = 0x1230, kController = 0x4560;
    static std::uintptr_t At(const std::vector<std::byte>& object) { return reinterpret_cast<std::uintptr_t>(object.data()); }
    static void Put(std::vector<std::byte>& object, std::size_t at, const auto& value) { std::memcpy(object.data() + at, &value, sizeof value); }
    Player() {
        Put(entity, 0x56C8, At(parameters));
        Put(entity, 0x5658, kController);
        Put(parameters, 0, kTable);
        Put(parameters, 0x2B0, kController);
        Put(parameters, 0x1338, At(boost));
        Put(parameters, 0x1340, At(state));
    }
    void Level(std::int32_t level) { Put(parameters, 0x34C, level); }
    std::optional<core::RunWord> Read() const { return decima::ReadPlayerRun(At(entity), kTable); }
};

}  // namespace

int main() {
    Player player;
    for (const std::int32_t level : {0, 1, 2, 4}) {
        player.Level(level);
        Check(player.Read() && !player.Read()->running, "a walk is no run");
    }
    player.Level(3);
    Check(player.Read() && player.Read()->running && !player.Read()->boosts, "the third level is the run");
    Check(!player.Read()->crouched, "a player who stands");
    Player::Put(player.parameters, 0x37C, std::int32_t{1});
    Check(player.Read()->crouched, "the stance is the game's own");
    Player::Put(player.parameters, 0x37C, std::int32_t{0});
    Player::Put(player.parameters, 0x9AC, std::uint8_t{1});
    Check(!player.Read()->boosts, "equipment that cannot boost yet");
    Player::Put(player.parameters, 0x6BE0, std::uint8_t{1});
    Check(player.Read()->boosts && player.Read()->running, "and that can");
    Player::Put(player.boost, 4, .5f);
    Check(!player.Read()->boosts, "not while it waits after the last one");
    Player::Put(player.boost, 4, 0.f);
    Player::Put(player.state, 0x70, std::uint8_t{1});
    Check(!player.Read()->boosts, "nor while the game keeps it off");
    Player::Put(player.state, 0x70, std::uint8_t{0});
    Player::Put(player.parameters, 0x1338, std::uintptr_t{0});
    Check(player.Read() && player.Read()->running && !player.Read()->boosts, "the run is read without it");
    Player::Put(player.parameters, 0x2B0, std::uintptr_t{8});
    Check(!player.Read(), "the parameters of somebody else");
    Player other;
    Player::Put(other.parameters, 0, std::uintptr_t{8});
    Check(!other.Read() && !decima::ReadPlayerRun(0, Player::kTable) && !decima::ReadPlayerRun(8, Player::kTable),
          "another type, no player, or memory that is gone");
}
