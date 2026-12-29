// Synthetic Decima memory. Only the two nested UUID tables can select a current goal.
#include "decima/mission_goal.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {
using Block = std::vector<unsigned char>;
using Address = std::uintptr_t;
Address At(const Block& block) { return reinterpret_cast<Address>(block.data()); }
void Put(Block& b, unsigned i, auto v) { std::memcpy(b.data() + i, &v, sizeof v); }

void Check(bool yes, const char* why) {
    if (!yes) {
        std::fprintf(stderr, "mission_goal: %s\n", why);
        std::exit(1);
    }
}

struct Fixture {
    Block slots = Block(48), system = Block(0x1A0), active = Block(0x98), goals = Block(0x50), fact = Block(0x30);
    Block database = Block(0x140), contexts = Block(8 * 32), view = Block(0x40), values = Block(8 * 28);
    Block entries = Block(2 * 8), other = Block(0x28), selected = Block(0x28), text = Block(0x38);
    std::string bytes = "Revisar a rota at\xC3\xA9 o ponto indicado.";
    decima::MissionTables tables{At(slots), At(slots) + 8, At(slots) + 16, At(slots) + 24,
                                  11, 12, 13, 14, 15, 16, 17};

    Fixture() {
        Put(slots, 0, At(system));
        Put(slots, 8, At(active));
        Put(slots, 16, At(database));
        Put(slots, 24, 1u);
        Put(system, 0, tables.system);
        Put(active, 0, tables.active);
        Put(system, 0x20, At(goals));
        Put(goals, 0, tables.goals);
        Put(goals, 0x20, 2);
        Put(goals, 0x28, At(entries));
        Put(goals, 0x40, At(fact));
        Put(fact, 0, tables.integer);
        Put(fact, 0x10, 2u);
        // The authored value points at another item. It answers only when the store has no live entry.
        Put(fact, 0x28, 0xC604ACEBu);
        Put(database, 0, tables.database);
        Put(database, 0x10, At(contexts));
        Put(database, 0x1C, 8u);
        // Context and fact both have a colliding entry in front of them.
        Put(contexts, 6 * 32, 6u);
        Put(contexts, 6 * 32 + 24, 0xA7F0C1E6u);
        Put(contexts, 7 * 32, 1u);
        Put(contexts, 7 * 32 + 16, At(view));
        Put(contexts, 7 * 32 + 24, 0xF20C0DFEu);
        Put(view, 0x20, At(values));
        Put(view, 0x2C, 8u);
        Put(values, 5 * 28, 5u);
        Put(values, 5 * 28 + 24, 0xB408A115u);
        Put(values, 6 * 28, 2u);
        Put(values, 6 * 28 + 16, 0x13F860F3u);  // raw CRC32C, without the occupied bit
        Put(values, 6 * 28 + 24, 0xE1F46D0Du);
        Put(entries, 0, At(other));
        Put(entries, 8, At(selected));
        Put(other, 0, tables.goal);
        Put(other, 0x10, 4u);
        Put(selected, 0, tables.goal);
        Put(selected, 0x10, 3u);
        Put(selected, 0x20, At(text));
        Put(text, 0, tables.text);
        Text(bytes);
    }

    void Text(std::string value) {
        bytes = std::move(value);
        Put(text, 0x20, reinterpret_cast<Address>(bytes.data()));
        Put(text, 0x28, static_cast<std::uint16_t>(bytes.size()));
    }
    auto Read() const { return decima::ReadMissionGoal(tables); }
};
}  // namespace

int main() {
    Fixture f;
    Check(f.Read().Text() == f.bytes, "resolve the localized text through both colliding UUID tables");
    Put(f.values, 6 * 28 + 16, 0u);
    Check(f.Read().Text().empty(), "a cleared current goal must immediately hide old text");
    Put(f.values, 6 * 28 + 16, 0xC604ACEBu);
    Check(f.Read().Text().empty(), "do not substitute a neighboring goal");
    Put(f.other, 0x20, At(f.text));
    f.Text("Check the current route.");
    Check(f.Read().Text() == f.bytes, "a different goal can supply its own current text");
    const auto reject = [](auto break_it) {
        Fixture g;
        break_it(g);
        Check(g.Read().Text().empty(), "no text from absent, malformed or mixed owners");
    };
    reject([](Fixture& g) { Put(g.slots, 8, Address{}); });
    reject([](Fixture& g) { Put(g.system, 0, g.tables.active); });
    reject([](Fixture& g) { Put(g.database, 0, g.tables.text); });
    reject([](Fixture& g) { Put(g.goals, 0x20, -1); });
    reject([](Fixture& g) { Put(g.goals, 0x20, 1000000); });
    reject([](Fixture& g) { Put(g.entries, 0, At(g.selected)); });
    reject([](Fixture& g) { Put(g.fact, 0, g.tables.goal); });
    reject([](Fixture& g) { Put(g.database, 0x1C, 7u); });
    reject([](Fixture& g) { Put(g.view, 0x2C, 0u); });
    reject([](Fixture& g) { Put(g.view, 0x20, UINTPTR_MAX - 8); });
    reject([](Fixture& g) { Put(g.contexts, 7 * 32 + 8, 4u); });
    reject([](Fixture& g) { Put(g.contexts, 7 * 32 + 24, 0u); });
    reject([](Fixture& g) { Put(g.values, 6 * 28 + 24, 0u); });
    reject([](Fixture& g) { Put(g.values, 6 * 28 + 8, 1u); });
    reject([](Fixture& g) { Put(g.selected, 0, g.tables.integer); });
    reject([](Fixture& g) { Put(g.text, 0, g.tables.goal); });
    reject([](Fixture& g) { Put(g.text, 0x28, std::uint16_t{65535}); });
    reject([](Fixture& g) { g.Text("   "); });
    reject([](Fixture& g) { g.Text("broken\xC3"); });
    reject([](Fixture& g) { g.Text(std::string("one\0two", 7)); });
    reject([](Fixture& g) { g.Text("Use {button}"); });
    reject([](Fixture& g) { g.Text("<unknown>"); });
    // The game's own reader falls back to the value written in the fact, with or without the context.
    for (const bool whole : {false, true}) {
        Fixture g;
        Put(g.other, 0x20, At(g.text));
        if (whole) Put(g.contexts, 7 * 32 + 24, 0u);
        else Put(g.values, 6 * 28 + 24, 0u);
        Check(g.Read().Text() == g.bytes, "without a live entry the authored goal is the menu's");
        Put(g.fact, 0x28, 0u);
        Check(g.Read().state == decima::GoalState::Missing, "an authored value of zero means that there is no goal");
        Put(g.view, 0x2C, 7u);
        if (!whole) Check(g.Read().state == decima::GoalState::Database, "a broken store is not an empty one");
    }
    f.Text("Siga\naté o <b>próximo</b> ponto.\n");
    Check(f.Read().Text() == "Siga até o próximo ponto.", "only the words of the goal reach the wrist");
    Check(!decima::ResolveMissionTables(), "the test process has no matching tables");
    return 0;
}
