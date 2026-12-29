#include "decima/mission_goal.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {
using Block = std::vector<char>;
using Address = std::uintptr_t;
Address At(const Block& block) { return reinterpret_cast<Address>(block.data()); }
void Put(Block& block, std::size_t at, auto value) { std::memcpy(block.data() + at, &value, sizeof value); }
void Check(bool value, const char* reason) {
    if (value) return;
    std::fprintf(stderr, "mission orders: %s\n", reason);
    std::exit(1);
}

struct Fixture {
    // The main order (type 1) has the larger key, so a plain sort by key would put the standard order (type 2) before it.
    static constexpr std::uint64_t kFirst = 0x10100000020, kOther = 0x200000020;
    Block globals = Block(32), system = Block(0x1A0), source = Block(0x100), database = Block(0x140);
    Block contexts = Block(8 * 32), facts = Block(0x60), booleans = Block(8 * 24), integers = Block(8 * 28);
    Block missions = Block(16), first = Block(0xA0), second = Block(0xA0), tasks = Block(16), other_task = Block(8);
    Block action = Block(0x50), next = Block(0x50), offered = Block(0x50), resource = Block(0x90), text = Block(0x38);
    Block visibility = Block(0x30), progress = Block(0x30), own_text = Block(128);
    std::string fallback = "Confirme a direção indicada.";
    decima::MissionTables mission{0, At(globals), At(globals) + 8, 0, 0, 100, 0, 200, 300, 0, 400};
    decima::MissionOrderTables orders{mission, At(globals) + 16, 500, 600, 700, 800, 900, {}, 0, 610, 810, 1200, 1300};
    mutable decima::MissionStep step;
    Fixture() {
        Put(globals, 0, At(system));
        Put(globals, 8, At(database));
        Put(globals, 16, 1u);
        Put(system, 0, mission.active);
        Put(system, 0x10, At(source));
        Put(source, 0x48, 2);
        Put(source, 0x4C, 2);
        Put(source, 0x50, At(missions));
        Put(missions, 0, At(first));
        Put(missions, 8, At(second));
        Mission(first, 0x14, kFirst, 2, tasks);
        Mission(second, 0, kOther, 1, other_task);
        Put(tasks, 0, At(action));
        Put(tasks, 8, At(next));
        Put(other_task, 0, At(offered));
        Action(action, kFirst);
        Action(next, kFirst);
        Action(offered, kOther);
        Put(resource, 0, orders.single_resource);
        Put(resource, 0x30, At(visibility));
        Put(resource, 0x38, At(progress));
        Put(resource, 0x48, At(text));
        Put(text, 0, mission.text);
        Put(text, 0x20, reinterpret_cast<Address>(fallback.data()));
        Put(text, 0x28, static_cast<std::uint16_t>(fallback.size()));
        const std::string current = "Recolha a carga.";
        Put(own_text, 8, static_cast<std::uint32_t>(current.size()));
        std::memcpy(own_text.data() + 16, current.data(), current.size());
        Put(action, 0x10, At(own_text) + 16);

        Put(database, 0, mission.database);
        Put(database, 0x10, At(contexts));
        Put(database, 0x1C, 8u);
        Put(contexts, 6 * 32, 1u);
        Put(contexts, 6 * 32 + 16, At(facts));
        Put(contexts, 6 * 32 + 24, 0xF20C0DFEu);
        Put(facts, 0x20, At(integers));
        Put(facts, 0x2C, 8u);
        Put(facts, 0x50, At(booleans));
        Put(facts, 0x5C, 8u);
        Put(visibility, 0, orders.boolean);
        Put(visibility, 0x10, 2u);
        Put(visibility, 0x28, std::uint8_t{1});
        Put(progress, 0, mission.integer);
        Put(progress, 0x10, 2u);
        Put(booleans, 5 * 24, 2u);
        Put(booleans, 5 * 24 + 16, std::uint8_t{1});
        Put(booleans, 5 * 24 + 20, 0xE1F46D0Du);
        Put(integers, 5 * 28, 2u);
        Put(integers, 5 * 28 + 24, 0xE1F46D0Du);
    }

