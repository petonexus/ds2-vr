#include "decima/sign_list.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>

#include "decima/memory.h"
#include "decima/piece_facts.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kManagerRef = 0x0F, kListsRef = 0x2B;  // of the function that fills: two loads of 7 bytes, mov rax, [rip + n]
constexpr Address kInterface = 0x623EBF8;
constexpr std::size_t kWorldCount = 0xA8;  // of the manager

// Of the interface's object, the list of signs.
constexpr std::size_t kObject = 0x58, kSigns = 0xFE98, kCount = kSigns + 3, kFlags = kSigns + 4, kRows = kSigns + 8;
constexpr std::uint8_t kOpen = 1;
struct Row {
    std::uint8_t category, type, answer;
    std::byte middle[0x15];
    std::int32_t commands, room;
    Address list;
};
static_assert(sizeof(Row) == 0x28 && offsetof(Row, commands) == 0x18 && offsetof(Row, list) == 0x20);
struct Command {
    std::uint8_t kind, shown, enabled, requested;
};
constexpr std::uint8_t kPutDown = 0x0E, kMay = 0x12;
constexpr std::uint8_t kFirstCategory = 31, kLastCategory = 35;  // EDSUICrossSelectorCategory: symbols, places, fun, talk, calls for help

// Names: DSUISignboardIconInfo, one for each sign and owner.
constexpr std::size_t kIcons = 0xD0, kSignIcons = 0xB8, kInfoCount = 0x20, kInfos = 0x28;
constexpr std::size_t kInfoType = 0x20, kInfoOwner = 0x21, kInfoName = 0x48;
constexpr std::int32_t kMostInfos = 512;
constexpr std::uint8_t kAnyOwner = 0, kHisOwn = 1;

Address Pointer(Address at) noexcept {
    Address value = 0;
    return at && ReadMemory(at, value) ? value : 0;
}
// The pointer that this object has there, and none for no object.
Address Next(Address object, std::size_t offset) noexcept { return object ? Pointer(object + offset) : 0; }

Address Loaded(Address code) noexcept {
    std::array<std::uint8_t, 3> load;
    std::int32_t to = 0;
    if (!ReadMemory(code, load) || load != std::array<std::uint8_t, 3>{0x48, 0x8B, 0x05} || !ReadMemory(code + 3, to)) return 0;
    return code + 7 + to;
}

Address Interface(const SignTables& tables) noexcept { return Next(Pointer(tables.lists), kObject); }

core::SignRefusal RefusalOf(std::uint8_t answer) noexcept {
    using enum core::SignRefusal;
    switch (answer) {
        case kMay: return None;
        case 0: case 5: return TooClose;  // half a metre to any sign, five metres between two calls for help
        case 3: return NoPlace;           // the ground, or a structure that is too near
        case 7: return TooMany;           // of this sign, or ten calls for help
        case 9: return OnlineOnly;
        default: return NotNow;
    }
}

// The row's command that puts the sign down, and where it is.
Address CommandOf(const Row& row, Command& command) noexcept {
    if (row.commands < 1 || row.commands > 8 || !row.list) return 0;
    for (std::int32_t i = 0; i < row.commands; ++i) {
        const auto at = row.list + static_cast<Address>(i) * sizeof(Command);
        if (!ReadMemory(at, command)) return 0;
        if (command.kind == kPutDown) return at;
    }
    return 0;
}

std::optional<Row> RowOf(const SignTables& tables, std::uint8_t type) noexcept {
    const auto lists = Interface(tables);
    std::uint8_t count = 0;
    if (!lists || !ReadMemory(lists + kCount, count) || count > core::SignList::kMost) return {};
    for (unsigned i = 0; i < count; ++i) {
        Row row;
        if (!ReadMemory(lists + kRows + i * sizeof(Row), row)) return {};
        if (row.type == type) return row;
    }
    return {};
}

