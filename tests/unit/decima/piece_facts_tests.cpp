// Made-up pieces of cargo with the fields of the real ones: what is read of them, and what is left as a dash.
#include "decima/piece_facts.h"

#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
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
    std::fprintf(stderr, "piece facts: %s\n", why);
    std::exit(1);
}

constexpr std::uint64_t kItem = (1ull << 62) + 42;
constexpr Address kTextTable = 0x1234;  // only compared, never read

struct Made {
    Block piece = Block(0x140), other = Block(0x140), kind = Block(0x90), entry = Block(0x120), pieces = Block(16);
    Block text = Block(0x40), letters = Block(192);
    Made() {
        Put(piece, 0x18, kItem);
        Put(other, 0x18, kItem + 1);
        for (auto* one : {&piece, &other}) {
            Put(*one, 0x38, At(kind));
            Put(*one, 0x84, 75.f);
            Put(*one, 0x88, 200.f);
            Put(*one, 0xA0, At(entry));
        }
        Put(kind, 0x20, At(text));
        Put(kind, 0x4B, std::uint8_t{1});
        Put(kind, 0x60, 12.5f);
        Put(kind, 0x64, 200u);
        Put(kind, 0x68, 100u);
        Put(entry, 0x108, 1);
        Put(entry, 0x110, At(pieces));
        Put(entry, 0x11C, 12.5f);
        Put(pieces, 0, At(piece));
        Put(pieces, 8, At(other));
        Put(text, 0, kTextTable);
        Put(text, 0x20, At(letters));
        Say("Made-up <b>parts</b>");
    }
    void Say(std::string_view line) {
        Put(text, 0x28, static_cast<std::uint16_t>(line.size()));
        std::memcpy(letters.data(), line.data(), line.size());
    }
    auto Read() const { return decima::ReadPieceFacts(At(piece), kItem, kTextTable); }
};
bool Weighs(const std::optional<core::CargoFacts>& facts, float kilos) { return facts && facts->kilos && std::abs(*facts->kilos - kilos) < .01f; }
}  // namespace

int main() {
    Made made;
    const auto facts = made.Read();
    Check(facts && facts->Name() == "Made-up parts", "the name without the marks of the menu");
    Check(Weighs(facts, 12.5f), "a piece alone weighs what its stack does");
    Check(facts->box == 75 && facts->contents == 100, "the case by 0x84 and 0x68, the contents by 0x88 and 0x64");
    Check(facts->care == core::CargoCare::Fragile, "the care");

    // Partly filled: alone, the game's own sum is right. With others, which one is not full is not known.
    Put(made.entry, 0x11C, 7.f);
    Check(Weighs(made.Read(), 7), "a piece that is partly filled, alone in its stack");
    Put(made.entry, 0x108, 2);
    Check(made.Read() && !made.Read()->kilos, "a dash for one of a stack that does not add up");
    Put(made.entry, 0x11C, 25.f);
    Check(Weighs(made.Read(), 12.5f), "each of two full ones weighs what its kind does");
    Put(made.pieces, 0, At(made.other));
    Check(made.Read() && !made.Read()->kilos, "a stack that does not hold the piece says nothing of it");
    const auto with = [](auto change) {
        Made one;
        change(one);
        return one.Read();
    };
    for (const float wrong : {0.f, -1.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1e6f}) {
        const auto read = with([&](Made& m) { Put(m.entry, 0x11C, wrong); });
        Check(read && !read->kilos, "a weight that cannot be is a dash");
    }

    const auto bare = with([](Made& m) { Put(m.kind, 0x64, 0u); });
    Check(bare && !bare->contents && bare->box == 75, "no contents to lose, so a dash and not a number");
    const auto tool = with([](Made& m) { Put(m.kind, 0x68, 0u), Put(m.kind, 0x4B, std::uint8_t{5}), Put(m.piece, 0x84, 0.f), Put(m.piece, 0x88, 182.f); });
    Check(tool && !tool->cased && !tool->box && tool->contents == 91 && tool->Wear() == 91, "equipment has no case, and its wear is its own");
    Check(facts->cased && facts->Wear() == 75, "a parcel is as well as its case");
    const auto more = with([](Made& m) { Put(m.piece, 0x84, 130.f); });
    Check(more && more->cased && !more->box && !more->Wear(), "more left than there is of it is a dash");
    const auto last = with([](Made& m) { Put(m.piece, 0x84, .2f); });
    Check(last && last->box == 1, "what still holds is never at 0 percent");
    const auto scratched = with([](Made& m) { Put(m.piece, 0x84, 99.9f); });
    Check(scratched && scratched->box == 99, "and what is scratched never at 100");
    const auto odd = with([](Made& m) { Put(m.kind, 0x4B, std::uint8_t{10}); });
    Check(odd && !odd->care, "an unknown care is a dash");

    Check(!with([](Made& m) { Put(m.kind, 0x4D, std::uint8_t{9}); }), "a block that is no kind of piece gives nothing");
    Check(!with([](Made& m) { Put(m.piece, 0x18, kItem + 7); }), "and so does a piece that is another by now");
    Check(!with([](Made& m) { Put(m.piece, 0x38, Address{0}); }), "or one of no kind");
    const auto foreign = with([](Made& m) { Put(m.text, 0, Address{0x99}); });
    Check(foreign && foreign->Name().empty() && foreign->kilos, "a text that is none leaves the name out and nothing else");
    const auto open = with([](Made& m) { m.Say("Parts for %s"); });
    Check(open && open->Name().empty(), "a line with an open place is no name");
    // 62 letters and then one of two bytes, which would be cut in half.
    const auto lengthy = with([](Made& m) { m.Say(std::string(62, 'a') + "\xC3\xA7" "bbb"); });
    Check(lengthy && lengthy->Name() == std::string(62, 'a'), "a long name ends at a whole letter");
    return 0;
}