    void Mission(Block& entry, std::uint16_t state, std::uint64_t key, int count, const Block& actions) {
        Put(entry, 0x20, std::uint16_t{1});  // in the menu's list
        Put(entry, 0x22, state);
        Put(entry, 0x28, key);
        Put(entry, 0x80, count);
        Put(entry, 0x84, count);
        Put(entry, 0x88, At(actions));
    }

    void Action(Block& todo, std::uint64_t key) {
        Put(todo, 0, orders.todo);
        Put(todo, 0x10, At(own_text) + 120);
        Put(todo, 0x30, key);
        Put(todo, 0x48, At(resource));
    }

    auto Read() const { return decima::ReadMissionOrders(orders, &step); }
    // The text of the menu's own line, or nothing.
    std::string Step() const {
        const auto rows = Read();
        Check((step.state == decima::StepState::Ready) == (!rows.empty() && rows.front().current), "ready means one row leads");
        for (std::size_t i = 1; i < rows.size(); ++i) Check(!rows[i].current, "only one row is the menu's");
        return !rows.empty() && rows.front().current ? rows.front().action : std::string{};
    }
};

// A fact of its own: a boolean or an integer with its authored value, and no live entry until Live is called.
struct Todo {
    Block task = Block(0x50), resource = Block(0x90), visibility = Block(0x30), progress = Block(0x30), text = Block(0x38);
    std::string words;
    Todo(Fixture& f, std::uint64_t key, std::string_view label, std::uint8_t visible, int state, unsigned id,
         Address table = 0, Address kind = 0) : words(label) {
        f.Action(task, key);
        if (table) Put(task, 0, table);
        Put(task, 0x48, At(resource));
        Put(resource, 0, kind ? kind : f.orders.single_resource);
        Put(resource, 0x30, At(visibility));
        Put(resource, 0x38, At(progress));
        Put(resource, 0x48, At(text));
        Put(visibility, 0, f.orders.boolean);
        Put(visibility, 0x10, id);
        Put(visibility, 0x28, visible);
        Put(progress, 0, f.mission.integer);
        Put(progress, 0x10, id + 1);
        Put(progress, 0x28, state);
        Put(text, 0, f.mission.text);
        Words(label);
    }
    void Words(std::string_view label) {
        words = label;
        Put(text, 0x20, reinterpret_cast<Address>(words.data()));
        Put(text, 0x28, static_cast<std::uint16_t>(words.size()));
    }
};

void Tasks(Block& mission, Block& array, std::initializer_list<const Block*> todos) {
    array.assign(todos.size() * sizeof(Address), 0);
    std::size_t at = 0;
    for (const auto* todo : todos) Put(array, at++ * sizeof(Address), At(*todo));
    Put(mission, 0x80, static_cast<int>(todos.size()));
    Put(mission, 0x84, static_cast<int>(todos.size()));
    Put(mission, 0x88, At(array));
}

// A mission's resource with the attributes the menu consults.
struct Kind {
    Block resource = Block(0x98), attributes = Block(0x38);
    Kind(Block& mission, int table, int bits = 0, int extended = 0, int number = 0) {
        Put(mission, 0x10, At(resource));
        Put(resource, 0x3C, number);
        Put(resource, 0x40, table ? At(attributes) : Address{0});
        Put(attributes, 0, static_cast<Address>(table));
        Put(attributes, 0x20, bits);
        Put(attributes, 0x32, static_cast<std::uint8_t>(extended));
    }
};

using State = decima::StepState;

