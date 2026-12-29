// The game's list of signs (#184) in private memory: what is read of it, and the one byte that asks for a sign.
#include "decima/sign_list.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <vector>

namespace {

using namespace decima;
using Address = std::uintptr_t;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "sign list: %s\n", why);
    std::exit(1);
}

struct Block {
    std::vector<std::byte> bytes;
    explicit Block(std::size_t size) : bytes(size) {}
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
    template <class T>
    void Set(std::size_t offset, T value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
};

struct Game {
    static constexpr std::size_t kRows = 0xFEA0;
    Block manager{0x400}, holder{0x100}, lists{0x10A00}, commands{8 * 71}, interface{0x100}, names{0x100}, icons{0x40}, infos{8 * 4}, info{0x60 * 4};
    Block text{0x40}, letters{64};
    Address manager_at = manager.at(), holder_at = holder.at(), interface_at = interface.at();
    SignTables tables{reinterpret_cast<Address>(&manager_at), reinterpret_cast<Address>(&holder_at), reinterpret_cast<Address>(&interface_at), 0x1234};
    std::uint8_t count = 0;

    Game() {
        holder.Set(0x58, lists.at());
        manager.Set(0xA8, 3);
        interface.Set(0xD0, names.at()), names.Set(0xB8, icons.at());
        icons.Set(0x20, 3), icons.Set(0x28, infos.at());
        constexpr std::string_view kName = "A name <b>of</b> the game that is longer than one row of the wheel takes";
        static_assert(kName.size() > 64);
        letters = Block{128};
        std::memcpy(letters.bytes.data(), kName.data(), kName.size());
        text.Set(0, Address{0x1234}), text.Set(0x20, letters.at()), text.Set(0x28, static_cast<std::uint16_t>(kName.size()));
        for (unsigned i = 0; i < 3; ++i) infos.Set(i * 8, info.at() + i * 0x60);
        info.Set(0x20, std::uint8_t{5}), info.Set(0x21, std::uint8_t{1}), info.Set(0x48, text.at());
        info.Set(0x60 + 0x20, std::uint8_t{7}), info.Set(0x60 + 0x21, std::uint8_t{2}), info.Set(0x60 + 0x48, text.at());  // another player's
        info.Set(0xC0 + 0x20, std::uint8_t{99}), info.Set(0xC0 + 0x48, text.at());
        Add(5, 31, 0x12), Add(7, 33, 0), Add(30, 35, 9), Add(8, 34, 0x10);
    }
    void Add(std::uint8_t type, std::uint8_t category, std::uint8_t answer) {
        const auto row = kRows + count * std::size_t{0x28}, command = count * std::size_t{8};
        const bool may = answer == 0x12;
        commands.Set(command, std::uint32_t{1});  // another command, before the one that counts
        commands.Set(command + 4, std::uint8_t{0x0E}), commands.Set(command + 5, may), commands.Set(command + 6, may);
        lists.Set(row, category), lists.Set(row + 1, type), lists.Set(row + 2, answer);
        lists.Set(row + 0x18, 2), lists.Set(row + 0x20, commands.at() + command);
        lists.Set(0xFE9B, ++count);
    }
    bool Asked(unsigned row) const { return commands.bytes[row * 8 + 7] != std::byte{0}; }
};

}  // namespace

int main() {
    using core::SignGroup;
    using core::SignRefusal;
    Game game;
    const auto signs = ReadSigns(game.tables);
    Check(signs && signs->count == 4, "four signs");
    const auto& rows = signs->rows;
    Check(rows[0].type == 5 && rows[0].group == SignGroup::Symbols && rows[0].refusal == SignRefusal::None, "a symbol that may be put down");
    Check(rows[1].group == SignGroup::Fun && rows[1].refusal == SignRefusal::TooClose, "one that is too near to another");
    Check(rows[2].group == SignGroup::Help && rows[2].refusal == SignRefusal::OnlineOnly, "a call for help without the net");
    Check(rows[3].group == SignGroup::Talk && rows[3].refusal == SignRefusal::NotNow, "and one refused for a reason that has no word");
    Check(std::string_view(rows[0].name.data()) == "A name of the game that is longer than ", "the name in the game's words, cut to a row");
    Check(!rows[1].name[0] && !rows[2].name[0], "another player's name is not his, and none is made up");

    Check(!RequestSign(game.tables, 7) && !RequestSign(game.tables, 6) && !game.Asked(1), "what may not be put down is never asked for");
    Check(RequestSign(game.tables, 5) && game.Asked(0) && !game.Asked(1) && !game.Asked(2), "one byte, of the chosen row alone");
    Check(SignRequested(game.tables, 5) && !RequestSign(game.tables, 5), "it waits for the game, and is not asked for twice");
    game.commands.Set(7, std::uint8_t{0});
    Check(!SignRequested(game.tables, 5), "the game has taken it");
    Check(SignsInWorld(game.tables) == 3, "and counts its signs");

    const auto* manager = reinterpret_cast<const void*>(game.manager.at());
    Check(SignsAreOurs(manager, game.tables) && !SignsAreOurs(&game, game.tables) && !SignsAreOurs(nullptr, game.tables), "only of the game's one manager");
    game.lists.Set(0xFE9C, std::uint8_t{3});
    Check(!SignsAreOurs(manager, game.tables), "while the game's own list is open it is left alone");

    // Anything that is not as it should be: no list at all.
    game.lists.Set(Game::kRows, std::uint8_t{4});
    Check(!ReadSigns(game.tables), "a row of another kind");
    game.lists.Set(Game::kRows, std::uint8_t{31});
    game.lists.Set(Game::kRows + 0x20, Address{8});
    Check(!ReadSigns(game.tables) && !RequestSign(game.tables, 5), "a command that is not there");
    game.lists.Set(0xFE9B, std::uint8_t{72});
    Check(!ReadSigns(game.tables) && !RequestSign(game.tables, 7), "more rows than the game has");
    game.holder_at = 0;
    Check(!ReadSigns(game.tables) && !SignsAreOurs(manager, game.tables), "before the game has its interface");

    HandState hands;
    Check(!MaySign(hands), "not before the game lets him");
    hands.flags[0] = 1u << 19;
    Check(bool(MaySign(hands)), "it does");
    for (const unsigned flag : {20u, 21u, 154u, 370u}) {
        auto other = hands;
        other.flags[flag / 32] |= 1u << flag % 32;
        Check(!MaySign(other), "and each of these forbids it");
    }

    // The function that fills the list names both places.
    std::array<std::uint8_t, 0x40> code{};
    code[0x0F] = code[0x2B] = 0x48, code[0x10] = code[0x2C] = 0x8B, code[0x11] = code[0x2D] = 0x05;
    code[0x12] = 0x20, code[0x2E] = 0x10;
    const auto at = reinterpret_cast<Address>(code.data());
    const auto found = ResolveSigns(code.data());
    Check(found && found->manager == at + 0x0F + 7 + 0x20 && found->lists == at + 0x2B + 7 + 0x10, "the two pointers of the code");
    code[0x2C] = 0;
    Check(!ResolveSigns(code.data()) && !ResolveSigns(nullptr), "other code names nothing");
    std::puts("sign_list: ok");
}
