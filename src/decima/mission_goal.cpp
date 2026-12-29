#include "decima/mission_goal.h"

#include <windows.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <nmmintrin.h>
#include <utility>

#include "decima/game_text.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
using Id = std::array<std::uint64_t, 2>;

// One look at the orders asks for thousands of small fields, and each safe read is a call into the system. While a look lasts,
// a field comes from its whole block. A block never crosses a page, so it can be read whenever the field can. Every look starts
// without any block: what the game changed between two looks is seen.
class Look {
public:
    Look() : before_(current) { current = this; }
    ~Look() { current = before_; }
    Look(const Look&) = delete;
    Look& operator=(const Look&) = delete;
    std::uint32_t reads() const { return reads_; }

    static bool Copy(Address at, void* out, std::size_t size) noexcept {
        if (!current || size > kBlock || (at & (kBlock - 1)) + size > kBlock) {
            if (current) ++current->reads_;
            return ReadMemory(at, out, size);
        }
        const auto start = at & ~Address{kBlock - 1};
        auto& block = current->blocks_[start / kBlock % kBlocks];
        if (block.start != start || !start) {
            ++current->reads_;
            block.start = 0;
            if (!start || !ReadMemory(start, block.bytes.data(), kBlock)) return false;
            block.start = start;
        }
        std::memcpy(out, block.bytes.data() + (at - start), size);
        return true;
    }

private:
    static constexpr std::size_t kBlock = 256, kBlocks = 64;
    struct Block {
        Address start = 0;
        std::array<std::byte, kBlock> bytes;
    };
    static inline thread_local Look* current = nullptr;
    Look* before_;
    std::uint32_t reads_ = 0;
    std::array<Block, kBlocks> blocks_;
};

bool Read(Address at, std::size_t offset, auto& value) noexcept {
    return at && offset <= UINTPTR_MAX - at && Look::Copy(at + offset, &value, sizeof value);
}

Address Object(Address at, std::size_t offset, Address table) noexcept {
    Address object{}, actual{};
    if (!table || !Read(at, offset, object) || !Read(object, 0, actual) || actual != table) return 0;
    return object;
}

// Same raw CRC32C over the UUID as the map, seeded with zero. No final complement.
std::uint32_t Hash(const Id& id) noexcept {
    return static_cast<std::uint32_t>(_mm_crc32_u64(_mm_crc32_u64(0, id[0]), id[1]));
}

struct Slots {
    Address data;
    std::uint32_t count, capacity;
};

enum class Found { Value, Absent, Unreadable };

// The context, integer and boolean maps keep their values at +16.
// Each chain is kept in the order of its home buckets, as the game's own search relies on: one that wrapped around the end is
// passed over, and a later home ends the search. A hash alone is never an identity.
template<class Value>
Found Lookup(Address owner, std::size_t offset, const Id& key, Value& value) noexcept {
    constexpr std::size_t stride = sizeof(Value) == 8 ? 32 : sizeof(Value) == 4 ? 28 : 24;
    constexpr std::size_t hash_offset = sizeof(Value) == 1 ? 20 : 24;
    constexpr std::uint32_t kLongest = 1024;
    Slots entries{};
    if (key == Id{} || !Read(owner, offset, entries)) return Found::Unreadable;
    if (!entries.data && !entries.count && !entries.capacity) return Found::Absent;  // a map that never held anything
    if (!entries.data || !std::has_single_bit(entries.capacity) || entries.capacity > (1u << 22) ||
        entries.count > entries.capacity) return Found::Unreadable;
    const auto hash = Hash(key) | 0x80000000u;
    const auto mask = entries.capacity - 1, home = hash & mask;
    bool wrapped = true;
    for (std::uint32_t i = 0; i < entries.capacity; ++i) {
        std::array<std::byte, stride> item{};
        if (i == kLongest || !Read(entries.data, std::size_t{(home + i) & mask} * stride, item)) return Found::Unreadable;
        std::uint32_t stored{};
        std::memcpy(&stored, item.data() + hash_offset, sizeof stored);
        if (!stored) return Found::Absent;
        if ((stored & mask) > home) {
            if (wrapped) continue;
            return Found::Absent;
        }
        wrapped = false;
        if (stored == hash && !std::memcmp(item.data(), key.data(), sizeof key)) {
            std::memcpy(&value, item.data() + 16, sizeof value);
            return Found::Value;
        }
    }
    return Found::Absent;
}