// What the game's menu shows in a save whose long-term goal is empty: a free mission, with its own class of task.
void FreeMission() {
    Fixture f;
    constexpr std::uint64_t key = 0x800000031;
    Block array;
    Todo done(f, key, "First step.", 1, 2, 40, f.orders.free_todo, f.orders.free_resource);
    Todo now(f, key, "Second step.", 1, 0, 50, f.orders.free_todo, f.orders.free_resource);
    Todo later(f, key, "Third step.", 0, 0, 60, f.orders.free_todo, f.orders.free_resource);
    f.Mission(f.second, 0x14, key, 0, array);
    Tasks(f.second, array, {&done.task, &now.task, &later.task});
    Put(f.first, 0x22, std::uint16_t{0});
    Check(f.Step() == "Second step." && f.step.type == 8, "a free mission shows its first visible task that is still to do");
    Check(f.step.missions == 1 && f.step.tasks == 3 && f.step.pending == 1 && !f.step.unreadable && f.step.authored == 6,
          "the status counts what was seen, without any text");
    Check(decima::CurrentMission(f.orders) == key, "and its key, for the reader of its marks");
    std::uint64_t named = 0;
    decima::ReadMissionOrders(f.orders, nullptr, &named);
    Check(named == key, "the rows give the same key, from their own look");
    // The step advances, and the mission ends.
    Put(now.progress, 0x28, 1);
    Put(later.visibility, 0x28, std::uint8_t{1});
    Check(f.Step() == "Third step.", "a finished task gives way to the next one");
    Put(later.progress, 0x28, 3);
    Check(f.Read().empty() && f.step.state == State::Hidden, "with nothing left to do the line is empty, with its reason");
    Put(f.second, 0x22, std::uint16_t{0x15});
    Check(f.Read().empty() && f.step.state == State::None && !f.step.type, "an ended mission leaves no step");
    Check(!decima::CurrentMission(f.orders), "nor a key whose marks could be looked for");
    decima::ReadMissionOrders(f.orders, nullptr, &named);
    Check(!named, "and the rows give none");
    // With a main mission in progress the menu shows that one. The free mission is not listed beside it.
    Put(later.progress, 0x28, 0);
    Put(f.first, 0x22, std::uint16_t{0x14});
    Put(f.second, 0x22, std::uint16_t{0x14});
    const auto rows = f.Read();
    Check(rows.size() == 1 && rows[0].type == 1 && rows[0].current, "the menu prefers the main mission to a free one");
}

// The game answers a fact without a live entry with the value written in it.
void AuthoredFacts() {
    for (const bool whole : {false, true}) {
        Fixture f;
        Block array;
        Todo one(f, Fixture::kFirst, "Authored step.", 1, 0, 40);
        Tasks(f.first, array, {&one.task});
        if (whole) Put(f.contexts, 6 * 32 + 24, 0u);  // not even the context is there
        Check(f.Step() == "Authored step." && f.step.authored == 2, "a visible pending task by default is the menu's step");
        Put(one.visibility, 0x28, std::uint8_t{0});
        Check(f.Step().empty() && f.step.state == State::Hidden, "a task hidden by default stays hidden");
        Put(one.visibility, 0x28, std::uint8_t{1});
        Put(one.progress, 0x28, 1);
        Check(f.Step().empty(), "a task done by default stays hidden");
        Put(one.progress, 0x28, 7);
        Check(f.Step() == "Authored step.", "a state without a meaning counts as still to do, as in the game");
    }
    // Half loaded or freed: an unreadable store or fact is no answer, whatever the fact says by itself.
    const auto refuse = [](auto break_it, State state) {
        Fixture f;
        Block array;
        Todo one(f, Fixture::kFirst, "Authored step.", 1, 0, 40);
        Tasks(f.first, array, {&one.task});
        break_it(f, one);
        Check(f.Read().empty() && f.step.state == state, "no step from a broken store, with the reason");
    };
    refuse([](Fixture& f, Todo&) { Put(f.facts, 0x5C, 7u); }, State::Hidden);
    refuse([](Fixture& f, Todo&) { Put(f.facts, 0x20, UINTPTR_MAX - 8); }, State::Hidden);
    refuse([](Fixture&, Todo& t) { Put(t.visibility, 0, Address{1}); }, State::Hidden);
    refuse([](Fixture&, Todo& t) { Put(t.resource, 0x38, Address{0}); }, State::Hidden);
    refuse([](Fixture&, Todo& t) { Put(t.resource, 0, Address{1}); }, State::Hidden);
    refuse([](Fixture&, Todo& t) { Put(t.task, 0, Address{1}); }, State::Hidden);
    refuse([](Fixture& f, Todo&) { Put(f.contexts, 6 * 32 + 16, Address{8}); }, State::Hidden);
    refuse([](Fixture& f, Todo&) { Put(f.database, 0x1C, 7u); }, State::Store);
    refuse([](Fixture& f, Todo&) { Put(f.database, 0, Address{1}); }, State::Store);
    refuse([](Fixture& f, Todo&) { Put(f.system, 0, Address{1}); }, State::Store);
    refuse([](Fixture& f, Todo&) { Put(f.system, 0x10, Address{0}); }, State::Store);
    refuse([](Fixture& f, Todo&) { Put(f.source, 0x48, 100000); }, State::Store);
    refuse([](Fixture& f, Todo&) { Put(f.missions, 0, Address{16}); }, State::None);
    refuse([](Fixture& f, Todo&) { Put(f.first, 0x88, Address{16}); }, State::Hidden);
    refuse([](Fixture& f, Todo&) { Put(f.first, 0x80, -4); }, State::Hidden);
    // One mission that cannot be read does not take the others away.
    Fixture f;
    Put(f.missions, 8, Address{16});
    Check(!f.Step().empty() && f.step.unreadable == 1, "a freed neighbour is counted and passed over");
}

