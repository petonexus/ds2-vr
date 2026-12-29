// The game's signs on the wrist wheel (issue 184): eight to a page. X turns the page and A goes on to the next kind of sign. The first
// view has them all, those that he used last in front. The calls for help go to other players over the net, so they are only on a view
// of their own, the last one.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

#include "core/gear_list.h"

namespace core {

struct Sign {
    static constexpr std::uint8_t kLast = 89;  // of the game's own numbers, which begin at zero
    std::uint8_t type = 0;
    SignGroup group = SignGroup::Symbols;
    SignRefusal refusal = SignRefusal::None;
    std::array<char, kRowText> name{};  // in the language of the game, or empty
    bool operator==(const Sign&) const = default;
};

struct SignList {
    static constexpr unsigned kMost = 71;  // the rows of the game's own list
    std::array<Sign, kMost> rows{};
    unsigned count = 0;
    std::span<const Sign> all() const { return std::span(rows).first(std::min(count, kMost)); }
};

// A row of the wheel has zero for no selection.
constexpr std::uint8_t SlotOfSign(std::uint8_t type) { return static_cast<std::uint8_t>(type + 1); }
constexpr std::optional<std::uint8_t> SignOfSlot(unsigned slot) {
    return slot >= 1 && slot <= Sign::kLast + 1u ? std::optional(static_cast<std::uint8_t>(slot - 1)) : std::nullopt;
}

// The signs that he placed last, the newest first.
class LatestSigns {
public:
    static constexpr unsigned kMost = 16;
    constexpr void Used(std::uint8_t type) {
        if (type > Sign::kLast) return;
        const auto end = types_.begin() + count_;
        auto at = std::find(types_.begin(), end, type);
        if (at == end) at = count_ < kMost ? types_.begin() + count_++ : end - 1;
        std::rotate(types_.begin(), at, at + 1);
        types_.front() = type;
    }
    constexpr std::span<const std::uint8_t> all() const { return std::span(types_).first(count_); }

private:
    std::array<std::uint8_t, kMost> types_{};
    unsigned count_ = 0;
};

inline GearList ListSigns(const SignList& signs, const LatestSigns& latest, SignGroup group, unsigned page) {
    GearList list;
    list.tab = GearTab::Signs;
    list.page = page;
    list.group = group;
    const auto has = [&](SignGroup wanted) { return std::ranges::any_of(signs.all(), [&](const Sign& sign) { return sign.group == wanted; }); };
    list.next_group = SignGroup::Latest;
    for (auto next = static_cast<unsigned>(group) + 1; next < static_cast<unsigned>(SignGroup::Count); ++next)
        if (has(static_cast<SignGroup>(next))) {
            list.next_group = static_cast<SignGroup>(next);
            break;
        }

    std::array<const Sign*, SignList::kMost> order{};
    unsigned count = 0;
    const auto add = [&](const Sign& sign) {
        const bool here = group == SignGroup::Latest ? sign.group != SignGroup::Help : sign.group == group;
        if (here && std::find(order.begin(), order.begin() + count, &sign) == order.begin() + count) order[count++] = &sign;
    };
    if (group == SignGroup::Latest)
        for (const auto type : latest.all())
            for (const auto& sign : signs.all())
                if (sign.type == type) add(sign);
    for (const auto& sign : signs.all()) add(sign);

    for (unsigned i = page * GearList::kMax; i < count; ++i) {
        if (list.count == GearList::kMax) {
            list.more = true;
            break;
        }
        auto& row = list.rows[list.count++];
        row = {SlotOfSign(order[i]->type), Gear::Sign};
        row.empty = order[i]->refusal != SignRefusal::None;
        row.refusal = order[i]->refusal;
        row.group = order[i]->group;
        row.text = order[i]->name;
    }
    return list;
}

}  // namespace core