// A fact as the game answers it: the live entry of the context, or the value written in the fact itself when there is none.
// A context without a live entry has no facts of its own. A broken link is no answer at all.
template<class Value>
Found Fact(Address context, std::size_t offset, Address fact, Value& value) noexcept {
    Id key{};
    if (!Read(fact, 0x10, key)) return Found::Unreadable;
    const auto found = context ? Lookup(context, offset, key, value) : Found::Absent;
    if (found != Found::Absent) return found;
    return Read(fact, 0x28, value) ? Found::Absent : Found::Unreadable;
}

// The facts of one context, null when the database holds none for it yet.
bool Context(Address database, Address name, Address& context) noexcept {
    Id id{};
    context = 0;
    if (!database || !Read(name, 0, id)) return false;
    const auto found = Lookup(database, 0x10, id, context);
    return found != Found::Unreadable;
}

struct Selection {
    Address system{}, active{}, database{}, goals{}, fact{}, context{};
    std::uint32_t hash{};
    bool operator==(const Selection&) const = default;
};

GoalState Selected(const MissionTables& tables, Selection& selection) noexcept {
    selection.system = Object(tables.system_slot, 0, tables.system);
    selection.active = Object(tables.active_slot, 0, tables.active);
    selection.goals = Object(selection.system, 0x20, tables.goals);
    selection.fact = Object(selection.goals, 0x40, tables.integer);
    if (!selection.active || !selection.fact) return GoalState::System;
    selection.database = Object(tables.database_slot, 0, tables.database);
    if (!Context(selection.database, tables.context, selection.context) ||
        Fact(selection.context, 0x20, selection.fact, selection.hash) == Found::Unreadable) return GoalState::Database;
    return selection.hash ? GoalState::Ready : GoalState::Missing;
}

Address GoalResource(const MissionTables& tables, const Selection& selection) noexcept {
    struct List {
        std::int32_t count, reserved;
        Address data;
    } list{};
    std::array<Address, 256> candidates{};
    if (!Read(selection.goals, 0x20, list) || list.count < 1 || list.count > static_cast<int>(candidates.size()) ||
        !ReadMemory(list.data, candidates.data(), static_cast<unsigned>(list.count) * sizeof(Address))) return 0;
    Address match{};
    for (int i = 0; i < list.count; ++i) {
        struct Entry {
            Address table, header;
            Id id;
        } entry{};
        const auto resource = candidates[i];
        if (!ReadMemory(resource, entry) || entry.table != tables.goal || entry.id == Id{}) return 0;
        if (Hash(entry.id) == selection.hash) {
            if (match) return 0;  // ambiguous hash
            match = resource;
        }
    }
    return match;
}

bool Localized(const MissionTables& tables, Address resource, std::uint32_t hash, MissionGoal& goal) noexcept {
    Id id{};
    const auto text = Object(resource, 0x20, tables.text);
    Address bytes{};
    std::uint16_t count{};
    if (!Read(resource, 0x10, id) || Hash(id) != hash || !Read(text, 0x20, bytes) || !Read(text, 0x28, count) ||
        !count || count >= goal.bytes.size() || !ReadMemory(bytes, goal.bytes.data(), count)) return false;
    return PlainText({goal.bytes.data(), Words(goal.bytes.data(), count)});
}

struct MissionList {
    std::int32_t count, capacity;
    Address data;
};

bool List(Address owner, std::size_t offset, int limit, MissionList& list) noexcept {
    return Read(owner, offset, list) && list.count >= 0 && list.count <= limit && list.capacity >= list.count &&
           (!list.count || list.data);
}

std::string ActionText(Address task, Address resource, const MissionOrderTables& tables) {
    Address bytes{};
    std::uint32_t count{};
    if (!Read(task, 0x10, bytes) || bytes < 8 || !Read(bytes - 8, 0, count)) return {};
    if (!count) {
        const auto text = Object(resource, 0x48, tables.mission.text);
        std::uint16_t size{};
        if (!Read(text, 0x20, bytes) || !Read(text, 0x28, size)) return {};
        count = size;
    }
    std::array<char, 384> text{};
    if (!count || count >= text.size() || !Look::Copy(bytes, text.data(), count)) return {};
    const auto kept = Words(text.data(), count);
    return PlainText({text.data(), kept}) ? std::string(text.data(), kept) : std::string{};
}

enum class Task { Hidden, Pending, Unreadable };

