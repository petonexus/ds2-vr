// The list of his cargo behind his back: what the game says he carries, the piece that the grip takes out of it, and the grip that
// belongs to the list alone while it is open.
#include "ds2/cargo_list.h"

#include <cstdint>
#include <optional>

#include "cargo_game.h"

using namespace cargo_game;

namespace {

constexpr std::uint64_t kFirst = 0x51, kSecond = 0x52, kLoose = 0x77;

struct Load : Session {
    Piece &first, &second;
    Load() : first(game.Add(kFirst, kNormal, {0, 0, 1})), second(game.Add(kSecond, kNormal, {0, 0, 1})) {
        game.Set(2, true);  // the player's own camera, in first person
        MoveToSlot(0, first.info.at(), decima::kLeftWaistSlot, 1);
        MoveToSlot(0, second.info.at(), decima::kRightWaistSlot, 1);
        Check(first.slot() && second.slot(), "both are packed");
        for (int i = 0; i < 5; ++i) Frame(11);
    }
    void Open(int count) {
        for (int i = 0; i < count; ++i) {
            ds2::WantCargoList(GetTickCount64(), game.player.at());
            Frame(11);
        }
    }
    std::optional<core::CargoPage> Page(unsigned lit = 0) { return ds2::CargoListNow(GetTickCount64(), lit); }
    bool InHand(const Piece& piece) const { return piece.slot() == game.hands[1].slot; }
};

void Shows() {
    g_case = "shows";
    Load load;
    Check(!load.Page(), "nobody asked");
    load.Open(3);
    const auto page = load.Page();
    Check(page && page->total == 2 && page->count == 2 && page->first == 0, "both pieces are in the list");
    Check(page->rows[0].fits && page->rows[1].fits && page->rows[0].id != page->rows[1].id, "each once, and an empty hand can have either");
    for (int i = 0; i < 30; ++i) load.Frame(11);
    Check(!load.Page(), "it is over once nobody asks");
}

void Takes() {
    for (const unsigned chosen : {0u, 1u}) {
        g_case = "takes";
        Load load;
        load.Open(3);
        const auto page = load.Page();
        Check(page && page->Row(chosen), "the row is on view");
        const auto id = page->rows[chosen].id;
        Check(ds2::TakeFromCargoList(GetTickCount64(), *page->Row(chosen)), "it is asked for");
        load.controllers[1].grip = 1;
        for (int i = 0; i < 80; ++i) load.Frame(11);
        auto &taken = id == kFirst ? load.first : load.second, &other = id == kFirst ? load.second : load.first;
        Check(load.InHand(taken) && other.slot() && !load.InHand(other), "that piece is in the right hand and the other is still on him: " + load.game.log + ds2::HandCargoReport());
    }
}

void Refuses() {
    g_case = "no room";
    Load load;
    load.game.fits = [](std::uint8_t) { return false; };
    load.Open(3);
    const auto page = load.Page();
    Check(page && page->total == 2 && !page->rows[0].fits, "a piece that does not fit the hand is in the list and says so");
    const auto was = load.first.slot(), also = load.second.slot();
    Check(!ds2::TakeFromCargoList(GetTickCount64(), page->rows[0]), "it is not asked for");
    load.Open(20);
    Check(load.first.slot() == was && load.second.slot() == also, "and nothing moves");
}

// The hand is behind his back, but a loose piece can lie there too.
void KeepsTheGrip() {
    for (const bool open : {false, true}) {
        g_case = open ? "a loose piece beside the open list" : "a loose piece without a list";
        Load load;
        auto& loose = load.game.Add(kLoose, kNormal, load.body.World(load.controllers[1].at));
        const auto pass = [&](int count) {
            if (open) return load.Open(count);
            for (int i = 0; i < count; ++i) load.Frame(11);
        };
        pass(20);
        load.controllers[1].grip = 1;
        pass(20);
        Check(load.InHand(loose) != open, "the closing hand takes it only when the grip is not the list's");
    }
}

}  // namespace

int main() {
    Shows();
    Takes();
    Refuses();
    KeepsTheGrip();
}