// The live entries are kept in the order of their home buckets: long chains, and chains that wrap around the end.
void LongChains() {
    constexpr unsigned kSlots = 128, kHome = 0xE1F46D0Du & (kSlots - 1);
    const auto fill = [](Block& map, unsigned from, unsigned count, std::uint32_t home) {
        for (unsigned i = 0; i < count; ++i) {
            const auto at = ((from + i) & (kSlots - 1)) * 28;
            Put(map, at, 0x1000u + i);
            Put(map, at + 24, 0x80000000u | home);
        }
    };
    const auto step = [&](unsigned before, std::uint32_t home, std::uint32_t stored, int live, int authored) {
        Fixture f;
        Block chain(kSlots * 28);
        fill(chain, kHome, before, home);
        if (home == kHome + 1) Put(chain, kHome * 28 + 24, 0x80000000u | kHome);  // one of its own home goes first
        const auto at = ((kHome + before) & (kSlots - 1)) * 28;
        Put(chain, at, 2u);
        Put(chain, at + 16, live);
        Put(chain, at + 24, stored);
        Put(f.progress, 0x28, authored);
        Put(f.facts, 0x20, At(chain));
        Put(f.facts, 0x28, before + 1);
        Put(f.facts, 0x2C, kSlots);
        f.Read();
        return f.step.pending;
    };
    // The authored value says the opposite each time, and an unreadable store would leave no task at all.
    Check(step(60, kHome, 0xE1F46D0Du, 0, 1) == 2, "a live entry is found behind a long chain");
    Check(step(60, kSlots - 1, 0xE1F46D0Du, 0, 1) == 2, "entries that wrapped around the end are passed over");
    Check(step(3, kHome, 0xE1F46D0Du, 1, 0) == 0, "and the live entry wins over the authored one");
    Check(step(3, kHome, 0u, 1, 0) == 2, "an empty place ends the search, and the authored value answers");
    Check(step(3, kHome + 1, 0xE1F46D0Du, 1, 0) == 2, "a later home ends it too");
}