// Whether a task is visible and still to do, as its own two methods answer.
Task Progress(Address task, std::uint64_t key, Address facts, const MissionOrderTables& tables, Address& resource,
              MissionStep& step) noexcept {
    Address table{}, resource_table{};
    std::uint64_t owner{};
    resource = 0;
    if (!Read(task, 0, table) || !table || !Read(task, 0x30, owner) || owner != key) return Task::Unreadable;
    std::int32_t state{};
    // Only one, two and three mean anything to the game: another number is still to do.
    const auto pending = [&] { return state >= 1 && state <= 3 ? Task::Hidden : Task::Pending; };
    if (table == tables.delivery_todo)  // publishes its state itself
        return Read(task, 0x48, state) ? pending() : Task::Unreadable;
    const auto answer = [&](std::size_t map, Address fact, auto& value) {
        const auto found = fact ? Fact(facts, map, fact, value) : Found::Unreadable;
        step.authored += found == Found::Absent;
        return found != Found::Unreadable;
    };
    if (std::ranges::find(tables.dynamic_todos, table) != tables.dynamic_todos.end())
        return answer(0x20, Object(task, 0x48, tables.mission.integer), state) ? pending() : Task::Unreadable;
    if ((table != tables.todo && table != tables.persistent_todo && table != tables.free_todo) ||
        !Read(task, 0x48, resource) || !Read(resource, 0, resource_table) ||
        (resource_table != tables.single_resource && resource_table != tables.multi_resource &&
         resource_table != tables.free_resource)) return Task::Unreadable;
    std::uint8_t visible{};
    if (!answer(0x50, Object(resource, 0x30, tables.boolean), visible) ||
        !answer(0x20, Object(resource, 0x38, tables.mission.integer), state)) return Task::Unreadable;
    return visible ? pending() : Task::Hidden;
}

struct OrderHeader {
    std::uint16_t extension, state;
    std::uint32_t flags;
    std::uint64_t key;
};

// The menu's own preference among the missions in progress. Lower comes first.
struct Rank {
    std::uint32_t group = UINT32_MAX;
    double place = 0;
    std::uint32_t number = 0;
    bool operator<(const Rank& other) const {
        if (group != other.group) return group < other.group;
        return place < other.place || (place == other.place && number < other.number);
    }
};

// Null when the menu never chooses this mission for its line: set apart by its flags, by the extended type of its attributes, or
// by attributes of a type that is not known here.
std::optional<Rank> MenuRank(Address mission, const OrderHeader& header, const MissionOrderTables& tables, bool& known) noexcept {
    Address resource{}, attributes{}, table{};
    std::uint32_t bits = 0;
    Rank rank;
    known = Read(mission, 0x10, resource) && Read(mission, 0x38, rank.place) &&
            (!resource || (Read(resource, 0x40, attributes) && Read(resource, 0x3C, rank.number)));
    if (known && attributes) {
        std::uint8_t extended = 0;
        known = Read(attributes, 0, table) && table && Read(attributes, 0x20, bits) &&
                (table == tables.attributes || (table == tables.extended_attributes && Read(attributes, 0x32, extended)));
        if ((extended >= 1 && extended <= 3) || extended == 6 || extended == 7) return {};
    }
    if (!known || header.flags >> 3 & 1) return {};
    const bool first = bits >> 23 & 1, second = bits >> 24 & 1;
    switch (header.key >> 32 & 0x3F) {
        case 1: rank.group = first ? 1 : second ? 2 : 3; break;
        case 2: rank.group = first ? 4 : second ? 5 : 7; break;
        case 8: rank.group = 6; break;
        default: rank.group = 8;
    }
    return rank;
}

struct OrderRecord {
    std::uint64_t key;
    core::WristOrder row;
    bool operator==(const OrderRecord&) const = default;
};

struct Orders {
    std::vector<OrderRecord> rows;
    MissionStep step;
    bool operator==(const Orders&) const = default;
};

