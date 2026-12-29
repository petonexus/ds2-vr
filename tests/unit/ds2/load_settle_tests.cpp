// The pieces on his back in the game's own order (issue 158): only with the switch on, once for each wish, and never again after a
// piece was not where it had been.
#include "ds2/load_settle.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "cargo_game.h"
#include "ds2/cargo_list.h"

using namespace cargo_game;

namespace {

constexpr std::array<std::uint64_t, 3> kPack{0x53, 0x51, 0x52};
constexpr std::uint64_t kWorn = 0x61;

struct Pack : Session {
    Block entry{0x118}, row{8}, list{8 * kPack.size()};
    Address back = game.slots.at() + 2 * 0x1D0;
    Piece& worn;
    std::vector<bool> calls;  // of the game's sorter, each with whether it only asked

    explicit Pack(bool on = true) : worn(game.Add(kWorn, kNormal, {0, 0, 1})) {
        game.Set(2, true);  // the player's own camera, in first person
        MoveToSlot(0, worn.info.at(), decima::kLeftArmSlot, 1);
        Field<std::int32_t>(back, 0x10) = 1;
        Field<Address>(back, 0x18) = row.at();
        Field<Address>(row.at()) = entry.at();
        Field<std::uint16_t>(back, 0x20) = Field<std::uint16_t>(back, 0x24) = static_cast<std::uint16_t>(kPack.size());
        Field<std::int32_t>(entry.at(), 0x108) = static_cast<std::int32_t>(kPack.size());
        Field<Address>(entry.at(), 0x110) = list.at();
        for (std::size_t i = 0; i < kPack.size(); ++i) {
            auto& piece = game.Add(kPack[i], kNormal, {0, 0, 1});
            Field<Address>(piece.info.at(), 0x98) = back;
            At(i) = piece.info.at();
        }
        game.sorts = [this](Address slot, bool only_ask) {
            calls.push_back(only_ask);
            Check(slot == back, "only the back is sorted");
            if (std::ranges::is_sorted(Ids())) return false;
            if (!only_ask) std::sort(&At(0), &At(0) + kPack.size(), [](Address a, Address b) { return decima::PieceId(a) < decima::PieceId(b); });
            return true;
        };
        game.settle = on;
        for (int i = 0; i < 5; ++i) Frame(11);
    }
    Address& At(std::size_t i) { return Field<Address>(list.at(), 8 * i); }
    std::vector<std::uint64_t> Ids() {
        std::vector<std::uint64_t> ids;
        for (std::size_t i = 0; i < kPack.size(); ++i) ids.push_back(decima::PieceId(At(i)));
        return ids;
    }
    bool Sorted() { return std::ranges::is_sorted(Ids()); }
    void Ask() { ds2::AskToSettleLoad(GetTickCount64(), game.player.at()); }
};

void Settles() {
    g_case = "settles";
    Pack pack;
    const auto arm = pack.worn.slot();
    for (int i = 0; i < 20; ++i) pack.Frame(11);
    Check(pack.calls.empty() && !ds2::TakeLoadSettled(), "nothing before he asks");
    pack.Ask();
    for (int i = 0; i < 20; ++i) pack.Frame(11);
    Check(pack.Sorted() && pack.calls == std::vector{true, false}, "asked first, then done, and once");
    Check(ds2::TakeLoadSettled() == core::CargoNote::Settled && !ds2::TakeLoadSettled(), "he is told once");
    Check(arm && pack.worn.slot() == arm, "what hangs on the arm stays");
    pack.Ask();
    for (int i = 0; i < 20; ++i) pack.Frame(11);
    Check(pack.calls.size() == 3 && ds2::TakeLoadSettled() == core::CargoNote::InOrder, "a load in order is left alone, and says so");
}

void SwitchedOff() {
    g_case = "switched off";
    Pack pack(false);
    pack.Ask();
    for (int i = 0; i < 20; ++i) pack.Frame(11);
    Check(!ds2::MaySettleLoad() && !ds2::SettleLoadForTrial() && pack.calls.empty() && !pack.Sorted(), "nothing at all");
}

void Waits() {
    g_case = "a piece in the hand";
    Pack pack;
    auto& held = pack.game.Add(0x71, kNormal, {0, 0, 1});
    pack.controllers[1].grip = 1;
    pack.game.Place(pack.game.hands[1], &held);
    pack.Feel();
    pack.Ask();
    for (int i = 0; i < 80; ++i) pack.Frame(11);
    Check(pack.calls.empty() && ds2::TakeLoadSettled() == core::CargoNote::NotSettled, "it is not done, says so, and the wish ends");
}

void Spoiled() {
    g_case = "a lost piece";
    Pack pack;
    pack.game.sorts = [&](Address slot, bool only_ask) {
        pack.calls.push_back(only_ask);
        if (!only_ask) Field<std::int32_t>(pack.entry.at(), 0x108) = Field<std::uint16_t>(slot, 0x24) = 2;
        return true;
    };
    pack.Ask();
    for (int i = 0; i < 20; ++i) pack.Frame(11);
    Check(ds2::TakeLoadSettled() == core::CargoNote::NotSettled && !ds2::MaySettleLoad(), "it is seen, and the switch is off for good");
    pack.Ask();
    for (int i = 0; i < 20; ++i) pack.Frame(11);
    Check(pack.calls.size() == 2, "it is never asked again");
}

// The line stands after all his pieces, and only while it can do something.
void Line() {
    for (const bool on : {true, false}) {
        g_case = on ? "the line" : "no line";
        Pack pack(on);
        for (int i = 0; i < 3; ++i) {
            ds2::WantCargoList(GetTickCount64(), pack.game.player.at());
            pack.Frame(11);
        }
        const auto page = ds2::CargoListNow(GetTickCount64(), 0);
        Check(page && page->total == 4u + on, "his four pieces, and the line with the switch on");
        for (unsigned i = 0; i < page->count; ++i) Check(page->rows[i].settles == (i == 4), "the line comes last");
    }
}

}  // namespace

int main() {
    Settles();
    SwitchedOff();
    Waits();
    Spoiled();
    Line();
}