void MenuChoice() {
    constexpr std::uint64_t main = 0x100000007, sub = 0x200000003;
    const auto choose = [&](std::uint64_t one, std::uint64_t two, auto arrange) {
        Fixture f;
        Block a, b;
        Todo first(f, one, "One", 1, 0, 40), second(f, two, "Two", 1, 0, 50);
        f.Mission(f.first, 0x14, one, 0, a);
        f.Mission(f.second, 0x14, two, 0, b);
        Tasks(f.first, a, {&first.task});
        Tasks(f.second, b, {&second.task});
        std::vector<Kind> kinds;
        kinds.reserve(2);
        arrange(f, kinds);
        const auto text = f.Step();
        return text.empty() ? std::string(1, static_cast<char>('0' + static_cast<int>(f.step.state))) : text;
    };
    const auto reason = [](State state) { return std::string(1, static_cast<char>('0' + static_cast<int>(state))); };
    using Kinds = std::vector<Kind>;
    Check(choose(sub, main, [](Fixture&, Kinds&) {}) == "Two", "main before sub");
    Check(choose(main, sub, [](Fixture& f, Kinds& k) { k.emplace_back(f.first, 1200); k.emplace_back(f.second, 1200, 1 << 23); }) == "One",
          "a marked sub mission still follows a plain main one");
    Check(choose(main, main + 1, [](Fixture& f, Kinds& k) { k.emplace_back(f.first, 1200, 1 << 24); k.emplace_back(f.second, 1200, 1 << 23); }) == "Two",
          "the attribute bits order missions of one kind");
    Check(choose(0x800000003, sub, [](Fixture&, Kinds&) {}) == "One", "a free mission goes before a plain sub one");
    Check(choose(0x800000003, sub, [](Fixture& f, Kinds& k) { k.emplace_back(f.second, 1300, 1 << 24); }) == "Two",
          "a marked sub mission goes before a free one");
    Check(choose(main, main + 1, [](Fixture& f, Kinds&) { Put(f.first, 0x38, 9.0); Put(f.second, 0x38, 2.5); }) == "Two", "then the time");
    Check(choose(main, main + 1, [](Fixture& f, Kinds& k) { k.emplace_back(f.first, 0, 0, 0, 8); k.emplace_back(f.second, 0, 0, 0, 3); }) == "Two",
          "then the number");
    Check(choose(main, main + 1, [](Fixture&, Kinds&) {}) == "One", "a tie keeps the first");
    for (const int extended : {1, 2, 3, 6, 7})
        Check(choose(main, sub, [&](Fixture& f, Kinds& k) { k.emplace_back(f.first, 1300, 0, extended); }) == "Two",
              "the menu passes over missions set apart by their extended type");
    for (const int extended : {0, 4, 5, 8})
        Check(choose(main, sub, [&](Fixture& f, Kinds& k) { k.emplace_back(f.first, 1300, 0, extended); }) == "One", "and keeps the others");
    Check(choose(main, sub, [](Fixture& f, Kinds& k) { k.emplace_back(f.first, 999); }) == "Two", "unknown attributes are never chosen");
    Check(choose(main, sub, [](Fixture& f, Kinds&) { Put(f.first, 0x24, 8u); }) == "Two", "nor a mission with the flag that hides it");
    for (const auto bits : {1u << 7, 1u << 25})
        Check(choose(main, sub, [&](Fixture& f, Kinds&) { Put(f.first, 0x24, bits); }) == reason(State::Aside),
              "a chosen mission outside the menu's list leaves the line empty");
    Check(choose(main, sub, [](Fixture& f, Kinds&) { Put(f.first, 0x20, std::uint16_t{4}); }) == reason(State::Aside), "with the reason");
    Check(choose(0x800000003, sub, [](Fixture& f, Kinds&) { Put(f.first, 0x20, std::uint16_t{4}); }) == "One", "a free one needs no list");
    Check(choose(main, sub, [](Fixture& f, Kinds&) { Put(f.first, 0x10, Address{16}); }) == "Two", "a freed resource is never chosen");
    Check(choose(0xC00000003, 0x700000004, [](Fixture&, Kinds&) {}) == reason(State::None), "other kinds never reach the line");
}