Orders OrderRecords(const MissionOrderTables& tables) {
    constexpr std::uint8_t kFree = 8;
    Orders result;
    auto& step = result.step;
    step.state = StepState::Store;
    const auto active = Object(tables.mission.active_slot, 0, tables.mission.active);
    const auto database = Object(tables.mission.database_slot, 0, tables.mission.database);
    Address source{}, facts{};
    MissionList records{};
    if (!Read(active, 0x10, source) || !Context(database, tables.context, facts) ||
        !List(source, 0x48, 4096, records)) return result;
    std::vector<Address> entries(records.count);
    if (records.count && !Look::Copy(records.data, entries.data(), entries.size() * sizeof(Address))) return result;
    Rank best;
    bool chosen = false, in_menu = false, sure = false, worded = false;
    std::uint64_t current = 0;
    for (const auto entry : entries) {
        OrderHeader header{};
        if (!Read(entry, 0x20, header)) {
            ++step.unreadable;
            continue;
        }
        const auto key = header.key, type = key >> 32 & 0x3F;
        // The native in-progress predicate tests 0x14. These are the main, sub, standard and free missions.
        const bool listed = (type >= 1 && type <= 4) || type == kFree || (type >= 17 && type <= 19);
        if (header.state != 0x14 || !listed || !(key & 0x1FFFFFFF) ||
            std::ranges::find(result.rows, key, &OrderRecord::key) != result.rows.end()) continue;
        ++step.missions;
        MissionList tasks{};
        std::vector<Address> todos;
        if (List(entry, 0x80, 256, tasks)) todos.resize(tasks.count);
        if (todos.empty() || !Look::Copy(tasks.data, todos.data(), todos.size() * sizeof(Address))) {
            step.unreadable += tasks.count != 0;
            continue;
        }
        OrderRecord order{key, {}};
        order.row.type = static_cast<std::uint8_t>(type);
        bool pending = false, first_text = false, doubt = false;
        for (const auto task : todos) {
            ++step.tasks;
            Address resource{};
            const auto progress = Progress(task, key, facts, tables, resource, step);
            step.unreadable += progress == Task::Unreadable;
            doubt |= progress == Task::Unreadable && !pending;
            if (progress != Task::Pending) continue;
            ++step.pending;
            const auto action = ActionText(task, resource, tables);
            if (!pending) first_text = !action.empty();
            pending = true;
            if (action.empty()) continue;
            if (!order.row.action.empty()) order.row.action += " · ";
            order.row.action += action;
        }
        bool known = false;
        const auto rank = MenuRank(entry, header, tables, known);
        step.unreadable += !known;
        if (rank && pending && (!chosen || *rank < best)) {
            chosen = true;
            best = *rank;
            current = key;
            step.type = order.row.type;
            sure = !doubt;
            worded = first_text;
            // After choosing, the menu still leaves the line empty for a mission outside its list, unless it is a free one.
            in_menu = type == kFree || (!(header.flags >> 25 & 1) && !(header.flags >> 7 & 1) && (header.extension & 3));
        }
        if (!order.row.action.empty()) result.rows.push_back(std::move(order));
    }
    step.state = !step.missions ? StepState::None : !chosen ? StepState::Hidden : !in_menu ? StepState::Aside
               : !sure ? StepState::Task : !worded ? StepState::Text : StepState::Ready;
    if (step.state == StepState::Ready)
        for (auto& order : result.rows) order.row.current = order.key == current;
    // Free missions have no list on the wrist: only the one in the menu's line is shown.
    std::erase_if(result.rows, [](const OrderRecord& order) { return order.row.type == kFree && !order.row.current; });
    // The menu's mission leads, then the main one; the others keep the order of their keys.
    std::sort(result.rows.begin(), result.rows.end(), [](const auto& a, const auto& b) {
        const auto place = [](const OrderRecord& order) { return order.row.current ? 0 : order.row.type == 1 ? 1 : 2; };
        return place(a) != place(b) ? place(a) < place(b) : a.key < b.key;
    });
    return result;
}

}  // namespace

std::optional<MissionTables> ResolveMissionTables() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (!base) return {};
    const MissionTables tables{base + 0x623EB20, base + 0x623EB30, base + 0x62473C8, base + 0x32A1FF8,
                               base + 0x329BF90, base + 0x32A1F88, base + 0x32A0DA0, base + 0x33FB888,
                               base + 0x33FBB58, base + 0x32A0DF0, base + 0x3455CC0};
    if (!IsPrimaryTable(tables.system, base + 0x4393910, 0x1A0) ||
        !IsPrimaryTable(tables.active, base + 0x43957C0, 0x98) ||
        !IsPrimaryTable(tables.goals, base + 0x43961C0, 0x50) ||
        !IsPrimaryTable(tables.integer, base + 0x4506E30, 0x30) ||
        !IsPrimaryTable(tables.database, base + 0x4506C20, 0x140) ||
        !IsPrimaryTable(tables.goal, base + 0x4395AF0, 0x28) ||
        !IsPrimaryTable(tables.text, base + 0x6063E80, 0x38)) return {};
    return tables;
}

