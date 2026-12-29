// The left wrist calls the player, as a watch does: one light tick for a message or a call, three strong ones for a danger that
// the game warns of. Everything else that the game writes on the screen stays silent, and is counted.
//
// Only the numbers beside a line are used. What it says is never read.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/rumble.h"

namespace core {

// A line of the game's own list of notices.
struct Notice {
    bool shows = false;       // the game may put it on the screen, now or once it is due
    std::uint32_t order = 0;  // its number in the list. One that comes in before others that are not due yet moves those up by one
    float due = 0;            // on the game's clock, in seconds
    std::uint8_t urgency = 0, icon = 0, sound = 0;
    bool begun = false;  // it is on the screen: while it shows, that is
};

struct NoticeList {
    static constexpr std::size_t kLines = 100;
    std::uint32_t total = 0;  // lines since the game last emptied the list
    float now = 0;            // the game's clock
    bool calling = false;     // a call comes in or goes on
    std::array<Notice, kLines> lines{};  // line number n is at n % kLines
};

enum class NoticeKind : std::uint8_t { Silent, Message, Danger };

inline NoticeKind KindOf(const Notice& line) {
    constexpr std::uint8_t kEarthquake = 4, kRiver = 5;  // sounds, which nothing but these two dangers has
    constexpr std::uint8_t kMail = 1;                    // the icon. The sound of a mail is zero, as in a line that names none
    constexpr std::uint8_t kLike = 4;                    // this urgency and the ones after it
    if (line.sound == kEarthquake || line.sound == kRiver) return NoticeKind::Danger;
    return line.icon == kMail && line.urgency < kLike ? NoticeKind::Message : NoticeKind::Silent;
}

// The colour that the game gives a line (EDSUIInfoLogHUDColorType) says how much it matters: 1 caution, 2 warning, 3 warning that does
// not hold the next one up. 0 is an ordinary line, 4 and 5 are likes. A mail and the two dangers count whatever their colour.
inline bool Important(const Notice& line) { return (line.urgency >= 1 && line.urgency <= 3) || KindOf(line) != NoticeKind::Silent; }

enum class NoticesUp : std::uint8_t { None, Plain, Important };
inline NoticesUp WhatIsUp(const NoticeList& list) {
    auto up = NoticesUp::None;
    for (const auto& line : list.lines) {
        if (!line.shows || !line.begun) continue;
        if (Important(line)) return NoticesUp::Important;
        up = NoticesUp::Plain;
    }
    return up;
}

// The player's choice for the corner, by the numbers of the setting. A list that cannot be read keeps nothing from him.
enum class NoticeWish : std::uint8_t { None, Important, All };
inline bool WantsNotice(NoticeWish wish, std::optional<NoticesUp> up) {
    return wish == NoticeWish::All || (wish == NoticeWish::Important && (!up || *up == NoticesUp::Important));
}

// What the last look at the game's list found, for the frames until the next look.
class NoticesSeen {
public:
    static constexpr std::uint64_t kFreshMs = 1000;

    void Look(const std::optional<NoticeList>& list, std::uint64_t now) {
        ++looks_;
        if (!list) ++refused_;
        up_ = list ? std::optional(WhatIsUp(*list)) : std::nullopt;  // a look that failed takes back what the one before it said
        at_ = now;
    }
    // Nothing when it is not known: no look, one that is old, or a list that could not be read.
    std::optional<NoticesUp> Up(std::uint64_t now) const { return now >= at_ && now - at_ <= kFreshMs ? up_ : std::nullopt; }
    std::uint32_t looks() const { return looks_; }
    std::uint32_t refused() const { return refused_; }

private:
    std::optional<NoticesUp> up_;
    std::uint64_t at_ = 0;
    std::uint32_t looks_ = 0, refused_ = 0;
};

inline constexpr Tick kNewsTick{0.35f, 40, 0, 0, 0, TickRank::Message};
inline constexpr Tick kDangerTick{1.0f, 90, 170, 0, 0, TickRank::Danger, 3};

class NoticePulse {
public:
    static constexpr std::uint64_t kGapMs = 2000;   // not looked at for this long: what stands in the list by now is old
    static constexpr std::uint64_t kRestMs = 3000;  // several messages at once are one tick. So are several lines of one danger

    struct Count {
        std::uint8_t urgency = 0, icon = 0, sound = 0;
        std::uint32_t came = 0;
    };
    struct Tally {
        std::array<Count, 32> kinds{};
        std::size_t known = 0;
        std::uint32_t others = 0;  // lines of kinds that had no place left
        std::uint32_t lines = 0, calls = 0, news = 0, dangers = 0;  // the last two: how often the hand was asked to tick
    };

    // Each line counts once, when it is due. Which one is new is told by its number and its time together: the number alone
    // changes while a line waits, and the total alone says nothing about which line came.
    Tick Look(const NoticeList& list, std::uint64_t now) {
        const bool first = !looked_ || now - at_ > kGapMs || list.total < total_;
        looked_ = true;
        at_ = now;
        total_ = list.total;
        NoticeKind most = NoticeKind::Silent;
        for (std::size_t i = 0; i < list.lines.size(); ++i) {
            const auto& line = list.lines[i];
            const bool in_list = line.order < list.total && list.total - line.order <= list.lines.size();
            if (!line.shows || !in_list || !(line.due <= list.now)) continue;
            auto& seen = seen_[i];
            if (seen.any && seen.order == line.order && seen.due == line.due) continue;
            seen = {true, line.order, line.due};
            if (first) continue;
            Remember(line);
            if (KindOf(line) > most) most = KindOf(line);
        }
        const bool called = list.calling && !calling_ && !first;
        calling_ = list.calling;
        if (called) ++tally_.calls;
        if (most == NoticeKind::Danger && Rested(danger_at_, now)) {
            danger_at_ = news_at_ = now;
            ++tally_.dangers;
            return kDangerTick;
        }
        if (called || (most == NoticeKind::Message && Rested(news_at_, now))) {
            news_at_ = now;
            ++tally_.news;
            return kNewsTick;
        }
        return {};
    }

    const Tally& tally() const { return tally_; }

private:
    struct Seen {
        bool any = false;
        std::uint32_t order = 0;
        float due = 0;
    };

    static bool Rested(std::uint64_t at, std::uint64_t now) { return !at || now - at >= kRestMs; }

    void Remember(const Notice& line) {
        ++tally_.lines;
        std::size_t at = 0;
        while (at < tally_.known && !(tally_.kinds[at].urgency == line.urgency && tally_.kinds[at].icon == line.icon &&
                                      tally_.kinds[at].sound == line.sound)) ++at;
        if (at == tally_.kinds.size()) {
            ++tally_.others;
            return;
        }
        if (at == tally_.known) tally_.kinds[tally_.known++] = {line.urgency, line.icon, line.sound};
        ++tally_.kinds[at].came;
    }

    bool looked_ = false, calling_ = false;
    std::uint64_t at_ = 0, news_at_ = 0, danger_at_ = 0;
    std::uint32_t total_ = 0;
    std::array<Seen, NoticeList::kLines> seen_{};
    Tally tally_;
};

}  // namespace core
