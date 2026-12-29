#include "ds2/notice_watch.h"

#include <mutex>

#include "core/json.h"
#include "core/notice_pulse.h"
#include "decima/notices.h"
#include "ds2/player_fit.h"

namespace ds2 {
namespace {

std::mutex g_lock;
core::NoticePulse g_pulse;
core::NoticesSeen g_seen;
std::uint32_t g_hidden = 0;  // looks with a notice up that he does not want

}  // namespace

core::Tick NoticeTick(std::uint64_t now) {
    static const auto tables = decima::ResolveNoticeTables();
    static std::uint64_t at = 0;
    if (!tables || (at && now >= at && now - at < 100)) return {};
    at = now;
    const auto list = decima::ReadNotices(*tables);
    const std::lock_guard lock(g_lock);
    g_seen.Look(list, now);
    if (!list) return {};
    if (g_seen.Up(now) == core::NoticesUp::Plain && static_cast<core::NoticeWish>(PlayerFit().Get(core::FitKey::GameNotices)) == core::NoticeWish::Important) ++g_hidden;
    const auto tick = g_pulse.Look(*list, now);  // also with the option off: the counts are wanted, and nothing old comes with it
    return PlayerFit().On(core::FitKey::WatchBuzz) ? tick : core::Tick{};
}

bool WantsNoticeNow(core::NoticeWish wish, std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    return core::WantsNotice(wish, g_seen.Up(now));
}

std::string NoticesJson() {
    const std::lock_guard lock(g_lock);
    const auto& tally = g_pulse.tally();
    std::string rows;
    for (std::size_t i = 0; i < tally.known; ++i) {
        const auto& kind = tally.kinds[i];
        rows += (i ? ", " : "") + core::Json().Add("urgency", kind.urgency).Add("icon", kind.icon).Add("sound", kind.sound)
            .Add("came", kind.came).Text();
    }
    return core::Json().Add("looks", g_seen.looks()).Add("refused", g_seen.refused()).Add("hidden", g_hidden).Add("lines", tally.lines).Add("calls", tally.calls)
        .Add("news", tally.news).Add("dangers", tally.dangers).Raw("kinds", '[' + rows + ']').Add("others", tally.others).Text();
}

}  // namespace ds2
