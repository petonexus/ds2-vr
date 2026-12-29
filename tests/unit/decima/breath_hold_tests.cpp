// When the game takes the player's breath, in a stand-in for the game's memory.
#include "decima/breath_hold.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "breath hold: %s\n", why);
    std::exit(1);
}

struct Player {
    std::vector<std::byte> entity = std::vector<std::byte>(0x5800), parameters = entity, controller = std::vector<std::byte>(0x7600);
    static constexpr std::uintptr_t kTable = 0x1230;
    static std::uintptr_t At(const std::vector<std::byte>& object) { return reinterpret_cast<std::uintptr_t>(object.data()); }
    static void Put(std::vector<std::byte>& object, std::size_t at, const auto& value) { std::memcpy(object.data() + at, &value, sizeof value); }
    Player() {
        Put(entity, 0x56C8, At(parameters));
        Put(entity, 0x5658, At(controller));
        Put(parameters, 0, kTable);
        Put(parameters, 0x2B0, At(controller));
        Flag(280);
    }
    void Flag(unsigned number, bool on = true) {
        auto& byte = parameters[0x5D0 + number / 8];
        const auto bit = static_cast<std::byte>(1 << number % 8);
        byte = on ? byte | bit : byte & ~bit;
    }
    bool Open() const { return decima::BreathHoldOpen(At(entity), kTable); }
    bool Held() const { return decima::BreathHeld(At(entity), kTable); }
};

}  // namespace

int main() {
    Player player;
    Check(player.Open(), "the game takes the breath here, with no word on standing or crouching");
    player.Flag(280, false);
    Check(!player.Open(), "not in an action that is not the ordinary walk");
    player.Flag(280);
    for (const unsigned other : {48u, 101u, 109u}) {
        player.Flag(other);
        Check(!player.Open(), "nor with a weapon that forbids it, an aim or a reload");
        player.Flag(other, false);
    }
    for (const std::size_t at : {0x7388u, 0x7390u}) {
        for (const unsigned bit : {19u, 40u}) {
            Player::Put(player.controller, at, 1ull << bit);
            Check(!player.Open(), "nor while the game locks the arms");
            Player::Put(player.controller, at, 0ull);
        }
    }
    Player::Put(player.controller, 0x7310, 1u << 3);
    Check(!player.Open(), "nor while it locks the button");
    Player::Put(player.controller, 0x7310, ~(1u << 3));
    Check(player.Open(), "other buttons' locks do not count");
    Player::Put(player.parameters, 0x2B0, std::uintptr_t{8});
    Check(!player.Open(), "the parameters of somebody else");
    for (const unsigned active : {157u, 158u}) {
        Player holding;
        holding.Flag(155);
        holding.Flag(156);
        Check(!holding.Held(), "a hand on its way to the mouth holds no breath yet");
        holding.Flag(active);
        Check(holding.Held(), "either hand holds it");
        Player::Put(holding.parameters, 0, std::uintptr_t{8});
        Check(!holding.Held() && !decima::BreathHeld(0, Player::kTable), "not somebody else's");
    }
    Player other;
    Player::Put(other.parameters, 0, std::uintptr_t{8});
    Check(!other.Open() && !decima::BreathHoldOpen(0, Player::kTable) && !decima::BreathHoldOpen(8, Player::kTable),
          "another type, no player, or memory that is gone");
}