void Wording() {
    const auto read = [](std::string_view words) {
        Fixture f;
        Block array;
        Todo one(f, Fixture::kFirst, words, 1, 0, 40);
        Tasks(f.first, array, {&one.task});
        auto text = f.Step();
        if (text.empty()) Check(f.step.state == State::Text, "a step without usable words says so");
        return text;
    };
    Check(read("Leve a carga\naté o\r\n  próximo ponto.\n") == "Leve a carga até o próximo ponto.", "line breaks become one space");
    Check(read("Go to <color=#fff>the next</color> stop.") == "Go to the next stop.", "style tags are dropped, their words stay");
    Check(read(std::string(383, 'M')) == std::string(383, 'M'), "a long text arrives whole");
    Check(read(std::string(384, 'M')).empty() && read(std::string(65535, 'M')).empty(), "one beyond the limit is left out, never cut");
    for (const char* words : {"", " \n ", "Use {button}", "<icon>", "5 < 6", "a <b", "broken\xC3", "%s left"})
        Check(read(words).empty(), "no unresolved or broken text");
    // A task before the step that is of no known class could be the menu's own. Do not present the next one as such.
    Fixture f;
    Block array;
    Todo odd(f, Fixture::kFirst, "Odd", 1, 0, 40, 77), one(f, Fixture::kFirst, "Known", 1, 0, 50);
    Tasks(f.first, array, {&odd.task, &one.task});
    const auto rows = f.Read();
    Check(rows.size() == 1 && !rows[0].current && f.step.state == State::Task, "an unknown task ahead leaves the step in doubt");
    Tasks(f.first, array, {&one.task, &odd.task});
    Check(f.Step() == "Known" && f.step.unreadable == 1, "one behind the step does not");
}
// The reader runs on the thread that shows the frames, four times a second while he reads his wrist. Each call into the system
// costs about as much as the rest of a task, so the fields of one object share a call.
void Cost() {
    constexpr int kTasks = 24;
    Fixture f;
    Block array;
    std::vector<std::unique_ptr<Todo>> todos;
    std::vector<const Block*> tasks;
    for (int i = 0; i < kTasks; ++i) {
        todos.push_back(std::make_unique<Todo>(f, Fixture::kFirst, "Step", std::uint8_t{1}, 0, 40u + 2 * i));
        tasks.push_back(&todos.back()->task);
    }
    array.assign(kTasks * sizeof(Address), 0);
    for (int i = 0; i < kTasks; ++i) Put(array, i * sizeof(Address), At(*tasks[i]));
    Put(f.first, 0x80, kTasks);
    Put(f.first, 0x84, kTasks);
    Put(f.first, 0x88, At(array));
    Check(!f.Step().empty() && f.step.pending == kTasks, "every task is read");
    std::fprintf(stderr, "calls for each task in a look: %.1f\n", f.step.reads / (2.0 * kTasks));
    Check(f.step.reads > 2 * kTasks && f.step.reads < 2 * kTasks * 17, "the fields of one object share a call into the system");

    // An object that ends with its page, with nothing readable behind it, is still read.
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    const std::size_t page = system.dwPageSize;
    auto* pages = static_cast<char*>(VirtualAlloc(nullptr, 2 * page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    DWORD before = 0;
    Check(pages && VirtualProtect(pages + page, page, PAGE_NOACCESS, &before), "memory for the test");
    auto* edge = pages + page - todos[0]->task.size();
    std::memcpy(edge, todos[0]->task.data(), todos[0]->task.size());
    Put(array, 0, reinterpret_cast<Address>(edge));
    f.Read();
    Check(f.step.pending == kTasks && !f.step.unreadable, "a task at the end of its page");
    // And one that goes on into memory that is gone is no task.
    Put(array, 0, reinterpret_cast<Address>(edge + 0x20));
    f.Read();
    Check(f.step.pending == kTasks - 1 && f.step.unreadable == 1, "a task cut by the end of its memory");
    VirtualFree(pages, 0, MEM_RELEASE);
    f.Read();
    Check(f.step.pending == kTasks - 1 && f.step.unreadable == 1, "a task whose memory was returned");
}
}  // namespace

int main() {
    Cost();
    Fixture f;
    const auto visible = f.Read();
    Check(visible.size() == 1 && visible.front().action == "Recolha a carga. · Confirme a direção indicada." &&
          visible.front().destination.empty(), "group revealed actions by their live order and omit unknown destinations");
    Put(f.booleans, 5 * 24 + 16, std::uint8_t{0});
    Check(f.Read().empty(), "a hidden current fact must defeat a cached action and a true authored default");
    Put(f.booleans, 5 * 24 + 16, std::uint8_t{1});
    Put(f.integers, 5 * 28 + 16, 2);
    Check(f.Read().empty(), "the native pending state must not retain a completed action");
    Put(f.integers, 5 * 28 + 16, 0);
    Put(f.second, 0x22, std::uint16_t{0x14});
    const auto both = f.Read();
    Check(both.size() == 2, "a newly active order can show the same wording under its own key");
    Check(both.size() == 2 && both[0].type == 1 && both[1].type == 2, "the main order comes first and every row carries its order type");
    Put(f.first, 0x22, std::uint16_t{0});
    Check(f.Read().size() == 1, "a cancelled order drops without waiting for its text object to be freed");
    Put(f.offered, 0x30, Fixture::kFirst);
    Check(f.Read().empty(), "an orphaned action cannot lend its text to a different order");
    Put(f.offered, 0x30, Fixture::kOther);
    Put(f.booleans, 5 * 24 + 20, 0u);
    Check(f.Read().size() == 1, "without a live entry the authored value answers, as in the game");
    Put(f.visibility, 0x28, std::uint8_t{0});
    Check(f.Read().empty(), "and a task hidden by its authored value stays hidden");
    Put(f.visibility, 0x28, std::uint8_t{1});

    f.orders.dynamic_todos[0] = 1000;
    f.orders.delivery_todo = 1100;
    Put(f.offered, 0, f.orders.dynamic_todos[0]);
    Put(f.offered, 0x10, At(f.own_text) + 16);
    Put(f.offered, 0x48, At(f.progress));
    Check(f.Read().size() == 1, "persistent dynamic tasks use their pending state fact and cached localized text");
    Put(f.integers, 5 * 28 + 16, 3);
    Check(f.Read().empty(), "a hidden dynamic state must suppress formatted text still in memory");
    Put(f.offered, 0, f.orders.delivery_todo);
    Put(f.offered, 0x48, Address{0});
    Check(f.Read().size() == 1, "transient delivery reads its own published pending state");
    Put(f.offered, 0x10, At(f.own_text) + 120);
    Check(f.Read().empty(), "an empty dynamic cache has no verified fallback");

    Fixture many;
    Block third(0xA0), fourth(0xA0), tail(0x50), last(0x50), tail_array(8), last_array(8);
    constexpr std::uint64_t third_key = 0x300000020, fourth_key = 0x400000020;
    many.Mission(third, 0x14, third_key, 1, tail_array);
    many.Mission(fourth, 0x14, fourth_key, 1, last_array);
    many.Action(tail, third_key);
    many.Action(last, fourth_key);
    Put(tail_array, 0, At(tail));
    Put(last_array, 0, At(last));
    Put(many.second, 0x22, std::uint16_t{0x14});
    many.missions.resize(4 * sizeof(Address));
    Put(many.missions, 2 * sizeof(Address), At(third));
    Put(many.missions, 3 * sizeof(Address), At(fourth));
    Put(many.source, 0x48, 4);
    Put(many.source, 0x4C, 4);
    Put(many.source, 0x50, At(many.missions));
    auto accepted = many.Read();
    core::OrderPages pages;
    Check(accepted.size() == 4 && pages.Rows(accepted).size() == 3, "native samples populate all three places on page one");
    pages.Follow(accepted.size(), 1);
    Check(pages.first() == 3 && pages.Rows(accepted).size() == 1, "the fourth verified row opens a usable second page");
    Put(fourth, 0x22, std::uint16_t{0});
    accepted = many.Read();
    pages.Follow(accepted.size(), 0);
    Check(pages.first() == 0 && pages.Rows(accepted).size() == 3, "retiring the fourth order clamps the page to the live list");

    FreeMission();
    AuthoredFacts();
    LongChains();
    MenuChoice();
    Wording();
}