MissionGoal ReadMissionGoal(const MissionTables& tables) noexcept {
    Selection first{}, again{};
    const auto state = Selected(tables, first);
    if (state != GoalState::Ready) return {state};
    const auto resource = GoalResource(tables, first);
    if (!resource) return {GoalState::Resource};
    MissionGoal goal{GoalState::Ready}, check{GoalState::Ready};
    if (!Localized(tables, resource, first.hash, goal)) return {GoalState::Translation};
    // Readers never take the game's locks. Drop a sample that changed across the two observations.
    if (Selected(tables, again) != GoalState::Ready || first != again || GoalResource(tables, again) != resource ||
        !Localized(tables, resource, again.hash, check) || goal != check) return {GoalState::Changed};
    return goal;
}

std::optional<MissionOrderTables> ResolveMissionOrderTables() noexcept {
    const auto mission = ResolveMissionTables();
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (!mission || !base) return {};
    const MissionOrderTables tables{*mission, base + 0x33FC0A8, base + 0x312C500, base + 0x32AF3B0, base + 0x32AF100,
                                    base + 0x32AEE80, base + 0x32AEE00,
                                    {base + 0x32AF2A8, base + 0x32AF528, base + 0x32AF658}, base + 0x32AEF88,
                                    base + 0x32AEA98, base + 0x32AF228, base + 0x32A0978, base + 0x329BE28};
    if (!IsPrimaryTable(tables.boolean, base + 0x4507300, 0x30) ||
        !IsPrimaryTable(tables.free_resource, base + 0x43A19F0, 0x90) ||
        !IsPrimaryTable(tables.attributes, base + 0x4391A70, 0x28) ||
        !IsPrimaryTable(tables.extended_attributes, base + 0x4394620, 0x38) ||
        !IsPrimaryTable(tables.single_resource, base + 0x43A1890, 0x90) ||
        !IsPrimaryTable(tables.multi_resource, base + 0x43A1EC0, 0x80)) return {};
    for (const auto todo : {tables.todo, tables.persistent_todo, tables.free_todo}) {
        Address text{}, visible{}, state{}, fallback{};
        if (!Read(todo, 0x10, text) || text != base + 0x143D9F0 ||
            !Read(todo, 0x30, visible) || visible != base + 0x143E0F0 ||
            !Read(todo, 0x48, state) || state != base + 0x143E120 ||
            !Read(todo, 0xF8, fallback) || fallback != base + 0x143E050) return {};
    }
    const auto has_dynamic_slots = [base](Address todo, Address state_method) {
        Address text{}, visible{}, state{};
        return Read(todo, 0x10, text) && text == base + 0x143D9F0 &&
               Read(todo, 0x30, visible) && visible == base + 0x143E9A0 &&
               Read(todo, 0x48, state) && state == base + state_method;
    };
    for (const auto todo : tables.dynamic_todos) if (!has_dynamic_slots(todo, 0x143EA10)) return {};
    if (!has_dynamic_slots(tables.delivery_todo, 0x143AEA0)) return {};
    return tables;
}

std::vector<core::WristOrder> ReadMissionOrders(const MissionOrderTables& tables, MissionStep* step, std::uint64_t* mission) {
    std::uint32_t reads = 0;
    const auto look = [&] {
        const Look blocks;
        auto records = OrderRecords(tables);
        reads += blocks.reads();
        return records;
    };
    auto first = look();
    // Readers never take the game's locks. Drop a sample that changed across the two observations.
    if (first != look()) first = {{}, {StepState::Changed}};
    first.step.reads = reads;
    if (step) *step = first.step;
    if (mission) *mission = !first.rows.empty() && first.rows.front().row.current ? first.rows.front().key : 0;
    std::vector<core::WristOrder> rows;
    rows.reserve(first.rows.size());
    for (auto& order : first.rows) rows.push_back(std::move(order.row));
    return rows;
}

std::uint64_t CurrentMission(const MissionOrderTables& tables) {
    const auto look = [&]() -> std::uint64_t {
        const Look blocks;
        const auto records = OrderRecords(tables);
        return !records.rows.empty() && records.rows.front().row.current ? records.rows.front().key : 0;
    };
    const auto first = look();
    return first == look() ? first : 0;
}

}  // namespace decima
