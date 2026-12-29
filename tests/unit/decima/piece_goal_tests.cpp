// Made-up pieces, delivery places and structures: where a piece goes, and what is left out when one of the links is missing.
#include "decima/piece_goal.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>
#include <vector>

#include "decima/hand_cargo.h"

namespace {

using Block = std::vector<unsigned char>;
using Address = std::uintptr_t;
Address At(const Block& b) { return reinterpret_cast<Address>(b.data()); }
void Put(Block& b, unsigned i, auto value) { std::memcpy(b.data() + i, &value, sizeof value); }
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "piece goal: %s\n", why);
    std::exit(1);
}

constexpr std::uint64_t kItem = (1ull << 62) + 42;
constexpr Address kTextTable = 0x1234;  // only compared, never read
constexpr std::int32_t kNumber = 77, kOther = 78;

Address g_piece, g_place, g_text, g_structure;
int g_asked;

struct Made {
    Block piece = Block(0x140), kind = Block(0x90), place = Block(0xE0), locator = Block(0x100), structure = Block(0x220);
    Block text = Block(0x40), letters = Block(64), global = Block(8);
    Made() {
        Put(piece, 0x18, kItem);
        Put(piece, 0x38, At(kind));
        Put(place, 0x38, At(locator));
        Put(place, 0x48, kOther);
        Put(locator, 0xC0, kNumber);
        Put(structure, 0x10, std::array<double, 3>{-1200.5, 340.25, 18});
        constexpr std::string_view words = "Made-up place";
        Put(text, 0, kTextTable);
        Put(text, 0x20, At(letters));
        Put(text, 0x28, static_cast<std::uint16_t>(words.size()));
        std::memcpy(letters.data(), words.data(), words.size());
        Put(global, 0, At(structure));  // any address does: only the call looks behind it
    }
    auto Read() const {
        g_piece = At(piece), g_place = At(place), g_text = At(text), g_structure = At(structure), g_asked = 0;
        decima::PieceGoalCalls calls;
        calls.place = [](Address at) -> Address { return ++g_asked, at == g_piece ? g_place : 0; };
        calls.words = [](Address at) -> Address { return at == g_place ? g_text : 0; };
        calls.structure = [](Address, std::int32_t number) -> Address { return ++g_asked, number == kNumber ? g_structure : 0; };
        calls.structures = At(global);
        return decima::ReadPieceGoal(At(piece), kItem, calls, kTextTable);
    }
};

auto With(auto change) {
    Made one;
    change(one);
    return one.Read();
}

}  // namespace

int main() {
    const auto goal = Made().Read();
    Check(goal && std::string_view(goal->name.data()) == "Made-up place", "the words of the place");
    Check(goal->at && (*goal->at)[0] == -1200.5 && (*goal->at)[1] == 340.25 && (*goal->at)[2] == 18, "the structure of the locator's number, and where it stands");

    const auto own = With([](Made& m) { Put(m.place, 0x38, Address{0}), Put(m.place, 0x48, kNumber); });
    Check(own && own->at, "a place without a locator has a number of its own");
    for (const auto& lost : {With([](Made& m) { Put(m.locator, 0xC0, kOther); }), With([](Made& m) { Put(m.locator, 0xC0, std::int32_t{-1}); }),
                            With([](Made& m) { Put(m.global, 0, Address{0}); }), With([](Made& m) { Put(m.structure, 0x10, std::array<double, 3>{}); }),
                            With([](Made& m) { Put(m.structure, 0x18, std::numeric_limits<double>::quiet_NaN()); }), With([](Made& m) { Put(m.structure, 0x10, 1e9); })})
        Check(lost && !lost->at && lost->name[0], "a place that cannot be found keeps its name and has no distance");
    With([](Made& m) { Put(m.global, 0, Address{0}); });
    Check(g_asked == 1, "the game is not asked for a structure while it has none: that call would fail");
    const auto mute = With([](Made& m) { Put(m.text, 0, Address{0x99}); });
    Check(mute && !mute->name[0] && mute->at, "a text that is none leaves out the name alone");

    Check(!With([](Made& m) { Put(m.text, 0, Address{0x99}), Put(m.locator, 0xC0, kOther); }), "neither of the two is no goal");
    Check(!With([](Made& m) { Put(m.kind, 0x48, std::uint8_t{2}); }) && !g_asked, "what somebody threw away goes nowhere, as in the game's own menu");
    Check(!With([](Made& m) { Put(m.piece, 0x18, kItem + 1); }) && !g_asked, "a piece that is another by now is not asked about");
    Check(!With([](Made& m) { Put(m.piece, 0x38, Address{0}); }) && !g_asked, "nor one of no kind");

    // The load of the global in the function that finds a structure.
    Block code(32);
    Put(code, 9, std::array<unsigned char, 3>{72, 139, 61});  // mov rdi, [rip + 0x40]
    Put(code, 12, 0x40);
    const auto calls = decima::ResolvePieceGoal(code.data(), code.data(), code.data());
    Check(calls && calls->structures == At(code) + 16 + 0x40, "the global is where the function itself takes it");
    Check(!decima::ResolvePieceGoal(nullptr, code.data(), code.data()) && !decima::ResolvePieceGoal(code.data(), nullptr, code.data()) &&
          !decima::ResolvePieceGoal(code.data(), code.data(), nullptr), "nothing with one of the three missing");
    code[11] = 5;
    Check(!decima::ResolvePieceGoal(code.data(), code.data(), code.data()), "nor with another load there");
    return 0;
}
