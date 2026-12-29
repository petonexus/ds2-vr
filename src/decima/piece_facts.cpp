#include "decima/piece_facts.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "decima/game_text.h"
#include "decima/hand_cargo.h"
#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

// READ in the file. Of a piece, DSBaggageInfo: its kind, and what is left of its case and of what is in it. 0x122EAE0 and
// 0x122EB10 divide the two by the whole ones of the kind.
constexpr std::size_t kKind = 0x38, kCaseLeft = 0x84, kContentsLeft = 0x88, kEntry = 0xA0;
// Of a kind of piece, DSGameBaggageListItem.
constexpr std::size_t kName = 0x20, kCaseType = 0x49, kCare = 0x4B, kContentsType = 0x4C, kVolume = 0x4D;
constexpr std::size_t kWeight = 0x60, kContentsWhole = 0x64, kCaseWhole = 0x68;
constexpr std::uint8_t kLastCase = 19, kLastContents = 4, kLastVolume = 8;
// Of an entry of a slot, one or more pieces in one stack. The game keeps their weight there: the sum of 0x122EA30 over them.
constexpr std::size_t kPiecesCount = 0x108, kPieces = 0x110, kEntryWeight = 0x11C;
// Of a text: its bytes and how many.
constexpr std::size_t kBytes = 0x20, kLength = 0x28;

template <typename T, std::size_t Size>
T At(const std::array<std::byte, Size>& block, std::size_t offset) noexcept {
    T value{};
    std::memcpy(&value, block.data() + offset, sizeof value);
    return value;
}

}  // namespace

void ReadText(std::uintptr_t resource, std::uintptr_t text_table, std::array<char, 64>& name) noexcept {
    Address table = 0, bytes = 0;
    std::uint16_t length = 0;
    std::array<char, 192> text{};
    if (!text_table || !resource || !ReadMemory(resource, table) || table != text_table || !ReadMemory(resource + kBytes, bytes) ||
        !ReadMemory(resource + kLength, length) || !length || length >= text.size() || !ReadMemory(bytes, text.data(), length)) return;
    const auto kept = Words(text.data(), length);
    if (!PlainText({text.data(), kept})) return;
    auto size = std::min(kept, name.size() - 1);
    while (size && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) --size;  // never half a letter at the end
    std::copy_n(text.begin(), size, name.begin());
}

namespace {

// The game has other formulas for a piece that is partly filled, with inputs that are not all known here. But it also keeps the
// weight of the whole stack, made with those. So a piece alone in its stack weighs that. In a stack of more, each one weighs what
// its kind does if that adds up to the weight of the stack. If not, one of them is partly filled, and which one is not known.
std::optional<float> Kilos(Address piece, Address entry) noexcept {
    constexpr float kMost = 5000;
    constexpr std::int32_t kMostTogether = 64;
    std::int32_t count = 0;
    Address pieces = 0;
    float all = 0, sum = 0;
    std::optional<float> own;
    if (!entry || !ReadMemory(entry + kPiecesCount, count) || count < 1 || count > kMostTogether || !ReadMemory(entry + kPieces, pieces) ||
        !pieces || !ReadMemory(entry + kEntryWeight, all) || !(all > 0 && all <= kMost)) return {};
    for (std::int32_t i = 0; i < count; ++i) {
        Address at = 0, kind = 0;
        float weight = 0;
        if (!ReadMemory(pieces + static_cast<Address>(i) * sizeof(Address), at) || !at || !ReadMemory(at + kKind, kind) || !kind ||
            !ReadMemory(kind + kWeight, weight) || !(weight >= 0 && weight <= kMost)) return {};
        if (at == piece) own = weight;
        sum += weight;
    }
    if (!own) return {};
    if (count == 1) return all;
    return std::abs(sum - all) <= .001f * all + .001f ? own : std::nullopt;
}

}  // namespace

std::uintptr_t ResolvePieceText() noexcept {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto table = base + 0x3455CC0;
    return base && IsPrimaryTable(table, base + 0x6063E80, 0x38) ? table : 0;
}

std::optional<core::CargoFacts> ReadPieceFacts(std::uintptr_t piece, std::uint64_t id, std::uintptr_t text_table) noexcept {
    std::array<std::byte, 0xA8> own{};
    std::array<std::byte, 0x70> kind{};
    if (id == kNoPiece || PieceId(piece) != id || !ReadMemory(piece, own)) return {};
    const auto kind_at = At<Address>(own, kKind);
    // The table of this type is not known, so its small fields tell whether this is one.
    if (!kind_at || !ReadMemory(kind_at, kind) || At<std::uint8_t>(kind, kCaseType) > kLastCase ||
        At<std::uint8_t>(kind, kContentsType) > kLastContents || At<std::uint8_t>(kind, kVolume) > kLastVolume) return {};
    core::CargoFacts facts;
    ReadText(At<Address>(kind, kName), text_table, facts.name);
    facts.kilos = Kilos(piece, At<Address>(own, kEntry));
    facts.cased = At<std::uint32_t>(kind, kCaseWhole) != 0;  // 0x122EAE0 has such a case too: it answers 0 without dividing
    facts.box = core::PercentLeft(At<float>(own, kCaseLeft), static_cast<float>(At<std::uint32_t>(kind, kCaseWhole)));
    facts.contents = core::PercentLeft(At<float>(own, kContentsLeft), static_cast<float>(At<std::uint32_t>(kind, kContentsWhole)));
    if (const auto care = At<std::uint8_t>(kind, kCare); care < core::kCargoCares) facts.care = static_cast<core::CargoCare>(care);
    // The game may have put another piece at this address meanwhile.
    Address again = 0;
    if (PieceId(piece) != id || !ReadMemory(piece + kKind, again) || again != kind_at) return {};
    return facts;
}

}  // namespace decima