void ReadNames(const SignTables& tables, core::SignList& signs) noexcept {
    const auto icons = Next(Next(Pointer(tables.interface), kIcons), kSignIcons);
    const auto infos = Next(icons, kInfos);
    std::int32_t count = 0;
    if (!tables.text || !infos || !ReadMemory(icons + kInfoCount, count) || count < 1 || count > kMostInfos) return;
    std::array<bool, core::SignList::kMost> own{};
    for (std::int32_t i = 0; i < count; ++i) {
        const auto info = Pointer(infos + static_cast<Address>(i) * sizeof(Address));
        std::uint8_t type = 0, owner = 0;
        if (!info || !ReadMemory(info + kInfoType, type) || !ReadMemory(info + kInfoOwner, owner) || (owner != kAnyOwner && owner != kHisOwn)) continue;
        for (unsigned k = 0; k < signs.count; ++k) {
            auto& sign = signs.rows[k];
            if (sign.type != type || own[k]) continue;
            std::array<char, 64> text{};
            ReadText(Pointer(info + kInfoName), tables.text, text);
            if (!text[0]) continue;
            auto size = std::min(std::strlen(text.data()), sign.name.size() - 1);
            while (size && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) --size;  // never half a letter at the end
            sign.name = {};
            std::copy_n(text.begin(), size, sign.name.begin());
            own[k] = owner == kHisOwn;
        }
    }
}

bool Ask(Address at) noexcept {
    __try {
        return _InterlockedCompareExchange8(reinterpret_cast<volatile char*>(at), 1, 0) == 0;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

}  // namespace

std::optional<SignTables> ResolveSigns(const void* fill) noexcept {
    const auto code = reinterpret_cast<Address>(fill);
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (!code || !base) return {};
    const SignTables tables{Loaded(code + kManagerRef), Loaded(code + kListsRef), base + kInterface, ResolvePieceText()};
    return tables.manager && tables.lists ? std::optional(tables) : std::nullopt;
}

bool SignsAreOurs(const void* manager, const SignTables& tables) noexcept {
    const auto lists = Interface(tables);
    std::uint8_t flags = 0;
    return manager && Pointer(tables.manager) == reinterpret_cast<Address>(manager) && lists && ReadMemory(lists + kFlags, flags) &&
           !(flags & kOpen);
}

std::optional<core::SignList> ReadSigns(const SignTables& tables) noexcept {
    const auto lists = Interface(tables);
    std::uint8_t count = 0;
    if (!lists || !ReadMemory(lists + kCount, count) || count > core::SignList::kMost) return {};
    core::SignList signs;
    for (unsigned i = 0; i < count; ++i) {
        Row row;
        Command command{};
        if (!ReadMemory(lists + kRows + i * sizeof(Row), row) || row.category < kFirstCategory || row.category > kLastCategory ||
            row.type > core::Sign::kLast || !CommandOf(row, command)) return {};
        auto& sign = signs.rows[signs.count++];
        sign.type = row.type;
        sign.group = static_cast<core::SignGroup>(row.category - kFirstCategory + static_cast<int>(core::SignGroup::Symbols));
        sign.refusal = command.shown && command.enabled ? RefusalOf(row.answer)
                       : row.answer == kMay            ? core::SignRefusal::NotNow
                                                       : RefusalOf(row.answer);
    }
    ReadNames(tables, signs);
    return signs;
}

bool RequestSign(const SignTables& tables, std::uint8_t type) noexcept {
    const auto row = RowOf(tables, type);
    Command command{};
    const auto at = row && row->answer == kMay ? CommandOf(*row, command) : 0;
    return at && command.shown && command.enabled && !command.requested && Ask(at + offsetof(Command, requested));
}

bool SignRequested(const SignTables& tables, std::uint8_t type) noexcept {
    const auto row = RowOf(tables, type);
    Command command{};
    return row && CommandOf(*row, command) && command.requested;
}

std::optional<int> SignsInWorld(const SignTables& tables) noexcept {
    const auto manager = Pointer(tables.manager);
    std::int32_t count = 0;
    if (!manager || !ReadMemory(manager + kWorldCount, count) || count < 0 || count > 100000) return {};
    return count;
}

SignLeave MaySign(const HandState& hands) noexcept {
    const auto up = [&](unsigned flag) { return (hands.flags[flag / 32] >> flag % 32 & 1) != 0; };
    return {up(19), up(20) || up(21) || up(154) || up(370)};
}

}  // namespace decima
